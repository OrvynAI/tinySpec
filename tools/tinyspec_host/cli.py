"""Unified tinySpec CLI. stdout is JSON Lines; diagnostics/progress use stderr."""
import argparse
import asyncio
import json
import math
from pathlib import Path
import sys
import time
from . import BleClient, WifiClient, UsbClient
from .common import KINDS, TinySpecError, UnsupportedOperation, DeviceBusy
from .operations import PUBLIC_COMMANDS, operation, upload_app


def emit(value): print(json.dumps(value, ensure_ascii=False), flush=True)


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('command', choices=['scan','capabilities','info','read','stream','waveform','backlight',
        'live','settings','network','recorder','board','boot','app','iap','update','command','environment','flash','ha','connection','mqtt','rtc'])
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
    p.add_argument('--op', type=lambda value: int(value, 0))
    p.add_argument('--hex', default='', help='Binary command parameters as hexadecimal')
    p.add_argument('--link', choices=['off','ble','mqtt'])
    p.add_argument('--data-mode', choices=['compact','full'], default='compact')
    p.add_argument('--broker')
    p.add_argument('--broker-port', type=int, help='Default: 8883 for TLS, 1883 for TCP')
    p.add_argument('--sleep-enabled', choices=['on','off'], help='Periodic MQTT reporting during standby')
    p.add_argument('--mqtt-transport', choices=['tls','tcp'], default='tls')
    p.add_argument('--username', default='')
    p.add_argument('--ca', type=Path)
    p.add_argument('--ssid')
    p.add_argument('--password-env', help='Read Wi-Fi password from this environment variable; otherwise prompt')
    p.add_argument('--batch', type=int, default=0)
    p.add_argument('--row', type=int, default=0)
    p.add_argument('--interval-s', type=int, help='Recording or HA monitoring interval in seconds')
    p.add_argument('--flush-samples', type=int, default=8)
    return p


def ensure_supported(args):
    supported = {
        'ble': {'scan','capabilities','read','stream','waveform','backlight','update'},
        'wifi': {'capabilities','info','read','stream','live','settings','network','recorder','update'},
        'usb': {'scan','capabilities','info','stream','board','boot','app','iap','update'},
    }
    if args.command not in supported[args.transport] | PUBLIC_COMMANDS:
        raise UnsupportedOperation(f'{args.command} is not supported over {args.transport}')
    actions = {'rtc':{'status','enable','disable'},'connection':{'status','set'},'mqtt':{'status','configure','enable','disable','mode','reset','diagnostics','sleep-status','sleep-configure'},'settings':{'get','set','reset'},'network':{'status','scan','scan-results','connect','save','forget','restore'},
               'recorder':{'status','read','configure','start'},'app':{'status','start','stop'},
               'ha':{'status','configure','start','cancel','live-status','live-enable','live-disable','reporting-status','reporting-enable','reporting-disable'},
               'flash':{'read','start','stop','reset','configure'},'iap':{'enter','verify','start'},'update':{'runtime','app'}}
    if args.command in actions:
        if args.action not in actions[args.command]: raise ValueError(f'{args.command} action must be one of {sorted(actions[args.command])}')
    elif args.action: raise ValueError('This command does not accept an action')
    if args.command == 'command' and args.op is None:
        raise ValueError('Supply --op')
    if args.command == 'update' and args.action == 'runtime' and args.transport != 'usb':
        raise UnsupportedOperation('Runtime recovery requires USB/IAP')
    if not math.isfinite(args.timeout) or args.timeout <= 0: raise ValueError('timeout must be positive and finite')
    if args.count is not None and args.count < 0: raise ValueError('count must be nonnegative')
    if not math.isfinite(args.interval) or args.interval < 0: raise ValueError('interval must be nonnegative and finite')


