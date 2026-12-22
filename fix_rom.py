import struct
import sys
from pathlib import Path
p = Path(sys.argv[1])
data = bytearray(p.read_bytes())
data += b'\xff' * (-len(data) % 0x20000)
struct.pack_into('>I', data, 0x1a4, len(data) - 1)
checksum = sum(struct.unpack('>%dH' % ((len(data) - 0x200) // 2), data[0x200:])) & 65535
struct.pack_into('>H', data, 0x18e, checksum)
p.write_bytes(data)
