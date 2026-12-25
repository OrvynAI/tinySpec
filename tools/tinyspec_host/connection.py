"""Public connection configuration shared by desktop USB, Wi-Fi and BLE clients.

Requests are transport-neutral generators: send each (opcode, bytes), then feed
its response back. A link change is acknowledged before page navigation; close
and reconnect the current client after an accepted change.
"""
import struct
from .common import InvalidResponse


def ha_reporting_requests(action='status'):
    """Persistent master gate; probe v2 before writing to avoid legacy RAM-only pause."""
    if action not in ('status', 'enable', 'disable'):
        raise ValueError('Supply status, enable or disable')

    def decode(raw):
        if len(raw)!=4 or raw[0]!=2 or raw[1]>1 or raw[2:]!=b'\0\0':
            raise InvalidResponse('Persistent HA control requires Runtime r116 or later')
        return dict(enabled=not bool(raw[1]), persistent=True)

    result=decode((yield 0x90,b'\x0c'))
    if action!='status':
        result=decode((yield 0x90,bytes([12,action=='disable'])))
        if result['enabled']!=(action=='enable'):
            raise InvalidResponse('HA reporting setting was not saved')
    return result


def mqtt_decode(raw):
    if len(raw) != 72 or raw[0] not in (2,3) or raw[1] > 1 or raw[2] > 1 or raw[3] & ~(15 if raw[0]==3 else 7):
        raise InvalidResponse('Unsupported MQTT configuration response')
    host = raw[8:].split(b'\0', 1)[0].decode('ascii', 'replace')
    port, interval = struct.unpack_from('<HH', raw, 4)
    return dict(enabled=bool(raw[1]), connected=bool(raw[2]), password_saved=bool(raw[3]&1),
                ca_saved=bool(raw[3]&2), mode='compact' if raw[3]&4 else 'full', tls=not bool(raw[3]&8),
                broker=host, port=port, interval_s=interval)


def connection_decode(raw):
    if len(raw) != 96 or raw[72] != 1 or raw[73] & ~7 or raw[76] & ~7 or raw[77]>1:
        raise InvalidResponse('Unsupported connection status response')
    mqtt = mqtt_decode(raw[:72])
    wifi_ok, ble_ok, live_ok = (bool(raw[73] & bit) for bit in (1, 2, 4))
    return dict(version=1, mqtt=mqtt,
                wifi=dict(available=wifi_ok, mode=raw[74], connected=bool(raw[75]&1),
                          has_ip=bool(raw[75]&2), ip='.'.join(map(str,raw[80:84])),
                          rssi_dbm=struct.unpack_from('<i',raw,84)[0] if wifi_ok else None,
                          reason=struct.unpack_from('<i',raw,88)[0] if wifi_ok else None),
                ble=dict(ready=ble_ok and bool(raw[76]&1), advertising=ble_ok and bool(raw[76]&2),
                         connected=ble_ok and bool(raw[76]&4),
                         bthome_enabled=bool(raw[77]) if live_ok else None),
                device_ms=struct.unpack_from('<I',raw,92)[0])


def mqtt_requests(action, *, mode='compact', broker=None, port=None, interval_s=10,
                  username='', password='', ca=None, tls=True, sleep_enabled=None, sleep_interval_s=None):
    """Configure broker/TLS through the same public protocol on every transport."""
    if action in ('sleep-status','sleep-configure'):
        request=b'\x0b'
        if action=='sleep-configure':
            if type(sleep_enabled) is not bool or type(sleep_interval_s) is not int or not 15<=sleep_interval_s<=3600:
                raise ValueError('Supply sleep_enabled and sleep_interval_s 15..3600')
            request+=struct.pack('<BH',sleep_enabled,sleep_interval_s)
        raw=yield 0x90,request
        if len(raw)!=4 or raw[0]!=1 or raw[1]>1 or not 15<=int.from_bytes(raw[2:],'little')<=3600:
            raise InvalidResponse('Unsupported MQTT sleep response; update Runtime')
        return dict(enabled=bool(raw[1]),interval_s=int.from_bytes(raw[2:],'little'))
    if mode not in ('compact','full'):
        raise ValueError('mode must be compact or full')
    if action == 'configure':
        if type(tls) is not bool:raise ValueError('tls must be a boolean')
        if port is None:port=8883 if tls else 1883
        if not broker or not 1<=port<=65535 or not 5<=interval_s<=3600:
            raise ValueError('Supply broker, port 1..65535 and interval 5..3600')
        encoded=[]
        for value,limit in ((broker,63),(username,31),(password,63)):
            data=value.encode('utf-8')
            if b'\0' in data or len(data)>limit:raise ValueError('MQTT field too long or contains NUL')
            encoded.append(data)
        if any(not (ch.isascii() and (ch.isalnum() or ch in '.-')) for ch in broker):
            raise ValueError('Broker must be an ASCII hostname or IPv4 address')
        if tls and (not isinstance(ca,bytes) or not 1<=len(ca)<=2047 or b'BEGIN CERTIFICATE' not in ca):
            raise ValueError('CA must be PEM bytes, at most 2047 bytes')
        current=yield 0x90,b''
        mqtt_decode(current)
        if not tls and current[0]<3:raise ValueError('Firmware lacks TCP MQTT support; update Runtime')
        requests=[b'\x05\0',*[bytes([i+1])+v for i,v in enumerate(encoded)],
                  b'\x04'+struct.pack('<HH',port,interval_s),b'\x09'+bytes([mode=='compact'])]
        if current[0]>=3:requests += [b'\x0a'+bytes([tls])]
        if tls:requests += [b'\x07'+struct.pack('<HH',len(ca),at)+ca[at:at+95] for at in range(0,len(ca),95)]
    else:
        choices={'status':[b''],'enable':[b'\x05\1'],'disable':[b'\x05\0'],
                 'reset':[b'\x06'],'mode':[b'\x09'+bytes([mode=='compact'])],'diagnostics':[b'\x08']}
        if action not in choices:raise ValueError('Unknown MQTT action')
        requests=choices[action]
    for request in requests:
        raw=yield 0x90,request
    if action=='diagnostics':
        if len(raw)!=16:raise InvalidResponse('Invalid MQTT diagnostics')
        return dict(zip(('tls_error','tls_stack','certificate_verify_flags','worker_stage'),struct.unpack('<4i',raw)))
    return mqtt_decode(raw)


def connection_requests(action='status', *, link=None, mode='compact'):
    """Set route and mode; caller must disconnect after the final accepted reply.

    Wi-Fi credentials use the existing `network save/connect` public commands;
    MQTT broker/CA use mqtt_requests. No secret is returned in status.
    """
    if action=='status':return connection_decode((yield 0x91,b''))
    if action!='set' or link not in ('off','ble','mqtt') or mode not in ('compact','full'):
        raise ValueError('Supply link off/ble/mqtt and mode compact/full')
    before=connection_decode((yield 0x91,b''))
    if link=='mqtt' and (not before['mqtt']['broker'] or (before['mqtt']['tls'] and not before['mqtt']['ca_saved'])):
        raise ValueError('Configure the MQTT broker and CA first')
    yield 0x90,b'\x05\0'
    yield 0x90,b'\x09'+bytes([mode=='compact'])
    yield 0x8f,bytes([link=='ble' and mode=='compact'])
    if link=='mqtt':yield 0x90,b'\x05\1'
    # Last request: main loop changes pages only after replying. An existing
    # GATT connection survives page changes until the caller disconnects.
    yield 0x68,bytes([6 if link=='ble' else 0])
    return dict(accepted=True,link=link,mode=mode,reconnect_required=True)
