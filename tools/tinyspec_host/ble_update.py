"""Runtime App update transport. New framed GATT path, old READ path retained."""
import asyncio
import time
try:
    from ._backend.wire import Parser,encode
except ImportError:
    from wire import Parser,encode

UPDATE='c0ffee00-0054-494e-5953-504554530004'
STREAM='c0ffee00-0054-494e-5953-504554530005'
class BleUpdateLink:
    def __init__(self,client,timeout=35,*,write_response=False,fragment_size=None):
        self.client=client;self.timeout=timeout;self.write_response=write_response;self.fragment_size=fragment_size
        self.prepared=False;self.fast=False;self.no_response=False;self.block_size=236;self.pending=None;self.parser=Parser()
    def notification(self,sender,data):
        for kind,command,status,sequence,payload in self.parser.feed(bytes(data)):
            if kind==1 and self.pending and (command,sequence)==self.pending[:2]:
                future=self.pending[2]
                if not future.done():future.set_result((status,payload))
    async def prepare(self):
        if self.prepared:return
        characteristic=self.client.services.get_characteristic(STREAM)
        if characteristic is not None:
            await self.client.start_notify(STREAM,self.notification)
            self.fast=True;self.block_size=1024
            self.no_response=not self.write_response and 'write-without-response' in characteristic.properties
        self.prepared=True
    async def exchange(self,packet):
        await self.prepare()
        if self.pending:raise RuntimeError('Only one App update command may be in flight')
        if len(packet)<4 or packet[0]!=1:raise ValueError('Invalid App update request')
        if not self.fast:
            if len(packet)>min(244,self.client.mtu_size-3):raise ValueError('Old Runtime update requires sufficient ATT MTU')
            await self.client.write_gatt_char(UPDATE,packet,response=True)
            deadline=time.monotonic()+self.timeout
            while time.monotonic()<deadline:
                response=bytes(await asyncio.wait_for(self.client.read_gatt_char(UPDATE),self.timeout))
                if response[:4]==packet[:4]:return response
                await asyncio.sleep(.005)
            raise TimeoutError('BLE App update response timed out')
        command=packet[1];sequence=int.from_bytes(packet[2:4],'little')
        frame=encode(command,sequence,packet[4:])
        future=asyncio.get_running_loop().create_future();self.pending=(command,sequence,future)
        try:
            chunk=min(max(23,self.client.mtu_size)-3,244)
            if self.fragment_size is not None:
                if not 1<=self.fragment_size<=244:raise ValueError('fragment size must be 1..244')
                chunk=min(chunk,self.fragment_size)
            for offset in range(0,len(frame),chunk):
                await asyncio.wait_for(self.client.write_gatt_char(STREAM,frame[offset:offset+chunk],
                    response=not (self.no_response and command==4)),self.timeout)
            status,payload=await asyncio.wait_for(future,self.timeout)
            return packet[:4]+bytes([status])+payload
        finally:
            self.pending=None
            if not future.done():future.cancel()
    async def wait_restart(self,timeout=8):
        deadline=time.monotonic()+timeout
        while self.client.is_connected and time.monotonic()<deadline:await asyncio.sleep(.02)
        if self.client.is_connected:raise TimeoutError('App committed but Runtime did not restart/disconnect')
