#!/usr/bin/env python3
"""Build native Apps and install a released Runtime without Runtime source or IDF."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False)+'\n')


def descriptions(data):
    return data['layouts'] if data['format_version']==2 else {data['profile'].get('layout','legacy'):data}


def description(root=ROOT, layout=None):
    from .profile import validate
    data=json.loads((root/'sdk.json').read_text())
    if data['format_version'] not in (1,2): raise ValueError('Unsupported SDK format')
    if data['format_version']==2 and set(data['layouts'])!={'legacy','ble-v2'}:
        raise ValueError('SDK must contain both audited layouts')
    for name,entry in descriptions(data).items():
        p=entry['profile']; validate(p)
        if data['format_version']==2 and (p.get('layout')!=name or entry.get('firmware_directory')!='firmware/'+name):
            raise ValueError('SDK layout/path mismatch')
        ram=entry['ram_base']
        if type(ram) is not int or ram%16 or not 0x3fc80000<=ram<ram+p['ram_size']<=0x3fce0000:
            raise ValueError('Invalid SDK App RAM reservation')
        if entry['abi']!='ilp32' or not re.fullmatch(r'rv32[a-z0-9_]+',entry['arch']):
            raise ValueError('Invalid SDK architecture/ABI')
    if layout and layout!='auto':
        if layout not in descriptions(data): raise ValueError('Layout not included in SDK: '+layout)
        return descriptions(data)[layout]
    return data


def firmware_directory(data, root=ROOT):
    return root/data.get('firmware_directory','firmware')


def app_directory(data, root=ROOT):
    return root/'build/layouts'/data['profile']['layout']/'apps' if 'firmware_directory' in data else root/'build/apps'


def connection_options(data, root=ROOT):
    if data['format_version']!=2: return {}
    entries=descriptions(data)
    return dict(layout='auto',layout_profiles={n:d['profile'] for n,d in entries.items()},
                layout_bases={n:app_directory(d,root).parent for n,d in entries.items()})


def compiler(data, name):
    gcc=shutil.which(name)
    if not gcc: raise ValueError('Missing RISC-V compiler; set GCC or put it on PATH')
    version=subprocess.check_output([gcc,'-dumpfullversion','-dumpversion'],text=True).strip()
    if version!=data['profile']['compiler_version']: raise ValueError('Compiler version conflicts with SDK')
    return Path(gcc)


def build_app(data, name, gcc_name, root=ROOT):
    from app_builder import build
    from . import app_pack
    if not re.fullmatch(r'[a-zA-Z0-9_-]+',name): raise ValueError('Invalid App name')
    src=root/'apps'/name; out=app_directory(data,root)/name
    for path in ('src/main.c','manifest.json','app.ld'):
        if not (src/path).is_file(): raise ValueError(f'Missing App input: {src/path}')
    manifest=json.loads((src/'manifest.json').read_text())
    elf=build(root,src,out,data['profile'],data['ram_base'],compiler(data,gcc_name),data['arch'],data['abi'])
    image=out/(name+'.xapp')
    image.write_bytes(app_pack.pack(elf,manifest,data['profile'],data['ram_base']))
    write_json(out/'package.json',dict(format_version=1,profile=data['profile']['profile_id'],
        runtime_sha256=data['runtime_sha256'],sha256=sha256(image),manifest=manifest))
    print(f'App package: {image} ({image.stat().st_size} bytes)')
    return image


def runtime_image(data, root=ROOT):
    from .device import validate_runtime
    path=firmware_directory(data,root)/'tinyspec_runtime.bin'
    if sha256(path)!=data['runtime_sha256']: raise ValueError('Runtime SHA256 does not match SDK release')
    validate_runtime(path.read_bytes(),data['profile'])
    return path


def verify(root=ROOT):
    """Integrity manifest is a distribution checksum, not a publisher signature."""
    files=json.loads((root/'SHA256SUMS.json').read_text())
    if not files: raise ValueError('Empty release manifest')
    for name,digest in files.items():
        path=root/name
        if Path(name).is_absolute() or '..' in Path(name).parts or not path.resolve().is_relative_to(root.resolve()):
            raise ValueError('Invalid release manifest path')
        if sha256(path)!=digest: raise ValueError(f'Release checksum mismatch: {name}')
    data=description(root)
    for entry in descriptions(data).values():
        runtime_image(entry,root)
        if data['format_version']==2:
            from . import app_pack
            folder=firmware_directory(entry,root)
            package=folder/(entry['official_app']+'.xapp')
            image=package.read_bytes()
            meta=json.loads((folder/'app-package.json').read_text())
            identity=json.loads((folder/'runtime-build.json').read_text())
            if (len(image)<app_pack.HEADER.size or app_pack.HEADER.unpack_from(image)[6]!=len(image) or
                not app_pack.header_valid(app_pack.HEADER.unpack_from(image),entry['profile'],entry['ram_base']) or
                meta['sha256']!=sha256(package) or meta['runtime_sha256']!=entry['runtime_sha256'] or
                meta['profile']!=entry['profile']['profile_id'] or meta['ram_base']!=entry['ram_base'] or
                identity['profile']!=entry['profile']['profile_id'] or identity['sha256']!=entry['runtime_sha256']):
                raise ValueError('SDK App/Runtime pairing mismatch')
    print(f'Release verified: {len(files)} files; layouts={", ".join(descriptions(data))}')
    return data


def runtime_release(root=ROOT):
    # App sources are intentionally editable; verify only the immutable Runtime contract here.
    files=json.loads((root/'SHA256SUMS.json').read_text())
    if files.get('sdk.json')!=sha256(root/'sdk.json'): raise ValueError('Release checksum mismatch: sdk.json')
    data=description(root)
    for entry in descriptions(data).values():
        path=firmware_directory(entry,root)/'tinyspec_runtime.bin'
        name=str(path.relative_to(root))
        if files.get(name)!=sha256(path): raise ValueError(f'Release checksum mismatch: {name}')
        runtime_image(entry,root)
    return data


def device_action(data, args, root=ROOT):
    from . import device
    from . import app_pack
    entries=descriptions(data); prepared={}
    explicit=getattr(args,'layout','auto')
    if explicit!='auto':
        if explicit not in entries: raise ValueError('Layout not included in SDK: '+explicit)
        entries={explicit:entries[explicit]}
    # Validate every candidate before opening USB or stopping a running App.
    for layout,entry in entries.items():
        runtime_file=runtime_image(entry,root) if args.action=='runtime-install' else None
        app_file=None
        if args.action=='app-install':
            if args.package=='official':
                app_file=firmware_directory(entry,root)/(args.app+'.xapp')
            else:
                app_file=Path(args.package).resolve() if args.package else app_directory(entry,root)/args.app/(args.app+'.xapp')
            image=app_file.read_bytes()
            if len(image)<app_pack.HEADER.size: raise ValueError('Truncated App package')
            header=app_pack.HEADER.unpack_from(image)
            if header[6]!=len(image) or not app_pack.header_valid(header,entry['profile'],entry['ram_base']):
                # A custom package may target exactly one of the included layouts.
                if args.package and args.package!='official' and explicit=='auto': continue
                raise ValueError('App package does not match this SDK')
        prepared[layout]=(entry,runtime_file,app_file)
    if not prepared: raise ValueError('App package does not match this SDK')
    entry,runtime_file,app_file=next(iter(prepared.values()))
    a=SimpleNamespace(p=entry['profile'],base=root/'build',app=args.app,port=args.port,
        baud=args.baud,stop_timeout=args.stop_timeout,connect_timeout=args.connect_timeout,
        runtime_file=runtime_file,app_file=app_file,
        runtime_expected=dict(api=entry['profile']['api_version'],ram=entry['ram_base']))
    if data['format_version']==2:
        # Include both contracts for detection even when an explicit layout/package narrows the payload.
        a.__dict__.update(connection_options(data,root))
        def prepare_device(selected):
            layout=selected.p['layout']
            if layout not in prepared: raise ValueError('Selected package/layout does not match device; no write allowed')
            entry,selected.runtime_file,selected.app_file=prepared[layout]
            selected.runtime_expected=dict(api=entry['profile']['api_version'],ram=entry['ram_base'])
        a.prepare_device=prepare_device
    device.execute(a,args.action)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action',choices=['build','verify','device-info','app-install','app-start','app-stop',
        'app-status','monitor','iap-enter','runtime-install','runtime-verify','runtime-start','boot-info'])
    parser.add_argument('--app',default='hello')
    parser.add_argument('--layout',choices=('auto','legacy','ble-v2'),default='auto')
    parser.add_argument('--gcc',default=os.environ.get('GCC','riscv32-esp-elf-gcc'))
    parser.add_argument('--package',help='Existing .xapp file (app-install only)')
    parser.add_argument('--port',default='')
    parser.add_argument('--baud',default='115200')
    parser.add_argument('--stop-timeout',default='10')
    parser.add_argument('--connect-timeout',default='15')
    args=parser.parse_args()
    if args.action=='verify': verify(); return
    data=runtime_release() if args.action=='runtime-install' else description()
    if args.action=='build':
        for layout,entry in descriptions(data).items():
            if args.layout in ('auto',layout): build_app(entry,args.app,args.gcc)
        if args.layout!='auto' and args.layout not in descriptions(data): raise ValueError('Layout not included in SDK')
        return
    device_action(data,args)


if __name__=='__main__':
    try: main()
    except KeyboardInterrupt:
        sys.exit(130)
    except (ValueError,AssertionError,OSError,KeyError,subprocess.CalledProcessError) as error:
        sys.exit(f'ERROR: {error}')
