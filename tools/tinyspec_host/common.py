"""Shared errors and lossless sensor records; no inferred units or fabricated data."""
from datetime import datetime, timezone
import math

KINDS = {'spectral': 1, 'uv': 2, 'als': 3, 'flicker': 4, 'color': 5, 'illuminance': 6}


class TinySpecError(ValueError):
    code = 'device_error'


class DeviceBusy(TinySpecError):
    code = 'busy'


class UnsupportedOperation(TinySpecError):
    code = 'unsupported'


class InvalidResponse(TinySpecError):
    code = 'invalid_response'


class TransportError(TinySpecError):
    code = 'transport_error'


def timeout_value(value):
    if not isinstance(value, (int, float)) or isinstance(value, bool) or not math.isfinite(value) or value <= 0:
        raise ValueError('timeout must be finite and positive')
    return value


def kind_number(kind):
    if isinstance(kind, str):
        if kind not in KINDS: raise UnsupportedOperation(f'Unsupported sensor kind: {kind}')
        return KINDS[kind]
    if type(kind) is not int or kind not in KINDS.values():
        raise UnsupportedOperation(f'Unsupported sensor kind: {kind}')
    return kind


def uint(value):
    return type(value) is int and 0 <= value <= 0xffffffff


def sensor_record(frame, transport, device):
    if not isinstance(frame, dict) or type(frame.get('kind')) is not int or frame.get('kind') not in KINDS.values():
        raise InvalidResponse('Invalid sensor kind')
    error = frame.get('error')
    if type(error) is not int or not -128 <= error <= 0:
        raise InvalidResponse('Invalid sensor error')
    row = dict(type='tinyspec.sensor', version=1, transport=transport, device=device,
               observed_at=datetime.now(timezone.utc).isoformat(), kind=frame['kind'], error=error)
    if not error:
        for key in ('timestamp_ms', 'integration_us', 'gain_milli', 'flags'):
            if not uint(frame.get(key)): raise InvalidResponse(f'Invalid sensor {key}')
            row[key] = frame[key]
        values = frame.get('values')
        if not isinstance(values, list) or not 1 <= len(values) <= 18 or not all(uint(v) for v in values):
            raise InvalidResponse('Invalid sensor values')
        if frame['kind'] == 1 and len(values) != 18:
            raise InvalidResponse('Spectral frames require 18 raw slots')
        row['values'] = values[:]
    return row


def stream_options(count, interval):
    if type(count) is not int or count < 0: raise ValueError('count must be nonnegative')
    if not isinstance(interval,(int,float)) or not math.isfinite(interval) or interval < 0:
        raise ValueError('interval must be nonnegative and finite')


def sample_key(row):
    return row['kind'], row['error'], row.get('timestamp_ms')


def command_request(op, payload):
    if type(op) is not int or not 0 <= op <= 255 or not isinstance(payload, bytes) or len(payload) > 100:
        raise ValueError('Command requires an 8-bit operation and up to 100 payload bytes')
    return bytes([op]) + payload


def command_result(op, status, data):
    if status == 5:
        raise UnsupportedOperation(f'Device does not support operation 0x{op:02x}')
    if status == 7:
        raise DeviceBusy(f'Device operation 0x{op:02x} returned status 7')
    if status:
        raise TinySpecError(f'Device operation 0x{op:02x} returned status {status}')
    return data
