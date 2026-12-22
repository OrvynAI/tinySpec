"""USB management reuses the audited OIAP client, locks and installation preflight."""
from collections import deque
import contextlib
import json
import os
from pathlib import Path
import sys
import time
from types import SimpleNamespace
from .common import InvalidResponse, TransportError, sensor_record, timeout_value, command_request, command_result


def backend():
    try:
        from ._backend import device, sdk
    except ModuleNotFoundError as error:
        if error.name != __package__ + '._backend': raise
        import device
        import sdk
    return device, sdk


class UsbClient:
    transport = 'usb'
    capabilities = ('command', 'scan', 'info', 'board', 'boot', 'app_status', 'app_start', 'app_stop',
                    'stream_passive', 'iap_enter', 'runtime_verify', 'runtime_start', 'update_app', 'update_runtime')

    def __init__(self, port='', timeout=10, release=None, progress=None):
        self.port = port
        self.timeout = timeout_value(timeout)
        location = release or os.environ.get('TINYSPEC_SDK')
        root = Path(__file__).resolve().parents[2]
        self.release = Path(location).resolve() if location else (root if (root/'sdk.json').is_file() else None)
        self.progress = progress or sys.stderr
        self.client = None
        self.events = deque(maxlen=512)
        self.dropped = 0

    @staticmethod
    def scan():
        from serial.tools.list_ports import comports
        return [dict(port=p.device, serial_number=p.serial_number, description=p.description)
                for p in comports() if p.vid == 0x303a]

    def _profile(self):
        _, sdk = backend()
        if self.release: return next(iter(sdk.descriptions(sdk.description(self.release)).values()))['profile']
        root = Path(__file__).resolve().parents[2]
        path = Path(__file__).with_name('target.json')
        if not path.is_file(): path = root/'targets/esp32c3/profile.json'
        return json.loads(path.read_text())

    def connect(self):
        if self.client is not None: return self
        device, sdk = backend()
        profile=self._profile()
        self.args = SimpleNamespace(p=profile, port=self.port, baud=115200,
                                    stop_timeout=self.timeout, connect_timeout=self.timeout)
        if self.release:
            self.args.__dict__.update(sdk.connection_options(sdk.description(self.release),self.release))
        elif 'layouts' in profile:
            self.args.layout='auto'
            self.args.layout_profiles={}
            for name,overrides in profile['layouts'].items():
                candidate={k:v for k,v in profile.items() if k!='layouts'}
                candidate.update(overrides); candidate['layout']=name
                self.args.layout_profiles[name]=candidate
        client = device.Client(self.args)
        client.on_event = self._event
        try:
            identity = client.identity()
            with contextlib.redirect_stdout(self.progress): client.verify_product(identity)
        except BaseException:
            client.close()
            raise
        self.client = client
        self.port = client.port
        return self

    def close(self):
        client, self.client = self.client, None
        if client is not None: client.close()

    def __enter__(self): return self.connect()

    def __exit__(self, *args): self.close()

    def _event(self, raw):
        if len(self.events) == self.events.maxlen: self.dropped += 1
        try:
            value = json.loads(raw)
            if isinstance(value, dict) and value.get('type') == 'tinyspec.sensor':
                row = sensor_record(value, 'usb', self.port)
                row['acquisition'] = 'passive_app_log'
            else: row = dict(type='tinyspec.log', version=1, transport='usb', data=value)
        except (ValueError, UnicodeError, InvalidResponse):
            row = dict(type='tinyspec.log', version=1, transport='usb', text=raw.decode(errors='replace'))
        self.events.append(row)

    def command(self, op, payload=b''):
        command_request(op, payload)
        self.connect()
        device, _ = backend()
        try:
            return self.client.request(op, payload, self.timeout)
        except device.DeviceStatusError as error:
            return command_result(op, error.status, b'')

    def update_exchange(self, packet):
        self.connect()
        return self.client.request(0x89, packet, self.timeout)

    def info(self):
        self.connect()
        return self.client.identity()

    def board(self):
        if self.info()['mode'] != 2: raise ValueError('Board diagnostics require Runtime')
        return self.client.board_info()

    def boot(self):
        self.connect()
        return self.client.boot_info()

    def app_status(self):
        if self.info()['mode'] != 2: raise ValueError('App management requires Runtime')
        return self.client.app_info()

    def app_start(self):
        device, _ = backend()
        info = self.app_status()
        with contextlib.redirect_stdout(self.progress): return device.start_app(self.client, info)

    def app_stop(self):
        self.app_status()
        self.client.stop()
        return self.client.app_info()

    def iap_enter(self):
        self.connect()
        self.client.enter()
        return self.client.identity()

    def runtime_verify(self):
        if self.info()['mode'] != 1: raise ValueError('Runtime verification requires IAP')
        self.client.request(0x14, timeout=30)
        return dict(verified=True)

    def runtime_start(self):
        if self.info()['mode'] != 1: raise ValueError('Runtime start requires IAP')
        with contextlib.redirect_stdout(self.progress): self.client.start_runtime()
        return self.client.wait_mode(2)

    def stream(self, count=0, kind=None, include_logs=False):
        """Receive existing App telemetry. No sampling RPC and no guaranteed delivery."""
        from .common import kind_number
        number = kind_number(kind) if kind else None
        if type(count) is not int or count < 0: raise ValueError('count must be nonnegative')
        if self.info()['mode'] != 2: raise ValueError('App telemetry requires Runtime')
        emitted = 0
        deadline = time.monotonic() + self.timeout
        while not count or emitted < count:
            self.client.request(1, timeout=min(self.timeout, max(.01, deadline-time.monotonic())))
            while self.events:
                row = self.events.popleft()
                if row['type'] != 'tinyspec.sensor' and not include_logs: continue
                if number and row.get('kind') != number: continue
                if self.dropped:
                    row = dict(row, dropped_events=self.dropped)
                    self.dropped = 0
                yield row
                emitted += 1
                deadline = time.monotonic() + self.timeout
                if count and emitted >= count: return
            if time.monotonic() >= deadline:
                raise TransportError('No matching App telemetry; ensure the official App is running')
            time.sleep(.05)

    def update(self, target, package=None):
        # Local release validation must happen before opening USB or stopping the App.
        device, sdk = backend()
        if target not in ('runtime', 'app'): raise ValueError('Update target must be runtime or app')
        if self.release is None: raise ValueError('Select an SDK release with --release or TINYSPEC_SDK')
        data = sdk.runtime_release(self.release) if target == 'runtime' else sdk.description(self.release)
        app = next(iter(sdk.descriptions(data).values()))['official_app']
        args = SimpleNamespace(action=target+'-install', package=package, app=app, port=self.port,
                               baud=115200, stop_timeout=self.timeout, connect_timeout=self.timeout)
        if target == 'app' and not package:
            args.package = 'official'
        # sdk.device_action owns the exclusive connection and rechecks local and device contracts.
        self.close()
        with contextlib.redirect_stdout(self.progress): sdk.device_action(data, args, self.release)
        return dict(installed=target, started=(target == 'runtime'), release=str(self.release))
