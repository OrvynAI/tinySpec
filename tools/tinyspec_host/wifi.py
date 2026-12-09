"""Bounded HTTP client for the official App; mutations are never retried."""
import json
import socket
import time
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode, urlsplit
from urllib.request import (HTTPRedirectHandler, ProxyHandler, Request, build_opener)
from .common import (InvalidResponse, TinySpecError, TransportError, UnsupportedOperation,
                     kind_number, sensor_record, timeout_value, uint, stream_options, sample_key)


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs): return None


class WifiClient:
    transport = 'wifi'
    capabilities = ('read', 'stream', 'live', 'info', 'settings', 'network_scan',
                    'network_connect', 'recorder_status', 'recorder_read', 'recorder_config', 'recorder_start')

    def __init__(self, host='192.168.4.1', timeout=5, retries=1):
        base = host if '://' in host else 'http://' + host
        parsed = urlsplit(base)
        if (parsed.scheme != 'http' or not parsed.hostname or parsed.username or parsed.password or
                parsed.path not in ('', '/') or parsed.query or parsed.fragment):
            raise ValueError('host must be an HTTP device host, without credentials or a path')
        self.base = base.rstrip('/')
        self.timeout = timeout_value(timeout)
        if type(retries) is not int or not 0 <= retries <= 2: raise ValueError('retries must be 0..2')
        self.retries = retries
        self.opener = build_opener(ProxyHandler({}), NoRedirect())

    def _request(self, path, form=None, post=False):
        payload = urlencode(form or {}).encode() if post else None
        if payload is not None and len(payload) > 1024: raise ValueError('Device form exceeds 1024 bytes')
        request = Request(self.base + path, data=payload, method='POST' if post else 'GET',
                          headers={'Content-Type': 'application/x-www-form-urlencoded', 'Connection': 'close'})
        for attempt in range(1 if post else self.retries + 1):
            try:
                with self.opener.open(request, timeout=self.timeout) as response:
                    raw = response.read(65537)
                if len(raw) > 65536: raise InvalidResponse('Device response exceeds 64 KiB')
                try: data = json.loads(raw)
                except (ValueError, UnicodeError) as error: raise InvalidResponse('Device returned invalid JSON') from error
                if not isinstance(data, dict): raise InvalidResponse('Expected a JSON object')
                return data
            except HTTPError as error:
                # Do not echo a request body or credentials in errors.
                raise TinySpecError(f'Device HTTP status {error.code} for {path}') from error
            except (URLError, TimeoutError, socket.timeout, OSError) as error:
                if post or attempt == self.retries:
                    detail = '; command outcome is unknown; query status before retrying' if post else ''
                    raise TransportError('Device HTTP request failed'+detail) from error

    def info(self): return self._request('/api/status')

    def live(self):
        data = self._request('/api/live')
        frames = data.get('frames')
        if not uint(data.get('device_ms')) or not isinstance(frames, list):
            raise InvalidResponse('Invalid live measurement snapshot')
        seen = set()
        for frame in frames:
            row = sensor_record(frame, 'wifi', self.base)
            if row['kind'] in seen: raise InvalidResponse('Duplicate sensor frame')
            seen.add(row['kind'])
        return data

    def read(self, kind='spectral'):
        number = kind_number(kind)
        for frame in self.live()['frames']:
            if frame['kind'] == number: return sensor_record(frame, 'wifi', self.base)
        raise UnsupportedOperation(f'Sensor {number} is not present in the device snapshot')

    def stream(self, kind='spectral', count=0, interval=1):
        stream_options(count, interval)
        emitted, previous = 0, None
        deadline = time.monotonic() + self.timeout
        while not count or emitted < count:
            row = self.read(kind)
            if sample_key(row) != previous:
                previous = sample_key(row)
                yield row
                emitted += 1
                deadline = time.monotonic() + self.timeout
            elif time.monotonic() >= deadline:
                raise TransportError('No new Wi-Fi sample timestamp')
            if not count or emitted < count: time.sleep(interval)

    def settings(self): return self._request('/api/settings')

    def set_settings(self, changes):
        if not isinstance(changes, dict): raise ValueError('settings must be a JSON object')
        bounds = dict(battery_percent=(0,1), blue_percent=(0,1), backlight_auto=(0,1), manual_permille=(10,1000),
                      idle_timeout_s=(0,3600), start_page=(0,8), double_click_record=(0,1),
                      hold_window_ms=(500,10000), ra_source=(0,1), language=(0,1))
        if set(changes) - (set(bounds) | {'page_order'}): raise ValueError('Unknown device setting')
        current = self.settings()
        required = set(bounds) - {'ra_source','language'}
        if not required <= current.keys(): raise InvalidResponse('Incomplete device settings')
        values = {key:current[key] for key in bounds if key in current}
        values['page_order'] = current.get('page_order')
        values.update(changes)
        form = {}
        for key, (lo, hi) in bounds.items():
            if key not in values: continue  # Older firmware may not expose optional fields.
            value = values[key]
            if type(value) is not int or not lo <= value <= hi: raise ValueError(f'Invalid setting: {key}')
            if key == 'idle_timeout_s' and 0 < value < 30: raise ValueError('idle_timeout_s must be 0 or 30..3600')
            form[key] = value
        order = values['page_order']
        if not isinstance(order, list) or len(order) != 8 or any(type(v) is not int for v in order) or set(order) != set(range(8)):
            raise ValueError('page_order must be a permutation of 0..7')
        form.update((f'page_{i}', value) for i, value in enumerate(order))
        return self._request('/api/settings', form, post=True)

    def reset_settings(self): return self._request('/api/settings/reset', post=True)

    def network_scan(self, start=False): return self._request('/api/scan', post=start)

    def connect_network(self, ssid, password):
        if not isinstance(ssid, str) or not 1 <= len(ssid.encode()) <= 32 or '\0' in ssid:
            raise ValueError('SSID must contain 1..32 UTF-8 bytes')
        if not isinstance(password, str) or (password and not 8 <= len(password) <= 63) or any(not 32 <= ord(c) <= 126 for c in password):
            raise ValueError('Password must be empty or 8..63 printable ASCII characters')
        return self._request('/connect', dict(ssid=ssid, password=password), post=True)

    def recorder_status(self): return self._request('/api/recorder')

    def recorder_read(self, batch=0, row=0):
        if any(type(v) is not int or not 0 <= v <= 999999 for v in (batch, row)):
            raise ValueError('Record cursors must be 0..999999')
        return self._request('/api/recorder/read', dict(batch=batch, row=row), post=True)

    def recorder_config(self, interval_s, flush_samples):
        if type(interval_s) is not int or not 5 <= interval_s <= 86400 or type(flush_samples) is not int or not 1 <= flush_samples <= 8:
            raise ValueError('Recorder interval must be 5..86400 seconds; flush_samples must be 1..8')
        return self._request('/api/recorder/config', dict(interval_s=interval_s, flush_samples=flush_samples), post=True)

    def recorder_start(self): return self._request('/api/recorder/start', post=True)