def run_public(args, client, device):
    updating = args.command == 'update'
    workflow = upload_app(args.package) if updating else operation(args, device)
    try:
        request = next(workflow)
        while True:
            reply = client.update_exchange(request) if updating else client.command(*request)
            if args.command == 'environment' and reply[:4] == b'\x01\x00\x00\x00':
                time.sleep(0.02)
            request = workflow.send(reply)
    except StopIteration as done:
        return done.value
    finally:
        workflow.close()


async def run_public_ble(args, client):
    updating = args.command == 'update'
    block_size=await client.update_block_size() if updating and hasattr(client,'update_block_size') else 236
    workflow = upload_app(args.package,block_size) if updating else operation(args, client.device)
    try:
        request = next(workflow)
        while True:
            reply = await client.update_exchange(request) if updating else await client.command(*request)
            if args.command == 'environment' and reply[:4] == b'\x01\x00\x00\x00':
                await asyncio.sleep(0.02)
            request = workflow.send(reply)
    except StopIteration as done:
        return done.value
    finally:
        workflow.close()


def stream_public(args, client, device):
    args.command = 'read'
    deadline = time.monotonic() + args.timeout
    last = None
    emitted = 0
    try:
        while not args.count or emitted < args.count:
            try:
                frame = run_public(args, client, device)
            except DeviceBusy:
                frame = None
            if frame and frame['timestamp_ms'] != last:
                emit(frame)
                last = frame['timestamp_ms']
                emitted += 1
                deadline = time.monotonic() + args.timeout
            if time.monotonic() >= deadline:
                raise DeviceBusy('No new measurement before timeout')
            if not args.count or emitted < args.count:
                time.sleep(max(.02, args.interval))
    finally:
        args.command = 'stream'


async def stream_ble(args, client):
    deadline = time.monotonic() + args.timeout
    last = None
    emitted = 0
    while not args.count or emitted < args.count:
        try:
            frame = await run_public_ble(args, client)
        except DeviceBusy:
            frame = None
        if frame and frame['timestamp_ms'] != last:
            yield frame
            last = frame['timestamp_ms']
            emitted += 1
            deadline = time.monotonic() + args.timeout
        if time.monotonic() >= deadline:
            raise DeviceBusy('No new measurement before timeout')
        if not args.count or emitted < args.count:
            await asyncio.sleep(max(.02, args.interval))


async def run_ble(args):
    if args.command == 'scan': return await BleClient.scan(args.timeout)
    async with BleClient(args.device, args.timeout) as client:
        if args.command == 'stream':
            args.command = 'read'
            async for record in stream_ble(args, client):
                emit(record)
            args.command = 'stream'
            return
        if args.command in PUBLIC_COMMANDS or args.command == 'update':
            return await run_public_ble(args, client)


def run_wifi(args):
    client = WifiClient(args.host, args.timeout)
    if args.command in PUBLIC_COMMANDS or args.command == 'update':
        return run_public(args, client, client.base)
    stream_public(args, client, client.base)


def run_usb(args):
    if args.command == 'scan': return UsbClient.scan()
    client = UsbClient(args.port, args.timeout, args.release)
    if args.command == 'update' and (args.action == 'runtime' or not args.package):
        return client.update(args.action, args.package)
    with client:
        if args.command in PUBLIC_COMMANDS or args.command == 'update': return run_public(args, client, client.port)
        if args.command == 'iap':
            return getattr(client,{'enter':'iap_enter','verify':'runtime_verify','start':'runtime_start'}[args.action])()
        stream_public(args, client, client.port)


def main(argv=None):
    args = parser().parse_args(argv)
    try:
        ensure_supported(args)
        if args.command == 'capabilities':
            transport_only = {
                'usb': {'scan', 'iap_enter', 'runtime_verify', 'runtime_start', 'update_runtime'},
                'wifi': set(),
                'ble': {'scan'},
            }
            result = dict(operations=sorted(PUBLIC_COMMANDS | {'stream', 'update_app'} |
                                            transport_only[args.transport]))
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
