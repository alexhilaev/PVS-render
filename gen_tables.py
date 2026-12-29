#!/usr/bin/env python3
"""Generate bounded camera-depth reciprocal ROM (integer-only runtime lookup)."""
from pathlib import Path
import sys
Path(sys.argv[1]).write_text('#include <stdint.h>\nconst uint16_t depth_inverse[16385]={\n'+','.join(str(min(65535,1048576//max(1,z))) for z in range(16385))+'\n};\n'
 + 'const uint32_t divisor_inverse[65536]={\n' + ','.join(str((1<<32)//d if d>1 else 0) for d in range(65536)) + '\n};\n'
 + 'const uint32_t screen_width_inverse[20481]={\n' + ','.join(str((1<<28)//max(1,w)) for w in range(20481)) + '\n};\n'
 + 'const uint16_t decimal_digits[1000]={' + ','.join(str(((n//100)<<8)|((n//10%10)<<4)|(n%10)) for n in range(1000)) + '};\n'
 + 'const uint16_t scale2_pixels[256]={' + ','.join(str(((b>>4)*0x1100)|((b&15)*0x11)) for b in range(256)) + '};\n'
 + 'const uint32_t scale2_pairs[256]={' + ','.join(str((((b>>4)*0x1100)|((b&15)*0x11))*65537) for b in range(256)) + '};\n'
 + 'const uint16_t tile_rows[112]={' + ','.join(str(y//8*640+y%8*4) for y in range(112)) + '};\n'
 + 'const uint16_t tile_columns[80]={' + ','.join(str(x//4*32+x%4) for x in range(80)) + '};\n')
