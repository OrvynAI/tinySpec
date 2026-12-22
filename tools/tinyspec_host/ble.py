"""BLE client for the official App's acquisition GATT service."""
import asyncio
import time
from .common import (KINDS, InvalidResponse, TinySpecError, TransportError,
                     command_request, command_result, kind_number, sensor_record, timeout_value, stream_options, sample_key)


def protocol():
    try:
        from . import _ble_protocol
        return _ble_protocol
    except ImportError:
        import tinyspec
        return tinyspec


class BleClient:
    transport = 'ble'
    capabilities = ('command', 'scan', 'read', 'stream', 'waveform', 'backlight')

    def __init__(self, device='', timeout=10, reconnects=1):
        self.device = device
        self.timeout = timeout_value(timeout)
        if type(reconnects) is not int or not 0 <= reconnects <= 2:
            raise ValueError('reconnects must be 0..2')
        self.reconnects = reconnects
        self.client = None
        self.meter = None
        self._lock = asyncio.Lock()
        self._update_link = None

    @staticmethod
    async def scan(timeout=10):
        from bleak import BleakScanner
        timeout_value(timeout)
        SERVICE = protocol().SERVICE
        found = await BleakScanner.discover(timeout=timeout, return_adv=True)
        return [dict(name=adv.local_name or dev.name, address=dev.address, rssi_dbm=adv.rssi)
                for dev, adv in found.values()
                if (adv.local_name or dev.name or '').lower().startswith('tinyspec') or
                SERVICE in [s.lower() for s in (adv.service_uuids or [])]]

    async def connect(self):
        if self.client is not None: return self
        from bleak import BleakClient as NativeClient
        Device = protocol().Device
        # Resolve a name explicitly and reject ambiguity instead of taking the first device.
        devices = await self.scan(self.timeout)
        matches = [d for d in devices if not self.device or self.device.casefold() in
                   (d['address'].casefold(), (d['name'] or '').casefold())]
        if len(matches) != 1:
            raise TransportError('Select one tinySpec by BLE address; found '+str(len(matches))+' matches')
        self.device = matches[0]['address']
        client = NativeClient(self.device, timeout=self.timeout)
        try:
            await asyncio.wait_for(client.connect(), self.timeout)
        except BaseException:
            try: await asyncio.wait_for(client.disconnect(), self.timeout)
            except Exception: pass
            raise
        self.client = client
        self.meter = Device(client, self.timeout)
        return self

    async def close(self):
        client, self.client, self.meter = self.client, None, None
        self._update_link = None
        if client is not None: await asyncio.wait_for(client.disconnect(), self.timeout)

    async def __aenter__(self): return await self.connect()

    async def __aexit__(self, *args): await self.close()

    async def _reading(self, operation):
        # Only reads reconnect/retry; never automatically replay a control command.
        async with self._lock:
            for attempt in range(self.reconnects + 1):
                try:
                    await self.connect()
                    return await operation(self.meter)
                except (InvalidResponse, TinySpecError, ValueError):
                    raise
                except Exception as error:
                    await self.close()
                    if attempt == self.reconnects:
                        raise TransportError('BLE read failed or timed out') from error

    async def command(self, op, payload=b''):
        command_request(op, payload)
        async with self._lock:
            await self.connect()
            return await asyncio.wait_for(self._exchange_command(op, payload), self.timeout)

    async def _exchange_command(self, op, payload):
        value = protocol().VALUE
        data = bytearray()
        token = (self.meter.sequence + 1) % 256
        total = None
        while True:
            self.meter.sequence = (self.meter.sequence + 1) % 256
            offset = len(data)
            header = bytes([3, self.meter.sequence, op]) + offset.to_bytes(2, 'little') + bytes([token])
            await self.client.write_gatt_char(value, header + (payload if not offset else b''), response=True)
            while True:
                raw = bytes(await self.client.read_gatt_char(value))
                if raw[:6] == header:
                    break
                await asyncio.sleep(.03)
            if not 12 <= len(raw) <= 212 or raw[7] or raw[10:12] != b'\0\0':
                raise InvalidResponse('Invalid BLE command response')
            command_result(op, raw[6], b'')
            size = int.from_bytes(raw[8:10], 'little')
            if total is None:
                total = size
            if size != total or size > 964 or offset + len(raw) - 12 > size or (len(raw) == 12 and offset < size):
                raise InvalidResponse('Invalid BLE command fragment')
            data.extend(raw[12:])
            if len(data) == total:
                return bytes(data)

    async def update_block_size(self):
        async with self._lock:
            await self.connect()
            if self._update_link is None:
                from .ble_update import BleUpdateLink
                self._update_link=BleUpdateLink(self.client,self.timeout)
                await self._update_link.prepare()
            return self._update_link.block_size

    async def update_exchange(self, packet):
        await self.update_block_size()
        async with self._lock:
            reply=await asyncio.wait_for(self._update_link.exchange(packet),self.timeout)
            if packet[1]==5 and len(reply)>=5 and not reply[4]:
                await self._update_link.wait_restart()
            return reply

    async def read(self, kind='spectral'):
        number = kind_number(kind)
        row = await self._reading(lambda meter: meter.read(number))
        return sensor_record(row, 'ble', self.device)

    async def stream(self, kind='spectral', count=0, interval=1):
        stream_options(count, interval)
        emitted, previous = 0, None
        deadline = time.monotonic() + self.timeout
        while not count or emitted < count:
            row = await self.read(kind)
            if sample_key(row) != previous:
                previous = sample_key(row)
                yield row
                emitted += 1
                deadline = time.monotonic() + self.timeout
            elif time.monotonic() >= deadline:
                raise TransportError('No new BLE sample timestamp')
            if not count or emitted < count: await asyncio.sleep(interval)

    async def waveform(self):
        row = await self._reading(lambda meter: meter.waveform())
        if not row.get('error'):
            values = row.get('values')
            if (not isinstance(values,list) or not 1 <= len(values) <= 512 or
                    any(type(v) is not int or not 0 <= v <= 65535 for v in values)):
                raise InvalidResponse('Invalid BLE waveform')
        return dict(row, type='tinyspec.waveform', transport='ble', device=self.device)

    async def backlight(self, value):
        if value == 'query': value = 65534
        elif value == 'release': value = 65535
        if type(value) is not int or not (0 <= value <= 1000 or value in (65534, 65535)):
            raise ValueError('backlight must be 0..1000, query, or release')
        async with self._lock:
            await self.connect()
            row = await self.meter.read(9, value)
            if row['error']: raise TinySpecError(f'Backlight command failed: {row["error"]}')
            return row
