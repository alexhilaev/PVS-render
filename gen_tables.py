#!/usr/bin/env python3
"""Generate bounded camera-depth reciprocal ROM (integer-only runtime lookup)."""
from pathlib import Path
import sys
Path(sys.argv[1]).write_text('#include <stdint.h>\nconst uint16_t depth_inverse[16385]={\n'+','.join(str(min(65535,1048576//max(1,z))) for z in range(16385))+'\n};\n'
 + 'const uint16_t tile_rows[112]={' + ','.join(str(y//8*640+y%8*4) for y in range(112)) + '};\n'
 + 'const uint16_t tile_columns[80]={' + ','.join(str(x//4*32+x%4) for x in range(80)) + '};\n')
