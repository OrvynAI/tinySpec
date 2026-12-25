"""Single authoritative C3 layout. No generated addresses are maintained elsewhere."""
import json
import os
import tempfile
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]

def load(target='esp32c3', board='tinyspec-c3', layout=None):
    if (target, board) != ('esp32c3', 'tinyspec-c3'):
        raise ValueError(f'Unsupported target/board: {target}/{board}')
    p = json.loads((ROOT/'targets'/target/'profile.json').read_text())
    choices=p.pop('layouts',{'legacy':{}})
    name=layout or p.get('layout','legacy')
    if name not in choices: raise ValueError('Unknown Flash layout: '+str(name))
    p.update(choices[name]); p['layout']=name
    validate(p)
    return p

def validate(p):
    assert p['target']=='esp32c3' and p['board']=='tinyspec-c3'
    assert type(p['boot_profile_id']) is int and 0 < p['boot_profile_id'] <= 0xffffffff
    compatible = p.get('compatible_boot_profiles', [])
    assert isinstance(compatible, list) and all(type(value) is int and 0 < value <= 0xffffffff for value in compatible)
    assert len(set(compatible)) == len(compatible) and p['boot_profile_id'] not in compatible
    assert isinstance(p['legacy_identity_profiles'], dict)
    assert all(k.isdecimal() and 0 < int(k) <= 0xffffffff and type(v) is int and 0 < v <= 0xffffffff
               for k,v in p['legacy_identity_profiles'].items())
    expected={
        'legacy':(0x30000,0x40000,0x40000,0x44000,0x46000,0x60000,0x3a0000,0x220000),
        'ble-v2':(0x70000,0x80000,0x80000,0x84000,0x86000,0x90000,0x370000,0x170000),
    }
    name=p.get('layout','legacy')
    assert name in expected
    assert tuple(p[k] for k in ('iap_partition_size','flash_protected_end','nvs_address','otadata_address',
        'phy_init_address','runtime_address','runtime_partition_size','app_region_size'))==expected[name]
    assert p['runtime_region_size']==(0x200000 if name=='ble-v2' else 0x180000) and p['flash_size']==0x400000
    assert 0x10000+p['iap_partition_size']==p['flash_protected_end']
    assert p['calibration_size']==0x1000
    assert p['calibration_address']%0x1000==0
    assert p['calibration_address']==0xf000
    assert p['calibration_address']+p['calibration_size']==0x10000
    assert p['flash_protected_end']<=p['nvs_address']
    assert p['nvs_address']+0x4000<=p['otadata_address']
    assert p['otadata_address']+0x2000<=p['phy_init_address']
    assert p['phy_init_address']+0x1000<=p['runtime_address']
    assert all(p[k]%0x1000==0 for k in ('nvs_address','otadata_address','phy_init_address'))
    assert p['mmu_page']==0x10000
    assert p['runtime_address']%p['mmu_page']==0
    assert p['app_region_offset']==p['runtime_region_size']
    assert p['app_region_offset']%p['mmu_page']==0
    assert p['app_region_size']%p['mmu_page']==0
    assert p['app_region_offset']+p['app_region_size']==p['runtime_partition_size']
    assert p['runtime_address']+p['runtime_partition_size']==p['flash_size']
    assert 0x42000000<=p['irom']<0x42800000 and 0x3c000000<=p['drom']<0x3c800000
    a,b=p['irom']&0x7fffff,p['drom']&0x7fffff
    assert a%p['mmu_page']==b%p['mmu_page']==0
    assert p['text_max']%p['mmu_page']==p['rodata_max']%p['mmu_page']==0
    assert a+p['text_max']<=b or b+p['rodata_max']<=a
    assert p['stack_min']<=p['stack_default']<=p['stack_max']

