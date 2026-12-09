"""Runtime release revision, independent of API and memory profile versions."""
from pathlib import Path
import re
import struct


def image_version(data):
    # ESP image header (24), first segment header (8), esp_app_desc_t.
    # Legacy/synthetic images may not carry an application descriptor.
    if len(data) < 112 or data[0] != 0xe9 or not data[1]:
        return None
    segment_size = struct.unpack_from('<I', data, 28)[0]
    if segment_size < 80 or struct.unpack_from('<I', data, 32)[0] != 0xabcd5432:
        return None
    return data[48:80].split(b'\0', 1)[0].decode('ascii', errors='strict')


def revision(path):
    value = Path(path).read_text().strip()
    if not re.fullmatch(r'[1-9][0-9]*', value):
        raise ValueError('Runtime revision must be a positive integer')
    return int(value)


if __name__ == '__main__':
    path = Path(__file__).resolve().parents[1] / 'runtime/version.txt'
    value = revision(path) + 1
    path.write_text(f'{value}\n')
    print(f'Runtime release: r{value}; rebuild before installation')
