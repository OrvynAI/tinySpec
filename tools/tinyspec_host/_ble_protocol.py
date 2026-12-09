#!/usr/bin/env python3
"""tinySpec BLE acquisition CLI; stdout is JSON Lines, diagnostics go to stderr."""
import argparse
import asyncio
from datetime import datetime, timezone
import json
import struct
import sys

SERVICE = 'c0ffee00-0054-494e-5953-504554530001'
VALUE = 'c0ffee00-0054-494e-5953-504554530002'
KINDS = {'spectral': 1, 'uv': 2, 'als': 3, 'flicker': 4, 'color': 5, 'illuminance': 6}


def decode(data, request):
    if len(data) < 8 or data[:5] != request:
        return None
    error = struct.unpack_from('b', data, 5)[0]
    row = {'type': 'tinyspec.sensor', 'version': 1, 'kind': request[2], 'error': error}
    if error:
        return row
    if request[2] == 9:
        if len(data) != 12:
            raise ValueError('invalid backlight response length')
        level = struct.unpack_from('<I', data, 8)[0]
        if level > 1000:
            raise ValueError('invalid backlight level')
        row.update(type='tinyspec.backlight', brightness_permille=level)
    elif request[2] == 7:
        if len(data) < 16 or (len(data) - 16) % 2:
            raise ValueError('invalid waveform response')
        timestamp, total = struct.unpack_from('<II', data, 8)
        row.update(timestamp_ms=timestamp, total=total,
                   values=list(struct.unpack_from(f'<{(len(data)-16)//2}H', data, 16)))
    else:
        if len(data) != 104:
            raise ValueError('invalid sensor response length')
        sensor, timestamp, integration, gain, flags, count, *values = struct.unpack_from('<24I', data, 8)
        if sensor != (1 if request[2] in (8, 10) else request[2]) or count > 18:
            raise ValueError('invalid sensor response')
        row.update(kind=sensor, timestamp_ms=timestamp, integration_us=integration,
                   gain_milli=gain, flags=flags, values=values[:count])
    return row


class Device:
    def __init__(self, client, timeout=10):
        self.client, self.timeout, self.sequence = client, timeout, 0

    async def read(self, kind, offset=0):
        timeout = self.timeout
        if kind == 10:
            timings = (50040, 25020, 10008, 5004, 2502, 100080, 200160, 500400, 799806, 2001600, 5004000)
            if offset >> 8 < len(timings):
                timeout = max(timeout, 3 * timings[offset >> 8] / 1e6 + 5)
        self.sequence = (self.sequence + 1) % 256
        request = struct.pack('<BBBH', 1, self.sequence, kind, offset)
        await asyncio.wait_for(self.client.write_gatt_char(VALUE, request, response=True), timeout)
        async def response():
            while True:
                row = decode(bytes(await self.client.read_gatt_char(VALUE)), request)
                if row is not None:
                    return row
                await asyncio.sleep(.03)
        return await asyncio.wait_for(response(), timeout)

    async def waveform(self):
        first = await self.read(7)
        if first['error']:
            return first
        values = first['values'][:]
        total = first.pop('total')
        if not 0 < total <= 512 or not values:
            raise ValueError('invalid waveform size')
        while len(values) < total:
            part = await self.read(7, len(values))
            if part['error'] or part['timestamp_ms'] != first['timestamp_ms'] or part['total'] != total or not part['values']:
                raise RuntimeError('waveform snapshot changed or unavailable')
            values.extend(part['values'])
        first.update(type='tinyspec.waveform', values=values)
        return first


async def run(args):
    from bleak import BleakClient, BleakScanner
    def matches(device, adv):
        name = adv.local_name or device.name or ''
        return ((device.address.casefold() == args.device.casefold() or name.casefold() == args.device.casefold())
                if args.device else name.casefold().startswith('tinyspec'))
    if args.action == 'scan':
        devices = await BleakScanner.discover(timeout=args.timeout, return_adv=True)
        for device, adv in devices.values():
            if args.all or matches(device, adv):
                print(json.dumps({'name': adv.local_name or device.name, 'address': device.address, 'rssi_dbm': adv.rssi}))
        return
    device = await BleakScanner.find_device_by_filter(matches, timeout=args.timeout)
    if device is None:
        raise RuntimeError('tinySpec not found; enter the Bluetooth page on the device')
    async with BleakClient(device, timeout=args.timeout) as client:
        meter = Device(client, args.timeout)
        for index in range(args.count):
            kinds = KINDS.values() if args.kind == 'all' else [KINDS[args.kind]]
            for kind in kinds:
                row = await meter.read(kind)
                row['device'] = device.address
                row['observed_at'] = datetime.now(timezone.utc).isoformat()
                print(json.dumps(row), flush=True)
            if args.waveform:
                print(json.dumps(await meter.waveform()), flush=True)
            if index + 1 < args.count:
                await asyncio.sleep(args.interval)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['scan', 'read'])
    parser.add_argument('--device', default='', help='BLE address, macOS UUID, or advertised name')
    parser.add_argument('--timeout', type=float, default=10)
    parser.add_argument('--all', action='store_true', help='scan all nearby devices')
    parser.add_argument('--kind', choices=['all', *KINDS], default='all')
    parser.add_argument('--count', type=int, default=1)
    parser.add_argument('--interval', type=float, default=1)
    parser.add_argument('--waveform', action='store_true')
    args = parser.parse_args()
    if args.count < 1 or args.timeout <= 0 or args.interval < 0:
        parser.error('count and timeout must be positive; interval must be nonnegative')
    try:
        asyncio.run(run(args))
    except (RuntimeError, ValueError, OSError, asyncio.TimeoutError, ImportError) as error:
        parser.exit(1, f'{error}\n')


if __name__ == '__main__':
    main()
