"""Transport-neutral CLI operations and the Runtime binary response formats."""
import getpass
import json
import os
import struct
import time

from .common import InvalidResponse, kind_number, sensor_record
from .connection import connection_requests, mqtt_requests, ha_reporting_requests

SETTINGS_FIELDS = (
    'version battery_percent blue_percent backlight_auto manual_permille idle_timeout_s '
    'start_page double_click_record hold_window_ms page_order ra_source language '
    'show_chromaticity show_debug hidden_pages boot_confirm'
).split()
RECORDER_FIELDS = (
    'interval_s flush_samples batches records pending capacity flash_offset flash_bytes '
    'retention_seconds next_batch next_row done read_count last_error'
).split()
PUBLIC_COMMANDS = {
    'environment', 'command', 'read', 'waveform', 'backlight', 'settings', 'network', 'recorder',
    'board', 'boot', 'app', 'flash', 'live', 'info', 'ha', 'connection', 'mqtt', 'rtc',
}


def unpack(fmt, data):
    if len(data) != struct.calcsize(fmt):
        raise InvalidResponse('Unexpected command response size')
    return struct.unpack(fmt, data)


def settings_decode(data):
    fields = unpack('<25I', data)
    return dict(zip(SETTINGS_FIELDS, (*fields[:9], list(fields[9:19]), *fields[19:])))


def wifi_decode(data):
    fields = unpack('<10I4i32s6s6s4s4s4s', data)
    names = ('mode connected has_ip scanning scan_count scan_stored channel auth ssid_len '
             'clients rssi_dbm tx_power power_save reason').split()
    if fields[8] > 32:
        raise InvalidResponse('Invalid SSID size')
    return dict(zip(names, fields[:14]), ssid=fields[14][:fields[8]].decode('utf-8', 'replace'),
                mac=fields[15].hex(':'), bssid=fields[16].hex(':'),
                ip='.'.join(map(str, fields[17])), netmask='.'.join(map(str, fields[18])),
                gateway='.'.join(map(str, fields[19])))


