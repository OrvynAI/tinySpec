"""Unified tinySpec CLI. stdout is JSON Lines; diagnostics/progress use stderr."""
import argparse
import asyncio
import getpass
import json
import math
from pathlib import Path
import sys
import time
from . import BleClient, WifiClient, UsbClient
from .common import KINDS, TinySpecError, UnsupportedOperation


def emit(value): print(json.dumps(value, ensure_ascii=False), flush=True)


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('command', choices=['scan','capabilities','info','read','stream','waveform','backlight',
        'live','settings','network','recorder','board','boot','app','iap','update'])
    p.add_argument('action', nargs='?')
    p.add_argument('--transport', choices=['ble','wifi','usb'], required=True)
    p.add_argument('--device', default='', help='BLE name/address; ambiguous selection is rejected')
    p.add_argument('--host', default='192.168.4.1')
    p.add_argument('--port', default='')
    p.add_argument('--timeout', type=float, default=10)
    p.add_argument('--kind', choices=list(KINDS), default='spectral')
    p.add_argument('--count', type=int, default=None, help='stream records/polls; 0 means until Ctrl-C')
    p.add_argument('--interval', type=float, default=1)
    p.add_argument('--release', type=Path, help='SDK release directory for USB queries/updates')
    p.add_argument('--package', help='Existing App .xapp (update app only)')
    p.add_argument('--json-file', type=Path, help='JSON setting changes; unspecified fields are preserved')
    p.add_argument('--value', help='BLE diagnostic backlight: 0..1000, query, release')
    p.add_argument('--ssid')
    p.add_argument('--password-env', help='Read Wi-Fi password from this environment variable; otherwise prompt')
    p.add_argument('--batch', type=int, default=0)
    p.add_argument('--row', type=int, default=0)
    p.add_argument('--interval-s', type=int, default=30)
    p.add_argument('--flush-samples', type=int, default=8)
    return p


def ensure_supported(args):
    supported = {
        'ble': {'scan','capabilities','read','stream','waveform','backlight'},
        'wifi': {'capabilities','info','read','stream','live','settings','network','recorder'},
        'usb': {'scan','capabilities','info','stream','board','boot','app','iap','update'},
    }
    if args.command not in supported[args.transport]:
        raise UnsupportedOperation(f'{args.command} is not supported over {args.transport}')
    actions = {'settings':{'get','set','reset'},'network':{'status','scan','scan-results','connect'},
               'recorder':{'status','read','configure','start'},'app':{'status','start','stop'},
               'iap':{'enter','verify','start'},'update':{'runtime','app'}}
    if args.command in actions:
        if args.action not in actions[args.command]: raise ValueError(f'{args.command} action must be one of {sorted(actions[args.command])}')
    elif args.action: raise ValueError('This command does not accept an action')
    if not math.isfinite(args.timeout) or args.timeout <= 0: raise ValueError('timeout must be positive and finite')
    if args.count is not None and args.count < 0: raise ValueError('count must be nonnegative')
    if not math.isfinite(args.interval) or args.interval < 0: raise ValueError('interval must be nonnegative and finite')


async def run_ble(args):
    if args.command == 'scan': return await BleClient.scan(args.timeout)
    async with BleClient(args.device, args.timeout) as client:
        if args.command == 'waveform': return await client.waveform()
        if args.command == 'backlight':
            value = args.value
            if value not in ('query','release'):
                try: value = int(value)
                except (TypeError,ValueError): raise ValueError('Supply --value 0..1000, query, or release')
            return await client.backlight(value)
        if args.command == 'read': return await client.read(args.kind)
        async for record in client.stream(args.kind,args.count or 0,args.interval): emit(record)


def run_wifi(args):
    client = WifiClient(args.host, args.timeout)
    if args.command == 'info': return client.info()
    if args.command == 'live': return client.live()
    if args.command == 'read': return client.read(args.kind)
    if args.command == 'stream':
        for record in client.stream(args.kind,args.count or 0,args.interval): emit(record)
        return
    if args.command == 'settings':
        if args.action == 'get': return client.settings()
        if args.action == 'reset': return client.reset_settings()
        if not args.json_file: raise ValueError('settings set requires --json-file')
        return client.set_settings(json.loads(args.json_file.read_text()))
    if args.command == 'network':
        if args.action == 'status': return client.info()
        if args.action.startswith('scan'): return client.network_scan(start=args.action == 'scan')
        if args.ssid is None: raise ValueError('network connect requires --ssid')
        if args.password_env:
            import os
            if args.password_env not in os.environ: raise ValueError('Password environment variable is not set')
            password = os.environ[args.password_env]
        else: password = getpass.getpass('Wi-Fi password (empty for open network): ')
        return client.connect_network(args.ssid, password)
    if args.action == 'status': return client.recorder_status()
    if args.action == 'read': return client.recorder_read(args.batch, args.row)
    if args.action == 'configure': return client.recorder_config(args.interval_s, args.flush_samples)
    return client.recorder_start()


def run_usb(args):
    if args.command == 'scan': return UsbClient.scan()
    client = UsbClient(args.port, args.timeout, args.release)
    if args.command == 'update': return client.update(args.action, args.package)
    with client:
        if args.command in ('info','board','boot'): return getattr(client,args.command)()
        if args.command == 'app': return getattr(client,'app_'+args.action)()
        if args.command == 'iap':
            return getattr(client,{'enter':'iap_enter','verify':'runtime_verify','start':'runtime_start'}[args.action])()
        for record in client.stream(args.count or 0, args.kind): emit(record)


def main(argv=None):
    args = parser().parse_args(argv)
    try:
        ensure_supported(args)
        if args.command == 'capabilities':
            cls = {'ble':BleClient,'wifi':WifiClient,'usb':UsbClient}[args.transport]
            result = dict(operations=list(cls.capabilities))
        elif args.transport == 'ble': result = asyncio.run(run_ble(args))
        elif args.transport == 'wifi': result = run_wifi(args)
        else: result = run_usb(args)
        if result is not None:
            if isinstance(result,dict) and result.get('type','').startswith('tinyspec.'):
                emit(result)
            else: emit(dict(type='tinyspec.result',version=1,transport=args.transport,
                            command=args.command,action=args.action,data=result))
        return 0
    except KeyboardInterrupt: return 130
    except Exception as error:
        code = error.code if isinstance(error,TinySpecError) else 'operation_failed'
        # Native transport exceptions can include credentials/URLs. Only our own validated messages are emitted.
        message = str(error) if isinstance(error,(TinySpecError,ValueError,FileNotFoundError)) else type(error).__name__
        emit(dict(type='tinyspec.error',version=1,transport=args.transport,command=args.command,code=code,message=message))
        return 1


if __name__ == '__main__': sys.exit(main())
