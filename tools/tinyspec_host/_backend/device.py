"""Exclusive USB management. No control-line resets for queries or mode changes."""
import contextlib
import errno
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from .wire import Parser,encode
from .app_pack import HEADER,header_valid

if os.name == 'nt':
    import msvcrt
else:
    import fcntl

# macOS tcflush/tcsetattr disconnects raise termios.error, not OSError.
try:
    import termios
    SERIAL_IO_ERRORS = (OSError, termios.error)
except ImportError:
    SERIAL_IO_ERRORS = (OSError,)


def lock_port_file(handle):
    if os.name != 'nt':
        fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return
    handle.seek(0)
    try:
        msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
    except OSError as error:
        if error.errno in (errno.EACCES, errno.EDEADLK):
            raise BlockingIOError(error.errno, error.strerror) from error
        raise


def windows_native_serial(serial):
    import ctypes
    from serial import win32

    class QuietNativeSerial(serial.Serial):
        def _reconfigure_port(self):
            # pySerial's Windows backend applies modem controls in SetCommState.
            # Read the existing modes before it applies the new line settings.
            control = win32.DCB()
            control.DCBlength = ctypes.sizeof(control)
            if not win32.GetCommState(self._port_handle, ctypes.byref(control)):
                raise serial.SerialException(f'Cannot read COM control modes: {ctypes.WinError()}')
            if control.fRtsControl == win32.RTS_CONTROL_TOGGLE:
                raise serial.SerialException('Native USB cannot preserve COM RTS toggle mode')
            self._dtr_state = control.fDtrControl == win32.DTR_CONTROL_ENABLE
            self._rts_state = control.fRtsControl == win32.RTS_CONTROL_ENABLE
            self._dsrdtr = control.fDtrControl == win32.DTR_CONTROL_HANDSHAKE
            self._rtscts = control.fRtsControl == win32.RTS_CONTROL_HANDSHAKE
            super()._reconfigure_port()

    return QuietNativeSerial

TCS_CHANNELS = 'F1 F2 FZ F3 F4 FY F5 FXL F6 F7 F8 NIR VIS'.split()
TCS_FACTOR_ONE = 65536
TCS_FACTOR_MAX = 32768 * TCS_FACTOR_ONE
TCS_CALIBRATION = struct.Struct('<I13I')
TCS_CALIBRATION_COMMAND = 0x61

def encode_tcs_calibration(factors):
    if not isinstance(factors, dict) or factors.keys() != set(TCS_CHANNELS):
        raise ValueError('Expected exactly these channel keys: ' + ' '.join(TCS_CHANNELS))
    for channel in TCS_CHANNELS:
        value = factors[channel]
        if type(value) not in (int, float) or not 1 / TCS_FACTOR_ONE <= value <= 2:
            raise ValueError(f'{channel}: factor must be a number in [1/65536, 2]')
    return TCS_CALIBRATION.pack(1, *(round(factors[name]*TCS_FACTOR_ONE) for name in TCS_CHANNELS))


def read_tcs_calibration(c):
    data = c.request(TCS_CALIBRATION_COMMAND)
    if len(data) != TCS_CALIBRATION.size:
        raise ValueError('Invalid TCS3448 calibration response length')
    version, *factors = TCS_CALIBRATION.unpack(data)
    if version != 1 or any(not 1 <= factor <= TCS_FACTOR_MAX for factor in factors):
        raise ValueError('Invalid TCS3448 calibration response')
    return data, {name: factor/TCS_FACTOR_ONE for name, factor in zip(TCS_CHANNELS, factors)}


class DeviceStatusError(ValueError):
    def __init__(self,command,status):
        self.command=command; self.status=status
        super().__init__(f'Device command 0x{command:02x} failed: status={status}')

