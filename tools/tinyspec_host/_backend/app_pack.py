"""Fixed-address RV32 XAN3 ELF verification and explicit little-endian packing."""
import struct
import re
import zlib
from pathlib import Path
from elftools.elf.elffile import ELFFile
HEADER=struct.Struct('<IHH17I')

def integer(v): return int(v,0) if isinstance(v,str) else int(v)
def align(n,p): return (n+p-1)&~(p-1)
def header_valid(h,p,ram,caps=63):
    try:
        (magic,fmt,hs,target,api,required,size,to,ts,ro,rs,do,ds,bs,entry,rv,stack,flags,aid,ver)=h
        assert (magic,fmt,hs,target)==(0x334e4158,3,76,2)
        assert api>>16==p['api_version']>>16 and api<=p['api_version'] and required&~caps==0
        assert 0<size<=p['app_region_size'] and to==p['mmu_page']
        assert 0<ts<=p['text_max'] and 0<rs<=p['rodata_max']
        assert ro==align(to+ts,p['mmu_page']) and do==ro+rs and do<=size and ds==size-do
        assert ro+align(rs,p['mmu_page'])<=p['app_region_size']
        assert ds+bs<=p['ram_size'] and rv==ram
        assert p['irom']<=entry<p['irom']+ts and entry%2==0
        assert p['stack_min']<=stack<=p['stack_max'] and stack%16==0
        assert flags&~1==0 and aid!=0
        return True
    except (AssertionError,ValueError): return False

def read_elf(path,p,ram):
    with Path(path).open('rb') as f:
        elf=ELFFile(f)
        if elf.elfclass!=32 or not elf.little_endian or elf['e_type']!='ET_EXEC' or elf['e_machine']!='EM_RISCV':
            raise ValueError('App must be little-endian ELF32 ET_EXEC RISC-V')
        # EF_RISCV_RVC allowed; float ABI, RVE and unsupported flags rejected.
        if elf['e_flags'] & ~1: raise ValueError('App must use RV32 ilp32 soft-float ABI')
        attrs=elf.get_section_by_name('.riscv.attributes')
        if attrs is None: raise ValueError('Missing RV32 attributes')
        arch=re.search(rb'rv32i[^\x00]*',attrs.data())
        if not arch: raise ValueError('Missing RV32I attributes')
        extensions=[re.sub(r'\d.*','',x) for x in arch[0].decode().removeprefix('rv32').split('_')]
        if set(extensions)-{'i','m','c','zicsr','zifencei','zmmul','zca'}:
            raise ValueError('App requires ISA extensions unavailable on this C3 profile')
        sym=elf.get_section_by_name('.symtab')
        if sym is None: raise ValueError('Missing symbol table')
        for symbol in sym.iter_symbols():
            if symbol.name and symbol['st_shndx']=='SHN_UNDEF': raise ValueError(f'Undefined symbol: {symbol.name}')
        sections={}
        for sec in elf.iter_sections():
            if sec['sh_type'] in ('SHT_REL','SHT_RELA') and sec['sh_size']: raise ValueError('Relocations are forbidden')
            if sec['sh_flags']&2 and sec['sh_size']:
                if sec.name not in ('.text','.rodata','.data','.bss'): raise ValueError(f'Unsupported allocated section: {sec.name}')
                sections[sec.name]=(sec['sh_addr'],sec['sh_size'],b'' if sec['sh_type']=='SHT_NOBITS' else sec.data())
        t=sections.get('.text',(0,0,b'')); r=sections.get('.rodata',(p['drom'],0,b''))
        d=sections.get('.data',(ram,0,b'')); b=sections.get('.bss',(ram+d[1],0,b''))
        if t[0]!=p['irom'] or not 0<t[1]<=p['text_max'] or r[0]!=p['drom'] or r[1]>p['rodata_max']:
            raise ValueError('Invalid IROM/DROM section layout')
        if d[0]!=ram or b[0]<ram+d[1] or b[0]+b[1]>ram+p['ram_size']:
            raise ValueError('Invalid App RAM layout')
        entry=elf['e_entry']
        if not p['irom']<=entry<p['irom']+t[1] or entry%2: raise ValueError('Invalid entry')
        return entry,t[2],r[2] or b'\0',d[2]+b'\0'*(b[0]-ram-d[1]),b[1]

def pack(elf,manifest,p,ram):
    entry,text,ro,data,bss=read_elf(elf,p,ram)
    capabilities={'display':1,'board':2,'spectral':4,'uv_als':8,'wifi':16,'ble':32}
    required=0
    for cap in manifest.get('required_capabilities',[]): required|=capabilities[cap]
    to=p['mmu_page']; roff=align(to+len(text),p['mmu_page']); doff=roff+len(ro); size=doff+len(data)
    values=(0x334e4158,3,HEADER.size,2,integer(manifest['min_runtime_api']),required,size,to,len(text),roff,len(ro),doff,len(data),bss,entry,ram,integer(manifest.get('stack_size',p['stack_default'])),int(manifest.get('auto_start',True)),integer(manifest['app_id']),integer(manifest['app_version']))
    if not header_valid(values,p,ram): raise ValueError('Manifest/package exceeds profile or ABI')
    out=bytearray(b'\xff'*size); out[:HEADER.size]=HEADER.pack(*values)
    out[to:to+len(text)]=text; out[roff:roff+len(ro)]=ro; out[doff:]=data
    return bytes(out)