def operation(args, device):
    """Yield requests one at a time, returning the decoded result."""
    command, action = args.command, args.action
    if command == 'environment':
        deadline = time.monotonic() + args.timeout
        while True:
            status, temperature, humidity, timestamp, thermal = unpack('<iiIII', (yield 0x6b, b''))
            if status != 1 or time.monotonic() >= deadline:
                break
        names = {0: 'ok', 1: 'busy', -1: 'invalid', -2: 'io_error',
                 -3: 'timeout', -4: 'crc_error', -5: 'uncalibrated'}
        if status not in names:
            raise InvalidResponse('Unknown AHT30 status')
        result = {'sensor': 'AHT30', 'status': names[status], 'code': status,
                  'thermal_flags': thermal, 'heated': bool(thermal & 1)}
        if status == 0:
            result.update(temperature_c=temperature / 1000,
                          humidity_percent=humidity / 1000, timestamp_ms=timestamp)
        return result
    if command == 'command':
        return {'hex': (yield args.op, bytes.fromhex(args.hex)).hex()}
    if command == 'rtc':
        request = bytes([5]) if action == 'status' else bytes([5, action == 'enable'])
        enabled, = unpack('<B', (yield 0x8c, request))
        if enabled > 1 or (action != 'status' and enabled != request[1]):
            raise InvalidResponse('Unexpected RTC switch state')
        return {'enabled': bool(enabled)}
    if command == 'connection':
        return (yield from connection_requests(action,link=args.link,mode=args.data_mode))
    if command == 'mqtt':
        options=dict(mode=args.data_mode)
        if action=='sleep-configure':
            options.update(sleep_enabled=None if args.sleep_enabled is None else args.sleep_enabled=='on',sleep_interval_s=args.interval_s)
        if action=='configure':
            tls=args.mqtt_transport=='tls'
            if tls and not args.ca:raise ValueError('Supply --ca for TLS')
            password=os.environ[args.password_env] if args.password_env else getpass.getpass('MQTT password: ')
            options.update(broker=args.broker,port=args.broker_port,interval_s=args.interval_s if args.interval_s is not None else 10,username=args.username,password=password,ca=args.ca.read_bytes() if tls else None,tls=tls)
        return (yield from mqtt_requests(action,**options))
    if command == 'ha':
        if action.startswith('reporting-'):
            return (yield from ha_reporting_requests(action.removeprefix('reporting-')))
        if action in ('live-status', 'live-enable', 'live-disable'):
            request = b'' if action == 'live-status' else bytes([action == 'live-enable'])
            enabled, = unpack('<B', (yield 0x8f, request))
            if enabled > 1:
                raise InvalidResponse('Invalid live BTHome setting')
            return {'enabled': bool(enabled)}
        request = b''
        if action == 'configure':
            if args.interval_s is None or not 15 <= args.interval_s <= 3600:
                raise ValueError('Supply --interval-s between 15 and 3600')
            request = struct.pack('<H', args.interval_s)
        elif action in ('start', 'cancel'):
            request = bytes([action == 'start'])
        interval, armed = unpack('<HB', (yield 0x8e, request))
        return {'interval_s': interval, 'armed': bool(armed)}
    if command == 'info':
        version_info = yield 1, b''
        fields = unpack('<11I', (yield 2, b''))
        version, product, board, chip, serial, mode = unpack('<I16s16s8s12sI', (yield 4, b''))
        if version != 1 or len(version_info) != 60 or fields[3] != mode:
            raise InvalidResponse('Unknown device identity')
        def label(value):
            return value.split(b'\0', 1)[0].decode('ascii', 'replace')
        return dict(product=label(product), board=label(board), chip=label(chip), device_id=label(serial),
                    mode=mode, boot_profile=fields[2], api=fields[9] if mode == 2 else None,
                    version=label(version_info[28:60]))
    if command in ('board', 'boot') or (command == 'app' and action == 'status'):
        op = {'board': 0x50, 'boot': 3, 'app': 0x40}[command]
        data = yield op, b''
        if command == 'app':
            names = ('valid running auto_start version received capacity app_id app_version '
                     'runtime_api capabilities').split()
            return dict(zip(names, unpack('<4B6I', data)))
        return {'hex': data.hex()}
    if command == 'app':
        yield 0x87, bytes([action == 'start'])
        return {'accepted': True}
    if command == 'live':
        raw = yield 0x8a, b''
        if len(raw) != 604:
            raise InvalidResponse('Invalid live measurement payload')
        frames = []
        for kind in range(1, 7):
            at = 4 + (kind-1)*100
            error = unpack('<i', raw[at:at+4])[0]
            frame = {'kind': kind, 'error': error}
            if not error:
                _, timestamp, integration, gain, flags, count, *values = unpack('<24I', raw[at+4:at+100])
                frame.update(timestamp_ms=timestamp, integration_us=integration, gain_milli=gain,
                             flags=flags, values=values[:count])
            frames.append(sensor_record(frame, args.transport, device))
        return {'device_ms': unpack('<I', raw[:4])[0], 'frames': frames}
    if command == 'read':
        raw = yield 0x5e, bytes([kind_number(args.kind)])
        kind, timestamp, integration, gain, flags, count, *values = unpack('<24I', raw)
        if kind != kind_number(args.kind) or not 1 <= count <= 18:
            raise InvalidResponse('Invalid cached sensor response')
        return sensor_record(dict(kind=kind, error=0, timestamp_ms=timestamp,
                                  integration_us=integration, gain_milli=gain, flags=flags,
                                  values=values[:count]), args.transport, device)
    if command == 'backlight':
        if args.value == 'query':
            data = b''
        elif args.value == 'release':
            data = b'\xff\xff'
        else:
            level = int(args.value or '-1')
            if not 0 <= level <= 1000:
                raise ValueError('Supply --value 0..1000, query, or release')
            data = struct.pack('<H', level)
        return {'permille': unpack('<I', (yield 0x53, data))[0]}
    if command == 'settings':
        if action == 'get':
            return settings_decode((yield 0x67, b''))
        if action == 'reset':
            return settings_decode((yield 0x81, b''))
        if not args.json_file:
            raise ValueError('settings set requires --json-file')
        changes = json.loads(args.json_file.read_text())
        if not isinstance(changes, dict) or changes.keys() - (set(SETTINGS_FIELDS) - {'version'}):
            raise ValueError('Unknown or read-only settings fields')
        current = settings_decode((yield 0x67, b''))
        current.update(changes)
        words = [current[key] for key in SETTINGS_FIELDS[:9]]
        words.extend(current['page_order'])
        words.extend(current[key] for key in SETTINGS_FIELDS[10:])
        if len(words) != 25 or any(type(value) is not int or not 0 <= value <= 0xffffffff for value in words):
            raise ValueError('Settings require unsigned integers and a ten-entry page order')
        return settings_decode((yield 0x81, struct.pack('<25I', *words)))
    if command == 'network':
        if action == 'status':
            status = wifi_decode((yield 0x85, b'\0'))
            status['saved'] = bool(unpack('<B', (yield 0x80, b''))[0])
            return status
        if action == 'forget':
            yield 0x80, b'\0'
            return {'saved': False}
        if action == 'scan':
            yield 0x86, b''
            return {'accepted': True}
        if action == 'scan-results':
            first = wifi_decode((yield 0x86, b'\0'))
            items = [first] if first['scan_stored'] else []
            for index in range(1, min(first['scan_stored'], 16)):
                items.append(wifi_decode((yield 0x86, bytes([index]))))
            return {'count': first['scan_count'], 'networks': items}
        if action == 'restore':
            yield 0x85, b'\1'
            return {'accepted': True}
        if args.ssid is None:
            raise ValueError('Supply --ssid')
        ssid = args.ssid.encode()
        if args.password_env:
            if args.password_env not in os.environ:
                raise ValueError('Password environment variable is not set')
            password = os.environ[args.password_env]
        else:
            password = getpass.getpass('Wi-Fi password (empty for open network): ')
        if not 1 <= len(ssid) <= 32 or b'\0' in ssid or (password and
                (not 8 <= len(password) <= 63 or any(not 32 <= ord(c) <= 126 for c in password))):
            raise ValueError('SSID must be 1–32 bytes and password empty or 8–63 printable ASCII characters')
        yield 0x80, bytes([len(ssid)]) + ssid + password.encode('ascii')
        if action == 'connect':
            yield 0x85, b'\1'
        return {'saved': True, 'connect_requested': action == 'connect'}
    if command == 'recorder':
        op = {'status': 0, 'configure': 1, 'start': 2, 'read': 3}[action]
        data = bytes([op])
        if op in (1, 3):
            interval = 30 if args.interval_s is None else args.interval_s
            values = (interval, args.flush_samples) if op == 1 else (args.batch, args.row)
            if any(not 0 <= value <= 0xffffffff for value in values):
                raise ValueError('Recorder parameters must be unsigned 32-bit integers')
            data += struct.pack('<2I', *values)
        response = yield 0x82, data
        if op == 2:
            return {'accepted': True}
        fields = unpack('<13Ii5I144H', response)
        if fields[12] > 8:
            raise InvalidResponse('Invalid recorder batch size')
        return dict(zip(RECORDER_FIELDS, fields[:14]),
                    batch_info=dict(zip(('boot_id', 'first_slot_ms', 'interval_s', 'gain_milli',
                                         'integration_us'), fields[14:19])),
                    rows=[list(fields[19+i*18:37+i*18]) for i in range(fields[12])])
    if command == 'flash':
        op = ('read', 'start', 'stop', 'reset', 'configure').index(action)
        payload = bytes([op]) + (bytes.fromhex(args.hex) if op == 4 else b'')
        names = ('flags detected valid invalid selected gain_milli deviation_ppm timestamp_ms cct '
                 'x_micro y_micro duv_micro error millilux_seconds revision').split()
        return dict(zip(names, unpack('<11I2i2I', (yield 0x83, payload))))
    if command == 'waveform':
        values = []
        timestamp = total = 0
        while not values or len(values) < total:
            raw = yield 0x84, struct.pack('<IH', timestamp, len(values)) if values else b''
            if len(raw) < 102 or len(raw) % 2:
                raise InvalidResponse('Invalid waveform page')
            stamp = unpack('<I', raw[4:8])[0]
            count = unpack('<I', raw[96:100])[0]
            if not 1 <= count <= 512 or (values and (stamp, count) != (timestamp, total)):
                raise InvalidResponse('Waveform snapshot changed')
            timestamp, total = stamp, count
            values.extend(struct.unpack(f'<{(len(raw)-100)//2}H', raw[100:]))
            if len(values) > total:
                raise InvalidResponse('Invalid waveform sample count')
        return {'timestamp_ms': timestamp, 'values': values}


def upload_app(path, block_size=236):
    """Wire transaction shared by USB, BLE and Wi-Fi update adapters."""
    from pathlib import Path
    from secrets import randbelow
    from zlib import crc32

    if block_size not in (236,1024):raise ValueError("unsupported App update block size")
    if not path:
        raise ValueError('update app requires --package')
    image = Path(path).read_bytes()
    if len(image) < 65536:
        raise ValueError('Expected a packed App image')
    sequence = randbelow(65536)

    def request(op, data=b''):
        nonlocal sequence
        sequence = (sequence + 1) % 65536
        header = struct.pack('<BBH', 1, op, sequence)
        response = yield header + data
        if not 5 <= len(response) <= 244 or response[:4] != header:
            raise InvalidResponse('Invalid App update response')
        from .common import command_result
        command_result(op, response[4], response[5:])

    yield from request(3, struct.pack('<II', len(image), crc32(image)))
    for offset in range(0, len(image), block_size):
        yield from request(4, struct.pack('<I', offset) + image[offset:offset + block_size])
    yield from request(5)
    return {'committed': True, 'bytes': len(image)}