class Client:
    def __init__(self,a,open_serial=True,expected_serial=None):
        import serial
        from serial.tools.list_ports import comports
        self.a=a; self.port=a.port; self.serial_id=None; self.serial=None; self.seq=0
        if os.name=='nt' and self.port:
            self.port=self.port.upper()
        ports=list(comports())
        # Installation may start while native USB is still re-enumerating.
        # Queries retain their existing immediate discovery behavior.
        deadline=time.monotonic()+float(a.connect_timeout) if not open_serial else 0
        announced=False
        while not open_serial:
            candidates=[p for p in ports if p.vid==0x303a]
            if self.port:
                if any(p.device==self.port for p in ports): break
            elif candidates:
                break  # Multiple devices must still require explicit selection.
            if time.monotonic()>=deadline: break
            if not announced:
                print('Waiting for download USB port (up to '
                      f'{float(a.connect_timeout):g}s)...',flush=True)
                announced=True
            time.sleep(min(0.2,max(0,deadline-time.monotonic())))
            ports=list(comports())
        if not self.port:
            candidates=[p for p in ports if p.vid==0x303a]
            if len(candidates)!=1: raise ValueError('Set PORT; candidates: '+', '.join(p.device for p in ports))
            self.port=candidates[0].device
        selected=next((p for p in ports if p.device==self.port),None)
        self.serial_id=selected.serial_number if selected else None
        if expected_serial is not None and self.serial_id != expected_serial:
            raise ValueError('USB identity changed during device selection; operation stopped')
        self.native_usb=bool(selected and getattr(selected,"vid",None)==0x303a and getattr(selected,"pid",None)==0x1001)
        # Same identity shares a lock across USB re-enumeration and command types.
        key=self.serial_id or self.port.replace('/dev/cu.','/dev/tty.')
        lock_name='tinyspec-port-'+hashlib.sha256(key.encode()).hexdigest()[:20]+'.lock'
        self.lock=open(Path(tempfile.gettempdir())/lock_name,'a+b')
        try: lock_port_file(self.lock)
        except BlockingIOError: self.lock.close(); raise ValueError(f'Port busy: {self.port}')
        except OSError: self.lock.close(); raise
        self.parser=Parser()
        try:
            if open_serial: self.open()
        except Exception: self.lock.close(); raise
    def check_port_owner(self):
        # Check unrelated applications too; never kill their process.
        if os.name!='nt' and Path('/usr/sbin/lsof').exists():
            paths=[self.port]
            if self.port.startswith('/dev/cu.'):
                paths.append(self.port.replace('/dev/cu.','/dev/tty.',1))
            elif self.port.startswith('/dev/tty.'):
                paths.append(self.port.replace('/dev/tty.','/dev/cu.',1))
            result=subprocess.run(['/usr/sbin/lsof','-t',*paths],capture_output=True,text=True)
            owners=list(dict.fromkeys(pid for pid in result.stdout.split() if pid!=str(os.getpid())))
            if owners: raise ValueError(f'Port {self.port} used by PID(s): {", ".join(owners)}')
    def open(self):
        import serial
        self.check_port_owner()
        serial_class=serial.Serial
        native_usb=getattr(self,'native_usb',False)
        if native_usb and os.name=='nt':
            serial_class=windows_native_serial(serial)
        elif native_usb:
            # Native USB uses modem-control transitions as chip reset commands.
            # PySerial's ordinary open applies both lines; leave them untouched.
            class QuietNativeSerial(serial.Serial):
                def _update_dtr_state(self): pass
                def _update_rts_state(self): pass
            serial_class=QuietNativeSerial
        s=serial_class(port=None,baudrate=int(self.a.baud),timeout=0.1,write_timeout=5,exclusive=True)
        s.dtr=False; s.rts=False; s.port=self.port; s.open()
        try:
            if native_usb and os.name!='nt':
                # Do not drop control lines when the last POSIX handle closes.
                import termios
                attrs=termios.tcgetattr(s.fileno())
                if attrs[2]&termios.HUPCL:
                    attrs[2]&=~termios.HUPCL
                    termios.tcsetattr(s.fileno(),termios.TCSANOW,attrs)
        except Exception:
            s.close(); raise
        self.serial=s; self.parser=Parser()
    def close_serial(self):
        if self.serial: self.serial.close(); self.serial=None
    def close(self): self.close_serial(); self.lock.close()
    def request(self,cmd,payload=b'',timeout=5):
        self.seq=(self.seq+1)&0xffffffff
        self.serial.write(encode(cmd,self.seq,payload)); self.serial.flush()
        until=time.monotonic()+timeout
        while time.monotonic()<until:
            reply=None
            # PySerial read(size) waits for size bytes or the 100ms timeout.
            # ACKs are usually just 20 bytes: block only for the first byte,
            # then drain bytes already buffered, preserving stream parsing.
            count=max(1,min(2048,self.serial.in_waiting))
            for kind,command,status,seq,data in self.parser.feed(self.serial.read(count)):
                if kind==1 and command==0x70:
                    callback=getattr(self,'on_event',None)
                    if callback: callback(data)
                    else: print('App:',data.decode('utf-8',errors='replace'))
                    continue
                if kind==1 and command==cmd and seq==self.seq:
                    reply=(status,data)
            if reply is not None:
                status,data=reply
                if status: raise DeviceStatusError(cmd,status)
                return data
        raise TimeoutError(f'No response to 0x{cmd:02x}; mutation was NOT retried')
    def start_runtime(self,timeout=15):
        # Retry only an explicit BUSY rejection: it grants no handoff and
        # performs no reset. A lost ACK is ambiguous and must never be retried.
        deadline=time.monotonic()+timeout
        waiting=False
        while True:
            remaining=deadline-time.monotonic()
            if remaining<=0:
                raise ValueError('Runtime startup remains blocked by IAP recovery window, '
                                 'pressed key, or active update. Release the key and run make runtime-start; '
                                 'no firmware re-upload is needed.')
            try:
                self.request(0x15,timeout=min(30,remaining))
                return
            except DeviceStatusError as error:
                if error.command!=0x15 or error.status!=7: raise
                if not waiting:
                    print('IAP not ready to start; release the user key. Waiting up to '
                          f'{timeout:g}s...',flush=True)
                    waiting=True
                time.sleep(min(0.25,max(0,deadline-time.monotonic())))

    def identity(self,deadline=None):
        def remaining():
            if deadline is None: return 5
            budget=deadline-time.monotonic()
            if budget<=0: raise TimeoutError("USB identity deadline reached")
            return budget
        info=self.request(1,timeout=remaining())
        if len(info)!=60 or info[0]!=1: raise ValueError('Unknown GET_INFO layout')
        identity=self.request(2,timeout=remaining())
        if len(identity)!=44: raise ValueError('Missing versioned chip/profile identity')
        fields=struct.unpack('<11I',identity)
        if getattr(self.a,'layout',None)=='auto':
            from .profile import available_profiles,matches_device,select_layout
            candidates=list(available_profiles(self.a).values())
            candidates=[p for p in candidates if matches_device(p,info,fields)]
            if len(candidates)!=1: raise ValueError('Unknown or inconsistent device Flash layout')
            select_layout(self.a,candidates[0])
        p=self.a.p
        # v1 used one profile/API for both firmware roles. Only explicitly
        # audited legacy profiles share this boot/Flash contract. v2 names
        # that contract directly; Runtime API revisions do not affect it.
        # The previous boot profile uses the same Runtime write region and
        # handoff. Its IAP keeps its original key and recovery behavior.
        boot_profile = fields[2] if fields[0] == 2 else (
            p['legacy_identity_profiles'].get(str(fields[2])) if fields[0] == 1 else None)
        compatible_profile = boot_profile in (p['boot_profile_id'], *p.get('compatible_boot_profiles', ()))
        mode=fields[3]
        if (not compatible_profile or fields[1]!=2 or mode not in (1,2) or mode!=info[1] or
            fields[6:9]!=(p['runtime_region_size'],p['app_region_offset'],p['app_region_size'])):
            raise ValueError(f'Device target/boot contract/layout mismatch: {fields}')
        addresses=struct.unpack_from('<4I',info,4)
        expected=(0x10000,p['iap_partition_size'],p['runtime_address'],p['runtime_region_size']) if mode==1 else (
                  p['runtime_address'],p['runtime_partition_size'],0x10000,p['iap_partition_size'])
        if addresses!=expected:
            raise ValueError(f'Device Flash partition mismatch: {addresses}')
        return {'mode':mode,'maintenance':fields[4],'attempts':fields[5],'ram':fields[10],
                'boot_profile':boot_profile,'api':fields[9] if mode==2 else None,
                'version':info[28:60].split(b'\0')[0].decode(errors='replace')}
    def device_description(self):
        try:
            data=self.request(4)
        except DeviceStatusError as error:
            if error.status==5: return None  # Older firmware: unsupported command.
            raise
        if len(data)!=60 or struct.unpack_from('<I',data)[0]!=1:
            raise ValueError('Unknown DEVICE_DESCRIPTION layout')
        version,product,board,chip,uid,mode=struct.unpack('<I16s16s8s12sI',data)
        try:
            fields=[field.split(b'\0')[0].decode('ascii') for field in (product,board,chip)]
            uid=uid.decode('ascii')
        except UnicodeError as error:
            raise ValueError('Invalid DEVICE_DESCRIPTION text') from error
        if mode not in (1,2) or not all(fields) or len(uid)!=12 or any(c not in '0123456789ABCDEF' for c in uid):
            raise ValueError('Invalid DEVICE_DESCRIPTION fields')
        return dict(version=version,product=fields[0],board=fields[1],chip=fields[2],device_id=uid,mode=mode)
    def verify_product(self,identity):
        product=self.device_description()
        if product is None:
            print('Product: unavailable (older firmware); target/boot contract/Flash layout validated.')
            return None
        expected=self.a.p
        if (product['product']!='tinySpec' or product['board']!=expected['board'] or
            product['chip']!=expected['target'] or product['mode']!=identity['mode']):
            raise ValueError(f'Device product/board/chip/mode mismatch; operation stopped: {product}')
        print('Product:',json.dumps(product))
        return product
    def boot_info(self,timeout=5):
        b=self.request(3,timeout=timeout)
        if len(b)!=52: raise ValueError('Unknown BOOT_INFO layout')
        f=struct.unpack('<13I',b)
        if f[0]!=1: raise ValueError('Unknown BOOT_INFO version')
        names=('version','rtc_status','attempts','maintenance','handoff','origin_reset',
               'phase','detail','boot_reset_raw','boot_target','previous_phase','previous_detail','iap_blockers')
        result=dict(zip(names,f))
        phases={0:'none',1:'launch_granted',2:'runtime_selected',3:'runtime_app_main',
                4:'nvs_initialized',5:'board_initialized',6:'app_initialized',7:'usb_initialized',8:'healthy'}
        result['phase_name']=phases.get(f[6],'unknown')
        result['previous_phase_name']=phases.get(f[10],'unknown')
        result['blockers']=[label for bit,label in ((1,'recovery_key'),(2,'host_claimed'),(4,'update_active'),
                           (8,'invalid_runtime_image'),(16,'maintenance'),(32,'attempt_limit'),
                           (64,'invalid_rtc'),(128,'image_not_checked'),(256,'flash_protection_failed')) if f[12]&bit]
        return result
    def wait_mode(self,mode,timeout=None):
        from serial.tools.list_ports import comports
        import serial
        timeout=float(self.a.connect_timeout) if timeout is None else timeout
        until=time.monotonic()+timeout
        last=None; observed=None; reported=None; trace=None
        target='device' if mode is None else ('Runtime' if mode==2 else 'IAP')
        print(f'Waiting for {target} USB connection (up to {timeout:g}s)...',flush=True)
        while time.monotonic()<until:
            try:
                # C3 native USB often survives esp_restart. Keep that handle:
                # opening/closing CDC can itself cause RESET_REASON_CORE_USB_UART.
                if self.serial is None:
                    if self.serial_id:
                        matches=[p.device for p in comports() if p.serial_number==self.serial_id]
                        if len(matches)>1: raise ValueError('Ambiguous reconnect ports: '+', '.join(matches))
                        if not matches: raise OSError(f'USB device {self.serial_id} has not re-enumerated')
                        self.port=matches[0]
                    self.open()
                # A query sent during reset may be lost. Retry only these reads
                # with a short budget on the same connection, never the mutation.
                identity=self.identity(deadline=min(until,time.monotonic()+1))
                observed=identity
                if mode is None or identity['mode']==mode: return identity
                current=(identity['mode'],identity.get('maintenance'),identity.get('attempts'))
                if current!=reported:
                    print(f"USB responds in {'IAP' if identity['mode']==1 else 'Runtime'}: "
                          f"maintenance={identity.get('maintenance')}, attempts={identity.get('attempts')}; waiting for {target}",flush=True)
                    reported=current
                    budget=until-time.monotonic()
                    if identity['mode']==1 and budget>0:
                        try:
                            trace=self.boot_info(timeout=min(1,budget))
                            print(f"Boot trace: {trace['phase_name']}, target={trace['boot_target']:#x}, "
                                  f"blockers={trace['blockers']}",flush=True)
                        except DeviceStatusError as e:
                            if e.command!=3 or e.status!=5: raise
                        except TimeoutError:
                            pass
            except TimeoutError as e:
                last=e  # A missing reply does not prove the USB handle was lost.
            except (serial.SerialException,OSError) as e:
                last=e; self.close_serial()
            remaining=until-time.monotonic()
            if remaining>0: time.sleep(min(0.2,remaining))
        detail=f"last device: {observed}" if observed else 'no valid device identity received'
        if trace is not None: detail+=f'; boot trace: {trace}'
        if last is not None: detail+=f'; last transport error: {last}'
        raise ValueError(f'{target} did not become available within {timeout:g}s; {detail}. '
                         'A reconnect timeout does not mean the completed firmware write failed; do not use the Runtime idf.py flash command.')
    def app_info(self):
        b=self.request(0x40)
        if len(b)!=28: raise ValueError('Unknown APP_INFO layout')
        fields=struct.unpack_from('<6I',b,4)
        return dict(valid=bool(b[0]),running=bool(b[1]),auto_start=bool(b[2]),received=fields[0],capacity=fields[1],app_id=fields[2],app_version=fields[3],api=fields[4],capabilities=fields[5])
    def board_info(self):
        version, battery, ntc, temperature, vbus, charging, key, display, ltr390 = struct.unpack(
            '<IIIi5I', self.request(0x50))
        if version != 1:
            raise ValueError('Unknown board diagnostics version')
        return dict(version=version, battery_mv=None if battery == 0xffffffff else battery,
                    ntc_mv=None if ntc == 0xffffffff else ntc,
                    temperature_milli_c=None if temperature == -2147483648 else temperature,
                    vbus=bool(vbus), charging=bool(charging), key_pressed=bool(key),
                    display=bool(display), ltr390_ack=bool(ltr390))
    def stop(self):
        if not self.app_info()['running']: return
        self.request(0x45); until=time.monotonic()+float(self.a.stop_timeout)
        while time.monotonic()<until:
            if not self.app_info()['running']: return
            time.sleep(0.1)
        raise ValueError('App STOP timed out; slot was not overwritten')
    def enter(self):
        identity=self.identity()
        if identity['mode']==2:
            try: self.stop()
            except DeviceStatusError as e:
                # APP_INFO status 7 means the App subsystem failed to initialize.
                # Recovery must remain available in this state.
                if e.command!=0x40 or e.status!=7: raise
            self.request(0x20); identity=self.wait_mode(1)
        if identity['mode']!=1: raise ValueError('Device is not IAP')
        if not identity['maintenance']:
            self.request(0x16); identity=self.wait_mode(1)
        if not identity['maintenance']: raise ValueError('IAP maintenance not latched')
        return identity

