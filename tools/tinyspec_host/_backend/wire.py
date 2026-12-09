"""OIAP v1 wire codec. Parser drops noise and recovers across arbitrary splits."""
import struct
import zlib
MAX_PAYLOAD=1040

def encode(command,sequence,payload=b'',kind=0,status=0):
    if len(payload)>MAX_PAYLOAD: raise ValueError('Payload too large')
    body=struct.pack('<BBBBIHH',1,kind,command,status,sequence,len(payload),0)
    return b'OIAP'+body+struct.pack('<I',zlib.crc32(payload,zlib.crc32(body))&0xffffffff)+payload

class Parser:
    def __init__(self): self.buffer=bytearray()
    def feed(self,data):
        self.buffer.extend(data); frames=[]
        while True:
            n=self.buffer.find(b'OIAP')
            if n<0:
                if len(self.buffer)>3: del self.buffer[:-3]
                break
            if n: del self.buffer[:n]
            if len(self.buffer)<20: break
            version,kind,cmd,status,seq,size,reserved=struct.unpack_from('<BBBBIHH',self.buffer,4)
            if version!=1 or kind>1 or reserved or size>MAX_PAYLOAD:
                del self.buffer[0]; continue
            if len(self.buffer)<20+size: break
            payload=bytes(self.buffer[20:20+size])
            crc=zlib.crc32(payload,zlib.crc32(self.buffer[4:16]))&0xffffffff
            if crc!=struct.unpack_from('<I',self.buffer,16)[0]:
                del self.buffer[0]; continue
            frames.append((kind,cmd,status,seq,payload)); del self.buffer[:20+size]
        return frames
