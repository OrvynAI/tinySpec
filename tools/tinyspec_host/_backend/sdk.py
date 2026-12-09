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


def description(root=ROOT):
    from .profile import validate
    data=json.loads((root/'sdk.json').read_text())
    if data['format_version']!=1: raise ValueError('Unsupported SDK format')
    p=data['profile']; validate(p)
    ram=data['ram_base']
    if type(ram) is not int or ram%16 or not 0x3fc80000<=ram<ram+p['ram_size']<=0x3fce0000:
        raise ValueError('Invalid SDK App RAM reservation')
    if data['abi']!='ilp32' or not re.fullmatch(r'rv32[a-z0-9_]+',data['arch']):
        raise ValueError('Invalid SDK architecture/ABI')
    return data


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
    src=root/'apps'/name; out=root/'build/apps'/name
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
    path=root/'firmware/tinyspec_runtime.bin'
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
    data=description(root); runtime_image(data,root)
    print(f'Release verified: {len(files)} files; profile={data["profile"]["profile_id"]}')
    return data


def runtime_release(root=ROOT):
    # App sources are intentionally editable; verify only the immutable Runtime contract here.
    files=json.loads((root/'SHA256SUMS.json').read_text())
    for name in ('sdk.json','firmware/tinyspec_runtime.bin'):
        if files.get(name)!=sha256(root/name): raise ValueError(f'Release checksum mismatch: {name}')
    data=description(root); runtime_image(data,root)
    return data


def device_action(data, args, root=ROOT):
    from . import device
    # Read and verify local inputs before opening USB or asking the App to stop.
    runtime_file=runtime_image(data,root) if args.action=='runtime-install' else None
    app_file=None
    if args.action=='app-install':
        from . import app_pack
        app_file=Path(args.package).resolve() if args.package else root/'build/apps'/args.app/(args.app+'.xapp')
        image=app_file.read_bytes()
        if len(image)<app_pack.HEADER.size: raise ValueError('Truncated App package')
        header=app_pack.HEADER.unpack_from(image)
        if header[6]!=len(image) or not app_pack.header_valid(header,data['profile'],data['ram_base']):
            raise ValueError('App package does not match this SDK')
    a=SimpleNamespace(p=data['profile'],base=root/'build',app=args.app,port=args.port,
        baud=args.baud,stop_timeout=args.stop_timeout,connect_timeout=args.connect_timeout,
        runtime_file=runtime_file,app_file=app_file,
        runtime_expected=dict(api=data['profile']['api_version'],ram=data['ram_base']))
    device.execute(a,args.action)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action',choices=['build','verify','device-info','app-install','app-start','app-stop',
        'app-status','monitor','iap-enter','runtime-install','runtime-verify','runtime-start','boot-info'])
    parser.add_argument('--app',default='hello')
    parser.add_argument('--gcc',default=os.environ.get('GCC','riscv32-esp-elf-gcc'))
    parser.add_argument('--package',help='Existing .xapp file (app-install only)')
    parser.add_argument('--port',default='')
    parser.add_argument('--baud',default='115200')
    parser.add_argument('--stop-timeout',default='10')
    parser.add_argument('--connect-timeout',default='15')
    args=parser.parse_args()
    if args.action=='verify': verify(); return
    data=runtime_release() if args.action=='runtime-install' else description()
    if args.action=='build': build_app(data,args.app,args.gcc); return
    device_action(data,args)


if __name__=='__main__':
    try: main()
    except KeyboardInterrupt:
        sys.exit(130)
    except (ValueError,AssertionError,OSError,KeyError,subprocess.CalledProcessError) as error:
        sys.exit(f'ERROR: {error}')
