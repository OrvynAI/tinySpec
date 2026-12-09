"""Freestanding App compiler shared by the internal build and public SDK."""
from pathlib import Path
import re
import subprocess
import app_pack


def run(args):
    subprocess.run([str(x) for x in args], check=True)


def output(args):
    return subprocess.check_output([str(x) for x in args], text=True).strip()


def build(root, src, d, p, ram, gcc, arch, abi='ilp32'):
    root,src,d,gcc=map(Path,(root,src,d,gcc))
    if abi!='ilp32': raise ValueError('App ABI must be ilp32')
    prefix=str(gcc).removesuffix('gcc')
    d.mkdir(parents=True,exist_ok=True)
    sources=[(source,d/source.relative_to(src/'src').with_suffix('.o'))
             for source in sorted((src/'src').rglob('*.c'))]
    sources.append((root/'support/app/memory.c',d/'_support/memory.o'))
    objects=[]
    for source,obj in sources:
        obj.parent.mkdir(parents=True,exist_ok=True)
        run([gcc,'-c',source,'-o',obj,'-Os','-g','-ffreestanding','-fno-builtin','-fno-common','-fno-stack-protector',
          '-fno-pic','-fno-pie','-fno-unwind-tables','-fno-asynchronous-unwind-tables','-msmall-data-limit=0',
          '-mno-relax',f'-march={arch}',f'-mabi={abi}','-Wall','-Wextra','-Werror','-I'+str(root/'include'),'-I'+str(src/'include')])
        objects.append(obj)
    elf=d/(src.name+'.elf')
    run([gcc,*objects,'-nostdlib','-static','-mno-relax',f'-march={arch}','-mabi=ilp32',
      '-Wl,--no-relax,--no-undefined,--build-id=none',f'-Wl,-T,{src}/app.ld',f'-Wl,-Map,{d}/{src.name}.map',
      f'-Wl,--defsym=APP_IROM={p["irom"]}',f'-Wl,--defsym=APP_DROM={p["drom"]}',
      f'-Wl,--defsym=APP_RAM_BASE={ram}','-o',elf])
    dis=output([prefix+'objdump','-d',elf]); (d/(src.name+'.dis')).write_text(dis+'\n')
    if re.search(r'\b(?:gp|tp|x3|x4)\b',dis): raise ValueError('App depends on gp/tp')
    app_pack.read_elf(elf,p,ram)
    return elf