def generated(p, base):
    d=base/'generated'; d.mkdir(parents=True,exist_ok=True)
    def write(path, s):
        if path.exists() and path.read_text()==s: return
        with tempfile.NamedTemporaryFile(mode='w',dir=path.parent,delete=False) as f:
            f.write(s); temp=f.name
        os.replace(temp,path)
    fields='calibration_address calibration_size iap_partition_size flash_protected_end profile_id boot_profile_id mmu_page runtime_address runtime_partition_size runtime_region_size app_region_offset app_region_size irom drom text_max rodata_max ram_size stack_min stack_default stack_max api_version'.split()
    # Reserved invalid HA sleep token (failure level 7), outside App sleep tags.
    recovery = '#define L_RTC_RESLEEP_FAILED 0x4841ffffU\n' if p['layout']=='ble-v2' else ''
    write(d/'layout.h','#pragma once\n/* Generated from targets/esp32c3/profile.json. */\n'+''.join(f'#define L_{k.upper()} 0x{p[k]:x}U\n' for k in fields)+recovery)
    partition=f'''# Name, Type, SubType, Offset, Size, Flags
tcs_cal,data,0x40,0x{p['calibration_address']:x},0x{p['calibration_size']:x},
iap,app,factory,0x10000,0x{p['iap_partition_size']:x},
nvs,data,nvs,0x{p['nvs_address']:x},0x4000,
otadata,data,ota,0x{p['otadata_address']:x},0x2000,
phy_init,data,phy,0x{p['phy_init_address']:x},0x1000,
runtime,app,ota_0,0x{p['runtime_address']:x},0x{p['runtime_partition_size']:x},
'''
    write(d/'partitions.csv',partition)
    # Factory-only initialization: these sectors belonged to the old IAP.
    for name,size in (('nvs',0x4000),('phy_init',0x1000)):
        path=d/f'{name}-blank.bin'
        data=b'\xff'*size
        if not path.exists() or path.read_bytes()!=data: path.write_bytes(data)
    defaults=(ROOT/'targets'/p['target']/'sdkconfig.defaults').read_text()
    defaults='\n'.join(x for x in defaults.splitlines() if not x.startswith('CONFIG_PARTITION_TABLE_CUSTOM_FILENAME='))+'\n'
    write(d/'sdkconfig.defaults',defaults+f'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="{d / "partitions.csv"}"\n')
    write(d/'profile.json',json.dumps(p,indent=2)+'\n')
    return d


def build_base(p):
    base=ROOT/'build'/p['target']/p['board']
    return base if p.get('layout','legacy')=='legacy' else base/'layouts'/p['layout']

def matches_device(p, info, fields):
    """Exact storage contract matching before any erase or layout selection."""
    if len(info)!=60 or len(fields)!=11 or info[0]!=1: return False
    version,target,identity,mode=fields[:4]
    boot=identity if version==2 else p.get('legacy_identity_profiles',{}).get(str(identity)) if version==1 else None
    if target!=2 or mode not in (1,2) or mode!=info[1]: return False
    if boot not in (p['boot_profile_id'],*p.get('compatible_boot_profiles',[])): return False
    if tuple(fields[6:9])!=(p['runtime_region_size'],p['app_region_offset'],p['app_region_size']): return False
    import struct
    expected=(0x10000,p['iap_partition_size'],p['runtime_address'],p['runtime_region_size']) if mode==1 else (
        p['runtime_address'],p['runtime_partition_size'],0x10000,p['iap_partition_size'])
    return struct.unpack_from('<4I',info,4)==expected


def available_profiles(a):
    frozen=getattr(a,'layout_profiles',None)
    return frozen if frozen is not None else {name:load(getattr(a,'target','esp32c3'),getattr(a,'board','tinyspec-c3'),name) for name in ('legacy','ble-v2')}

def select_layout(a,p):
    """Keep artifact selection inside a factory snapshot when one is active."""
    name=p.get('layout','legacy');bases=getattr(a,'layout_bases',None)
    if bases is not None:
        if name not in bases: raise ValueError('Layout not included in frozen firmware snapshot')
        base=Path(bases[name])
    else:
        base=build_base(p)
    a.p=p;a.base=base
    return base