def validate_runtime(data,p):
    if len(data)<24 or len(data)>p['runtime_region_size'] or data[0]!=0xe9 or struct.unpack_from('<H',data,12)[0]!=5:
        raise ValueError('Invalid/oversized/wrong-chip Runtime image')
    n=data[1]
    if not 1<=n<=16 or data[23] not in (0,1): raise ValueError('Invalid image header')
    offset=24; checksum=0xef
    for _ in range(n):
        if offset+8>len(data): raise ValueError('Truncated segment header')
        address,size=struct.unpack_from('<II',data,offset); offset+=8
        if size>len(data)-offset: raise ValueError('Truncated/overflowing segment')
        for b in data[offset:offset+size]: checksum^=b
        offset+=size
    end=(offset+16)&~15
    if end>len(data) or data[end-1]!=checksum: raise ValueError('Bad image checksum')
    total=end+(32 if data[23] else 0)
    if total!=len(data): raise ValueError('Invalid image length')
    if data[23] and hashlib.sha256(data[:end]).digest()!=data[end:]: raise ValueError('Bad image SHA256')


def set_install_clock(c):
    """Set UTC after a verified install without registering a synchronization."""
    try:
        reply = c.request(0x8c, struct.pack('<Bq', 4, time.time_ns() // 1_000_000))
        if len(reply) != 56 or struct.unpack_from('<II', reply) != (1, 1):
            raise ValueError('Runtime did not confirm a valid RTC clock')
    except DeviceStatusError as error:
        if error.status == 9:
            print('RTC write skipped: clock disabled.', flush=True)
            return
        if error.status in (4, 5):
            print('RTC write skipped: Runtime does not support install-time clock setting.', flush=True)
            return
        print(f'RTC write failed after firmware install: {error}', file=sys.stderr, flush=True)
        return
    except (OSError, TimeoutError, ValueError) as error:
        print(f'RTC write failed after firmware install: {error}', file=sys.stderr, flush=True)
        return
    print('RTC set from host UTC; last synchronization unchanged.', flush=True)


def install_runtime(c,data):
    from .runtime_version import image_version
    version=image_version(data)
    print(f'Runtime release: {version or "legacy/unversioned"}; SHA256={hashlib.sha256(data).hexdigest()}',flush=True)
    print(f'Runtime install: image validated ({len(data)} bytes). Entering IAP...',flush=True)
    c.enter(); iap_entered=time.monotonic()
    c.request(0x10,struct.pack('<III',len(data),zlib.crc32(data)&0xffffffff,1))
    try:
        print('Runtime install: erasing Runtime region (up to 30s)...',flush=True)
        c.request(0x11,timeout=30)
        started=time.monotonic(); reported=started
        print(f'Runtime write:   0% (0/{len(data)} bytes)',flush=True)
        for offset in range(0,len(data),1024):
            chunk=data[offset:offset+1024]
            c.request(0x12,struct.pack('<I',offset)+chunk)
            done=offset+len(chunk); now=time.monotonic()
            if now-reported>=0.5 or done==len(data):
                elapsed=max(now-started,0.001); rate=done/elapsed
                print(f'Runtime write: {done*100//len(data):3d}% ({done}/{len(data)} bytes) | '
                      f'{rate/1024:.1f} KiB/s | ETA {(len(data)-done)/rate:.1f}s',flush=True)
                reported=now
        print('Runtime install: committing image (up to 30s)...',flush=True)
        c.request(0x13,timeout=30)
        print('Runtime install: verifying image (up to 30s)...',flush=True)
        c.request(0x14,timeout=30)
    except Exception:
        try: c.request(0x17)
        except Exception: pass
        raise
    print(f'Runtime committed and verified ({len(data)} bytes); App slot preserved. Requesting startup...',flush=True)
    # Upload/verification already count toward IAP's recovery window.
    remaining=2.1-(time.monotonic()-iap_entered)
    if remaining>0: time.sleep(remaining)
    try:
        c.start_runtime()
        identity=c.wait_mode(2); print(identity)
        if version and identity.get('version')!=version:
            raise ValueError(f'Runtime version mismatch: expected {version}, device reports {identity.get("version")}')
        return identity
    except Exception as error:
        raise ValueError(f'Runtime installed and verified; App slot preserved, '
                         f'but startup was not confirmed: {error}') from error


def install_app(c,data,identity,info):
    if len(data)<HEADER.size: raise ValueError('App package header is truncated')
    h=HEADER.unpack_from(data)
    if not header_valid(h,dict(c.a.p,api_version=info['api']),identity['ram'],info['capabilities']) or h[6]!=len(data):
        raise ValueError('App package incompatible with actual device RAM/API/capabilities')
    c.stop(); c.request(0x41,struct.pack('<II',len(data),zlib.crc32(data)&0xffffffff))
    try:
        for offset in range(0,len(data),1024): c.request(0x42,struct.pack('<I',offset)+data[offset:offset+1024],timeout=30)
        c.request(0x43,timeout=30)
    except Exception:
        try: c.request(0x47)
        except Exception: pass
        raise
    result=c.app_info()
    if not result['valid'] or result['app_id']!=h[18] or result['app_version']!=h[19]: raise ValueError('App commit identity mismatch')
    return result


def start_app(c,info):
    if not info['running']: c.request(0x44,timeout=30)
    result=c.app_info()
    if not result['running']: raise ValueError('App did not remain running (check App events/status)')
    print('App running')
    return result


def iap_protection(c):
    data=c.request(0x18)
    if len(data) not in (16,20):raise ValueError('Unknown IAP protection response length')
    version,ready,status,error=struct.unpack_from('<4I',data)
    if (version,len(data)) not in ((1,16),(2,20)):
        raise ValueError('Unknown IAP protection response')
    pending=bool(struct.unpack_from('<I',data,16)[0]) if version==2 else False
    return dict(version=version,ready=bool(ready),status=status,error=error,calibration_pending=pending)


def start_iap_stub(rom, timeout=3):
    """Bound stub setup on macOS/POSIX, including a blocked serial read.

    This deadline is disarmed before returning a loader: it never surrounds
    Flash writes or causes a timed-out mutation to be replayed.
    """
    import esptool
    import signal
    import threading
    if not hasattr(signal,'setitimer') or threading.current_thread() is not threading.main_thread():
        return esptool.run_stub(rom)
    previous_handler=signal.getsignal(signal.SIGALRM)
    previous_timer=signal.getitimer(signal.ITIMER_REAL)
    # Respect an embedding caller's existing alarm rather than replacing it.
    if previous_timer[0]:return esptool.run_stub(rom)
    def expired(signum,frame):
        raise TimeoutError(f'IAP stub startup exceeded {timeout:g}s; no Flash writes started')
    signal.signal(signal.SIGALRM,expired)
    try:
        signal.setitimer(signal.ITIMER_REAL,timeout)
        return esptool.run_stub(rom)
    finally:
        signal.setitimer(signal.ITIMER_REAL,0)
        signal.signal(signal.SIGALRM,previous_handler)


@contextlib.contextmanager
def connect_iap_stub(c, *, require_blank):
    """Reconnect by USB identity and fall back to ROM before any Flash operation."""
    import esptool
    from esptool.util import FatalError
    from serial.tools.list_ports import comports

    retryable=bool(c.native_usb and c.serial_id)
    attempts=2 if retryable else 1
    use_rom=False
    for attempt in range(attempts+1):
        stack=contextlib.ExitStack()
        starting_stub=False
        try:
            c.check_port_owner()
            rom=stack.enter_context(esptool.connect_esp(
                port=c.port,chip=c.a.target,before='default-reset',open_port_attempts=3))
            device_id=bytes(rom.read_mac()).hex().upper()
            if c.serial_id and (require_blank or c.native_usb) and device_id!=c.serial_id.replace(':','').upper():
                raise ValueError(f'ROM device {device_id} does not match USB identity {c.serial_id}')
            starting_stub=not use_rom
            esp=start_iap_stub(rom) if starting_stub else rom
        except (FatalError, *SERIAL_IO_ERRORS) as error:
            stack.close()
            if use_rom or not retryable: raise
            if attempt==attempts-1:
                if not starting_stub: raise
                use_rom=True
                print(f'Stub setup failed ({error}); trying ROM-only mode. '
                      'No Flash writes have started; waiting for the same USB device...',flush=True)
            else:
                print(f'ROM/stub setup failed ({error}); retry {attempt+1}/{attempts-1}. '
                      'No Flash writes have started; waiting for the same USB device...',flush=True)
            deadline=time.monotonic()+float(c.a.connect_timeout)
            # Allow a disappearing USB interface to settle before rediscovery.
            time.sleep(0.5)
            while True:
                matches=[p for p in comports() if p.vid==0x303a and p.pid==0x1001
                         and p.serial_number==c.serial_id]
                if len(matches)>1:
                    raise ValueError('Multiple USB ports match the device identity; operation stopped')
                if matches:
                    c.port=matches[0].device
                    break
                if time.monotonic()>=deadline:
                    raise ValueError(f'USB device {c.serial_id} did not return; check cable/power '
                                     'and manually enter download mode') from error
                time.sleep(min(0.2,max(0,deadline-time.monotonic())))
            continue
        except BaseException:
            stack.close()
            raise
        # Exceptions after yielding must propagate without replaying mutations.
        with stack:
            yield esp
        return


def erase_foreign_factory_flash(esp, profile):
    import esptool

    flash_size = profile['flash_size']
    # ESP apps start on sector boundaries. Search the area before Runtime
    # so IAP images from older partition layouts can also be recognized.
    length = profile['runtime_address']
    prefix = esp.read_flash(0, length)
    if (len(prefix) != length or
            hashlib.md5(prefix, usedforsecurity=False).hexdigest() != esp.flash_md5sum(0, length)):
        raise ValueError('Could not verify Flash contents for factory identification')
    for offset in range(0, length - 111, 4096):
        header = prefix[offset:offset + 112]
        project = header[80:112].split(b'\0', 1)[0]
        if (header[0] == 0xe9 and header[1] and
                struct.unpack_from('<I', header, 28)[0] >= 80 and
                struct.unpack_from('<I', header, 32)[0] == 0xabcd5432 and
                project == b'tinyspec_iap'):
            esptool.reset_chip(esp, 'watchdog-reset')
            raise ValueError(f'Existing tinySpec firmware detected: {project.decode()} at {offset:#x}. '
                             'Use FACTORY_RESUME=1 for a '
                             'compatible installed IAP, or runtime-install and app-install to upgrade.')
    print('No tinySpec IAP signature found; erasing Flash except factory calibration.',
          flush=True)
    cal_start = profile['calibration_address']
    cal_end = cal_start + profile['calibration_size']
    for start, end in ((0, cal_start), (cal_end, flash_size)):
        esptool.erase_region(esp, start, end - start)
        erased = hashlib.md5(b'\xff' * (end - start), usedforsecurity=False).hexdigest()
        if esp.flash_md5sum(start, end - start) != erased:
            raise ValueError('Factory Flash erase verification failed; IAP was not written')


def auto_select_rom_layout(c,esp,*,allow_blank=False,allow_foreign=False):
    if getattr(c.a,'layout',None)!='auto':return
    from .profile import available_profiles,select_layout
    from iap_recovery import detect_flash_layout
    profile=detect_flash_layout(esp,available_profiles(c.a),allow_blank=allow_blank,allow_foreign=allow_foreign)
    if profile is not None:
        select_layout(c.a,profile)
        print('ROM detected layout: '+profile['layout'],flush=True)
    else:
        print('No installed IAP to identify; using configured target layout: '+c.a.p.get('layout','legacy'),flush=True)


def reset_factory_nvs(c):
    """Identify before calculating erase ranges; never use another layout's NVS."""
    import esptool
    from iap_recovery import check_unprotected_flash_range,verify_flash_layout
    c.close_serial()
    with connect_iap_stub(c,require_blank=False) as esp:
        esptool.attach_flash(esp)
        if esp.IS_STUB is False:esp.flash_set_parameters(c.a.p['flash_size'])
        auto_select_rom_layout(c,esp)
        p=c.a.p;start,end=p['nvs_address'],p['otadata_address']
        cal_start=p['calibration_address'];cal_end=cal_start+p['calibration_size']
        if (start%4096 or end%4096 or not 0<=start<end<=p['runtime_address'] or start<cal_end and end>cal_start):
            raise ValueError('Unsafe factory NVS erase range')
        verify_flash_layout(esp,p)
        check_unprotected_flash_range(esp,p['flash_size'],start,end,p['flash_protected_end'])
        print(f'Resetting factory user configuration [{start:#x}, {end:#x}); preserving calibration.',flush=True)
        esptool.erase_region(esp,start,end-start)
        erased=hashlib.md5(b'\xff'*(end-start),usedforsecurity=False).hexdigest()
        if esp.flash_md5sum(start,end-start)!=erased:
            raise ValueError('Factory NVS erase verification failed; installation stopped')
        esptool.reset_chip(esp,'watchdog-reset')


def iap_flash_plan(a,initialize_nvs,announce=False):
    directory = a.base / 'iap'
    manifest = json.loads((directory / 'flasher_args.json').read_text())
    segments = []
    factory_end = 0
    nvs_start = a.p['nvs_address']
    nvs_end = a.p['otadata_address']
    for offset, filename in manifest['flash_files'].items():
        address = int(offset, 0)
        source=(directory/filename).resolve()
        if not source.is_relative_to(a.base.resolve()):raise ValueError('IAP manifest path escapes build directory')
        data=source.read_bytes()
        end = address + len(data)
        if not data or address < 0 or end > a.p['runtime_address']:
            raise ValueError(f'Factory flash segment outside IAP area: {offset} {filename}')
        sector_end = (end + 4095) & ~4095
        cal_start=a.p['calibration_address']
        cal_end=cal_start+a.p['calibration_size']
        if address < cal_end and sector_end > cal_start:
            raise ValueError(f'IAP flash segment overlaps factory calibration: {offset} {filename}')
        windows={0:0x8000,0x8000:0x9000,0x10000:0x10000+a.p['iap_partition_size'],
                 nvs_start:nvs_end,a.p['otadata_address']:a.p['otadata_address']+0x2000,
                 a.p['phy_init_address']:a.p['phy_init_address']+0x1000}
        if address not in windows or sector_end>windows[address]:
            raise ValueError(f'IAP flash segment exceeds its selected partition: {offset} {filename}')
        if not initialize_nvs and address < nvs_end and sector_end > nvs_start:
            if address != nvs_start or sector_end > nvs_end:
                raise ValueError(f'IAP flash segment overlaps NVS: {offset} {filename}')
            if announce:print(f'Preserving NVS [{nvs_start:#x}, {nvs_end:#x})', flush=True)
            continue
        if announce:print(f'IAP flash [{address:#x}, {end:#x}): {filename}', flush=True)
        segments.append((address, data))
        factory_end = max(factory_end, sector_end)
    if not segments:
        raise ValueError('Factory flash manifest is empty')

    return dict(manifest=manifest,segments=segments,factory_end=factory_end,cal_start=cal_start,cal_end=cal_end)


def backup_iap_flash(c,esp):
    """Persist a verified full-device recovery image before any protection write."""
    from .profile import ROOT
    size=c.a.p['flash_size']
    if size!=0x400000 or esp.flash_id() not in (0x164020,0x164046):
        raise ValueError('Unaudited Flash for IAP backup; no writes performed')
    mac=esp.read_mac()
    if isinstance(mac,(tuple,list)) and len(mac)==6 and all(type(v) is int and 0<=v<=255 for v in mac):
        mac=bytes(mac)
    if not isinstance(mac,(bytes,bytearray)) or len(mac)!=6:raise ValueError('Missing ROM identity for IAP backup')
    status=esp.read_status(3)
    print('Backing up and verifying all 4 MiB before IAP maintenance...',flush=True)
    data=esp.read_flash(0,size)
    if not isinstance(data,(bytes,bytearray)) or len(data)!=size:
        raise ValueError('Incomplete IAP backup; stopped before unlock')
    if hashlib.md5(data,usedforsecurity=False).hexdigest()!=esp.flash_md5sum(0,size):
        raise ValueError('IAP backup device checksum mismatch; stopped before unlock')
    if esp.read_status(3)!=status:raise ValueError('Flash status changed during backup; stopped before unlock')
    parent=ROOT/'build'/c.a.p['target']/c.a.p['board']/'iap-backups'/bytes(mac).hex().upper()
    parent.mkdir(parents=True,exist_ok=True,mode=0o700)
    directory=Path(tempfile.mkdtemp(prefix=str(time.time_ns())+'-',dir=parent))
    checksum=hashlib.sha256(data).hexdigest()
    def private_write(name,payload):
        with os.fdopen(os.open(directory/name,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600),'wb') as handle:
            handle.write(payload);handle.flush();os.fsync(handle.fileno())
    private_write('flash.bin',data)
    if hashlib.sha256((directory/'flash.bin').read_bytes()).hexdigest()!=checksum:
        raise ValueError('IAP backup disk checksum mismatch; stopped before unlock')
    metadata={'device_id':bytes(mac).hex().upper(),'layout':c.a.p.get('layout','legacy'),
              'flash_size':size,'status':status,'sha256':checksum}
    private_write('backup.json',(json.dumps(metadata,indent=2)+'\n').encode())
    print('Verified IAP backup: '+str(directory),flush=True)
    return directory


def flash_iap(c, *, require_blank, initialize_nvs, erase_foreign=False, watch_reflash=False):
    import esptool
    from esptool.util import FatalError
    a=c.a
    # Validate every selectable manifest before opening ROM or unlocking Flash.
    if getattr(a,'layout',None)=='auto':
        from copy import copy
        from .profile import available_profiles,select_layout
        for profile in available_profiles(a).values():
            candidate=copy(a);select_layout(candidate,profile);iap_flash_plan(candidate,initialize_nvs)
    else:iap_flash_plan(a,initialize_nvs)
    if getattr(c,'serial',None) is not None:c.close_serial()
    try:
        with connect_iap_stub(c,require_blank=require_blank) as esp:
            if int(a.baud)!=esp.ESP_ROM_BAUD:esp.change_baud(int(a.baud))
            esptool.attach_flash(esp);flash_size=a.p['flash_size']
            if esp.flash_id()>>16!=flash_size.bit_length()-1:
                esptool.reset_chip(esp,'watchdog-reset')
                raise ValueError('Detected Flash capacity does not match the factory profile')
            if esp.IS_STUB is False:esp.flash_set_parameters(flash_size)
            auto_select_rom_layout(c,esp,allow_blank=True,allow_foreign=require_blank)
            plan=iap_flash_plan(a,initialize_nvs,announce=True)
            from iap_recovery import verify_flash_layout
            verify_flash_layout(esp,a.p,allow_blank=True,allow_foreign=require_blank)
            if require_blank:
                cal_start=plan['cal_start'];cal_end=plan['cal_end'];factory_end=plan['factory_end']
                runtime_start=a.p['runtime_address']
                ranges=[(0,min(factory_end,cal_start))]
                if factory_end>cal_end:ranges.append((cal_end,factory_end))
                ranges.append((runtime_start,flash_size))
                for start,end in ranges:
                    print(f'Checking for erased Flash [{start:#x}, {end:#x})...',flush=True)
                    erased=hashlib.md5(b'\xff'*(end-start),usedforsecurity=False).hexdigest()
                    if esp.flash_md5sum(start,end-start)!=erased:
                        if erase_foreign:
                            erase_foreign_factory_flash(esp,a.p);break
                        esptool.reset_chip(esp,'watchdog-reset')
                        raise ValueError(f'Factory Flash range [{start:#x}, {end:#x}) is not blank. '
                                         'For an IAP-only board use FACTORY_RESUME=1. '
                                         'For an installed board use runtime-install and app-install.')
            else:
                from iap_recovery import prepare_iap_flash
                if not watch_reflash:
                    backup_iap_flash(c,esp)
                prepare_iap_flash(esp,flash_size)
            esptool.write_flash(esp,plan['segments'],**plan['manifest']['flash_settings'])
            esptool.reset_chip(esp,'watchdog-reset')
    except FatalError as error:
        raise ValueError(f'IAP ROM stage failed: {error}') from error


def flash_blank_iap(c, *, erase_foreign=False):
    flash_iap(c, require_blank=True, initialize_nvs=True, erase_foreign=erase_foreign)


def prepare_factory_watch(c):
    """Classify in ROM before mutation; return whether to preserve installed IAP."""
    import esptool
    from iap_recovery import detect_flash_layout, prepare_iap_flash
    from .profile import available_profiles
    a=c.a
    print('Factory stage 1/3: automatically identifying IAP/layout before install',flush=True)
    plan=iap_flash_plan(a,True)  # Validate frozen target artifacts before opening ROM.
    c.close_serial()
    with connect_iap_stub(c,require_blank=False) as esp:
        esptool.attach_flash(esp)
        size=a.p['flash_size']
        if esp.flash_id()>>16!=size.bit_length()-1:
            raise ValueError('Detected Flash capacity does not match the factory profile')
        if esp.IS_STUB is False:esp.flash_set_parameters(size)
        # Search all possible IAP locations, including boards whose table was erased.
        identify_end=max(p['runtime_address'] for p in available_profiles(a).values())
        prefix=esp.read_flash(0,identify_end)
        if len(prefix)!=identify_end or hashlib.md5(prefix,usedforsecurity=False).hexdigest()!=esp.flash_md5sum(0,len(prefix)):
            raise ValueError('Factory identification readback mismatch; no writes performed')
        from .runtime_version import image_version
        ours=any(prefix[offset+80:offset+112].split(b'\0',1)[0]==b'tinyspec_iap' and
                 image_version(prefix[offset:offset+112]) is not None
                 for offset in range(0,len(prefix)-111,4096))
        if ours:
            installed=detect_flash_layout(esp,available_profiles(a))
            if installed['layout']==a.p['layout']:
                print('Compatible tinySpec IAP detected; automatically resuming factory install.',flush=True)
                esptool.reset_chip(esp,'watchdog-reset')
                return True
            print(f"Migrating tinySpec layout {installed['layout']} -> {a.p['layout']}; replacing Runtime/App.",flush=True)
        else:
            print('No tinySpec IAP found; replacing foreign/blank firmware.',flush=True)
        # Factory installs skip full backups; preserve and verify calibration in place.
        cal_start=plan['cal_start'];cal_end=plan['cal_end']
        calibration=esp.read_flash(cal_start,cal_end-cal_start)
        if len(calibration)!=cal_end-cal_start or hashlib.md5(calibration,usedforsecurity=False).hexdigest()!=esp.flash_md5sum(cal_start,len(calibration)):
            raise ValueError('Calibration readback mismatch; no writes performed')
        prepare_iap_flash(esp,size)
        for start,end in ((0,cal_start),(cal_end,size)):
            esptool.erase_region(esp,start,end-start)
            if esp.flash_md5sum(start,end-start)!=hashlib.md5(b'\xff'*(end-start),usedforsecurity=False).hexdigest():
                raise ValueError('Factory migration erase verification failed')
        esptool.write_flash(esp,plan['segments'],**plan['manifest']['flash_settings'])
        if esp.read_flash(cal_start,len(calibration))!=calibration:
            raise ValueError('Factory calibration changed during migration')
        esptool.reset_chip(esp,'watchdog-reset')
        return False


def factory_payload(a):
    from project import ram_base
    runtime = (a.base / 'runtime/tinyspec_runtime.bin').read_bytes()
    validate_runtime(runtime, a.p)
    directory = a.base / 'apps' / a.app
    app = (directory / (a.app + '.xapp')).read_bytes()
    package = json.loads((directory / 'package.json').read_text())
    ram = ram_base(a)
    if (package.get('profile')!=a.p['profile_id'] or package.get('ram_base')!=ram or
            package.get('runtime_sha256') != hashlib.sha256(runtime).hexdigest() or
            package.get('sha256') != hashlib.sha256(app).hexdigest() or
            len(app) < HEADER.size):
        raise ValueError('App package does not match the built Runtime or package metadata')
    header = HEADER.unpack_from(app)
    if not header_valid(header, a.p, ram) or header[6] != len(app):
        raise ValueError('Invalid App package for the factory Runtime')

    return runtime,app,ram


def factory_install(c, *, erase_foreign=False, update_only=False, reflash=False, auto_iap=False):
    from project import app_directory
    from factory_checks import check_board, check_radios, report, report_uv_sensor, summarize

    a = c.a
    if not c.native_usb or not c.serial_id:
        raise ValueError('Factory install requires the ESP32-C3 native USB Serial/JTAG port')
    app_directory(a)
    resume=update_only or a.factory_resume=='1'
    if getattr(a,'layout',None)=='auto':
        from copy import copy
        from .profile import available_profiles,select_layout
        payloads={}
        for profile in available_profiles(a).values():
            candidate=copy(a);select_layout(candidate,profile)
            payloads[profile['layout']]=factory_payload(candidate)
        if resume and not reflash:
            identity=c.wait_mode(None) # Select frozen/matching artifacts BEFORE NVS reset.
            product=c.verify_product(identity)
            if not product or product['device_id']!=c.serial_id.replace(':','').upper():
                raise ValueError('Product identity does not match the selected USB device')
            c.enter() # Cooperatively stop the App before entering ROM to reset NVS.
    else:
        payloads={a.p.get('layout','legacy'):factory_payload(a)}
    if auto_iap and not resume and not reflash:
        resume=prepare_factory_watch(c)
        if resume:reset_factory_nvs(c)
    elif reflash:
        print('Factory stage 1/3: entering ROM and reflashing IAP', flush=True)
        # Classify before IAP-only geometry checks. A different layout needs a
        # full migration, followed by the normal Runtime/App install.
        if prepare_factory_watch(c):
            flash_iap(c, require_blank=False, initialize_nvs=True, watch_reflash=True)
    elif resume:
        print('Factory stage 1/3: resetting user configuration; preserving installed IAP', flush=True)
        reset_factory_nvs(c)
    else:
        print('Factory stage 1/3: entering ROM and flashing IAP', flush=True)
        flash_blank_iap(c, erase_foreign=erase_foreign)
    runtime,app,ram=payloads[a.p.get('layout','legacy')]
    if resume or reflash:
        identity = c.wait_mode(None)
        product = c.verify_product(identity)
        if not product or product['device_id'] != c.serial_id.replace(':', '').upper():
            raise ValueError('Product identity does not match the selected USB device')
        print('Entering IAP maintenance.', flush=True)
        iap = c.enter()
    else:
        iap = c.wait_mode(1)
    product = c.verify_product(iap)
    if not product or product['device_id'] != c.serial_id.replace(':', '').upper():
        raise ValueError('IAP product identity does not match the selected USB device')
    protection = iap_protection(c)
    if protection['error'] or not (protection['ready'] or protection['calibration_pending']):
        raise ValueError(f'IAP Flash protection is not ready: {protection}')

    print('Factory stage 2/3: installing Runtime', flush=True)
    identity = install_runtime(c, runtime)
    c.verify_product(identity)
    if identity['ram'] != ram or identity['api'] != a.p['api_version']:
        raise ValueError('Started Runtime does not match the built profile')

    print(f'Factory stage 3/3: installing {a.app}', flush=True)
    info = install_app(c, app, identity, c.app_info())
    set_install_clock(c)
    if update_only:
        result = start_app(c, info)
        print('Factory update complete:', json.dumps(result), flush=True)
        report_uv_sensor(c)
        return {'runtime_started': True, 'app_running': True}

    print('Factory hardware checks', flush=True)
    checks = {}
    try:
        try:
            checks.update(check_radios(c))
        finally:
            result = start_app(c, info)
        print('Factory install complete:', json.dumps(result), flush=True)
        if auto_iap:check_board(c, checks, a.key_timeout, unattended=True)
        else:check_board(c, checks, a.key_timeout)
    except (OSError, ValueError, struct.error) as error:
        report(checks, 'Hardware check error', False, error=str(error))
    finally:
        summarize(checks)
    return checks


def execute(a,action):
    import serial
    c=None
    bundle=None
    if getattr(a,'bundle',None):
        if action not in ('runtime-install','app-install'): raise ValueError('Bundle only supports Runtime/App updates')
        from firmware_bundle import Bundle
        bundle=Bundle(a.bundle) # Validate every payload before opening a device.
    try:
        if action=='factory-install':
            c=Client(a,open_serial=False)
            factory_install(c, erase_foreign=True, reflash=a.factory_reflash == '1'); return
        if action=='iap-flash':
            c=Client(a,open_serial=False)
            initialize_nvs=a.iap_init_nvs=='1'
            if initialize_nvs:
                print('Initializing NVS for legacy layout migration.')
            flash_iap(c,require_blank=False,initialize_nvs=initialize_nvs)
            try:
                started = c.wait_mode(None, timeout=5)
            except (OSError, TimeoutError, ValueError) as error:
                print(f'RTC write skipped after IAP flash: {error}', file=sys.stderr, flush=True)
            else:
                if started['mode'] == 2:
                    set_install_clock(c)
                else:
                    print('RTC write skipped: device is in IAP maintenance.', flush=True)
            return
        calibration_action=action in ('tcs-calibration-read','tcs-calibration-write')
        calibration_data=None
        if action=='tcs-calibration-write':
            if not a.tcs_calibration_file:
                raise ValueError('Set TCS_CALIBRATION_FILE to the channel factors JSON file')
            try:
                calibration_data=encode_tcs_calibration(json.loads(a.tcs_calibration_file.read_text()))
            except OSError as error:
                raise ValueError(f'Cannot open calibration file: {error}') from error
        c=Client(a)
        if action=='monitor':
            print(f'Monitor {c.port}; Ctrl-C exits')
            while True:
                b=c.serial.read(4096)
                for kind,cmd,status,seq,data in c.parser.feed(b):
                    if cmd==0x70: print(data.decode(errors='replace'))
                    else: print(f'OIAP cmd={cmd:#x} status={status} sequence={seq} bytes={len(data)}')
        if calibration_action:
            identity=c.identity()
            if identity['mode']!=2: raise ValueError('TCS3448 calibration requires Runtime')
            with contextlib.redirect_stdout(sys.stderr):
                c.verify_product(identity)
            if calibration_data is not None:
                c.request(TCS_CALIBRATION_COMMAND,calibration_data)
            saved, factors=read_tcs_calibration(c)
            if calibration_data is not None:
                if saved!=calibration_data:
                    raise ValueError('Saved TCS3448 calibration did not match the write')
                print('TCS3448 factory calibration verified. Reboot through IAP to lock protection and apply it.',file=sys.stderr)
            print(json.dumps(factors,indent=2))
            return
        identity=c.identity(); print('Device:',json.dumps(identity))
        prepare=getattr(a,'prepare_device',None)
        if prepare: prepare(a)
        c.verify_product(identity)
        selected=None
        if bundle:
            selected=bundle.select(c.request(1),c.request(2))
            a.p=selected['profile']
        if action=='device-info':
            return
        if action=='iap-protection':
            if identity['mode']!=1: raise ValueError('iap-protection requires IAP; run iap-enter first')
            print(json.dumps(iap_protection(c)))
            return
        if action=='boot-info':
            print(json.dumps(c.boot_info(),indent=2)); return
        if action=='board-info':
            if identity['mode']!=2: raise ValueError('board-info requires Runtime')
            print(json.dumps(c.board_info(),indent=2)); return
        if action=='iap-enter': c.enter(); return
        if action=='runtime-install':
            data=bundle.data(selected,'runtime') if bundle else Path(getattr(a,'runtime_file',None) or a.base/'runtime/tinyspec_runtime.bin').read_bytes(); validate_runtime(data,a.p)
            started=install_runtime(c,data)
            expected={'api':selected['profile']['api_version'],'ram':selected['ram_base']} if bundle else getattr(a,'runtime_expected',None)
            if expected and any(started.get(key)!=value for key,value in expected.items()):
                raise ValueError('Runtime was installed and started, but API/RAM does not match the SDK; '
                                 'do not install Apps until the release is checked')
            set_install_clock(c)
            return
        if action in ('iap-reboot','runtime-verify','runtime-start'):
            if identity['mode']!=1: raise ValueError('This command requires IAP; run make iap-enter')
            if action=='iap-reboot': c.request(0x16); print(c.wait_mode(1)); return
            if action=='runtime-verify': c.request(0x14,timeout=30); print('Runtime verified'); return
            time.sleep(2.1); c.start_runtime(); print(c.wait_mode(2)); return
        if not action.startswith('app-'): raise ValueError('Unknown action '+action)
        if identity['mode']!=2: raise ValueError('App management requires Runtime; install/start Runtime first')
        info=c.app_info()
        if action=='app-status': print(json.dumps(info,indent=2)); return
        if action=='app-page':
            if info['api']<0x1002e or not info['running']:
                raise ValueError('USB page control requires a running App and Runtime with USB page support')
            pages={'spectrum':0,'chromaticity':1,'color':2,'wifi':3,'uv':4,'flicker':5,'ble':6,
                   'quality':7,'plant':8,'glass':9,'blue-light':10,'flash':11,'ir':12}
            names={value:name for name,value in pages.items()}
            current,available=struct.unpack('<BH',c.request(0x49))
            if a.page:
                page=pages.get(a.page.lower())
                if page is None and a.page.isascii() and a.page.isdecimal():
                    page=int(a.page)
                if page not in names or not (available & (1<<page)):
                    raise ValueError('Choose an available page: '+', '.join(name for name,i in pages.items() if available & (1<<i)))
                c.request(0x49,bytes([page]))
                deadline=time.monotonic()+3
                while True:
                    current,available=struct.unpack('<BH',c.request(0x49))
                    if current==page: break
                    if time.monotonic()>=deadline: raise ValueError('App did not confirm the requested page')
                    time.sleep(0.05)
            print(json.dumps({'page':current,'name':names.get(current),
                              'available':[name for name,i in pages.items() if available & (1<<i)]}))
            return
        if action=='app-stop': c.stop(); print('App stopped'); return
        if action=='app-start':
            start_app(c,info); return
        if action=='app-remove':
            c.stop()
            c.request(0x46)
            if c.app_info()['valid']: raise ValueError('Remove did not invalidate index')
            print('App removed'); return
        if action=='app-abort': c.request(0x47); return
        if action=='app-default':
            c.request(0x48)
            if not c.app_info()['auto_start']: raise ValueError('Default startup not enabled')
            return
        if action=='app-install':
            data=bundle.data(selected,'app') if bundle else Path(getattr(a,'app_file',None) or a.base/'apps'/a.app/(a.app+'.xapp')).read_bytes()
            install_app(c,data,identity,info)
            set_install_clock(c)
            print('App committed; start with make app-start'); return
        raise ValueError('Unknown action '+action)
    except KeyboardInterrupt:
        if action!='monitor': raise
    except (serial.SerialException,OSError,TimeoutError) as e:
        raise ValueError(f'{action} failed: {e}') from e
    finally:
        if c: c.close()
