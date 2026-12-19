#!/usr/bin/env python3
"""Generate aacgain/aac_huffman_tables.h from FFmpeg's libavcodec/aactab.c.

Usage: gen_huffman_tables.py path/to/aactab.c aacgain/aac_huffman_tables.h

aactab.c holds the AAC Huffman codebooks of ISO/IEC 14496-3 (tables
4.A.1 - 4.A.12) as codeword and length arrays. The tables are fixed by the
standard, so this only needs to be run again if the output format changes.
"""
import re
import sys

src = open(sys.argv[1]).read()


def arr(name):
    m = re.search(r'%s\[\d*\]\s*=\s*\{(.*?)\};' % re.escape(name), src, re.S)
    return [int(x, 0) for x in re.findall(r'0x[0-9a-fA-F]+|\d+', m.group(1))]
out = []
out.append('''/*
** aacgain - AAC Huffman codebooks (ISO/IEC 14496-3, tables 4.A.1 - 4.A.12)
**
** The codeword values and lengths below are the standard's tables, taken from
** FFmpeg's libavcodec/aactab.c:
**   Copyright (c) 2005-2006 Oded Shimon
**   Copyright (c) 2006-2007 Maxim Gavrilov
** FFmpeg is licensed under the GNU LGPL version 2.1 or later; as permitted by
** that licence, this file is distributed under the GNU GPL version 2 or later,
** like the rest of aacgain. Generated file, do not edit.
**/

#ifndef AAC_HUFFMAN_TABLES_H
#define AAC_HUFFMAN_TABLES_H

#include <stdint.h>
''')
def emit(name, typ, vals, per=12):
    out.append('static const %s %s[%d] = {' % (typ, name, len(vals)))
    for i in range(0, len(vals), per):
        fmt = '0x%x' if 'codes' in name else '%d'
        out.append('    ' + ', '.join(fmt % v for v in vals[i:i+per]) + ',')
    out.append('};\n')
emit('aac_sf_codes', 'uint32_t', arr('ff_aac_scalefactor_code'), 8)
emit('aac_sf_bits', 'uint8_t', arr('ff_aac_scalefactor_bits'), 16)
for i in range(1, 12):
    c = arr('codes%d' % i); b = arr('bits%d' % i)
    assert len(c) == len(b)
    emit('aac_spec_codes%d' % i, 'uint16_t', c, 10)
    emit('aac_spec_bits%d' % i, 'uint8_t', b, 16)
out.append('static const uint16_t *const aac_spec_codes[11] = {\n    ' + ', '.join('aac_spec_codes%d' % i for i in range(1,12)) + '\n};\n')
out.append('static const uint8_t *const aac_spec_bits[11] = {\n    ' + ', '.join('aac_spec_bits%d' % i for i in range(1,12)) + '\n};\n')
sizes = [len(arr('codes%d' % i)) for i in range(1,12)]
out.append('static const uint16_t aac_spec_sizes[11] = {\n    ' + ', '.join(map(str, sizes)) + '\n};\n')
out.append('#endif\n')
open(sys.argv[2], 'w').write('\n'.join(out))
print(sizes)
