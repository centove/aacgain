#!/usr/bin/env python
"""aacgain ignores faad2 error 4 (scalefactor out of range) on individual
frames. A file whose last frame has that error must still be accepted."""

import os
import os.path
import shutil
import struct
import subprocess
import sys
import tempfile

DIR_PATH = os.path.dirname(os.path.realpath(__file__))
M4A_PATH = os.path.join(DIR_PATH, 'rickroll_crop.m4a')


def find_atom(data, path, start=0, end=None):
    end = len(data) if end is None else end
    pos = start
    while pos < end:
        size, kind = struct.unpack('>I4s', data[pos:pos + 8])
        if kind.decode('latin-1') == path[0]:
            if len(path) == 1:
                return pos
            return find_atom(data, path[1:], pos + 8, pos + size)
        pos += size
    raise Exception("atom {0} not found".format(path[0]))


def last_sample_offset(data):
    """Byte offset of the last audio sample. The fixture keeps all samples in
    one chunk of one track, so the samples are contiguous."""
    stbl = ['moov', 'trak', 'mdia', 'minf', 'stbl']
    stsz = find_atom(data, stbl + ['stsz'])
    count, = struct.unpack('>I', data[stsz + 16:stsz + 20])
    sizes = struct.unpack('>%dI' % count, data[stsz + 20:stsz + 20 + 4 * count])
    stco = find_atom(data, stbl + ['stco'])
    chunks, first_chunk = struct.unpack('>II', data[stco + 12:stco + 20])
    if chunks != 1:
        raise Exception("expected one chunk in the test file")
    return first_chunk + sum(sizes[:-1])


def main():
    if len(sys.argv) < 2:
        raise Exception("Give path to aacgain binary on command line")
    binary = sys.argv[1]

    with open(M4A_PATH, 'rb') as f:
        data = bytearray(f.read())
    # Flipping this bit in the last frame makes a scalefactor go out of
    # range (faad2 error 4) without causing any other decoding error.
    data[last_sample_offset(data) + 8] ^= 0x80

    work_dir = tempfile.mkdtemp()
    try:
        path = os.path.join(work_dir, 'last_frame_error.m4a')
        with open(path, 'wb') as f:
            f.write(data)
        proc = subprocess.Popen([binary, '/q', '/s', 'r', '/s', 's', path],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        stdout, stderr = proc.communicate()
        stdout = stdout.decode(sys.getdefaultencoding(), 'replace')
        stderr = stderr.decode(sys.getdefaultencoding(), 'replace')
        if proc.returncode != 0 or 'Sanitizer' in stderr or 'Recommended "Track"' not in stdout:
            print(stdout)
            print(stderr)
            raise Exception("file with error 4 in its last frame was rejected (exit code {0})".format(
                proc.returncode))
    finally:
        shutil.rmtree(work_dir)

    print("All decode error tests passed")


if __name__ == "__main__":
    main()
