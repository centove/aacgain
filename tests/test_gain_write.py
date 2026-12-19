#!/usr/bin/env python
"""Gain changes must rewrite exactly the expected global_gain fields.

The expected digests are of the audio samples (not the whole file, whose
container metadata can change) after each gain change. They were produced
by aacgain 2.0's patched faad2 parser, before it was replaced by its own
bitstream walker, so this test pins the walker to the old output."""

import hashlib
import os
import os.path
import shutil
import struct
import subprocess
import sys
import tempfile

DIR_PATH = os.path.dirname(os.path.realpath(__file__))
M4A_PATH = os.path.join(DIR_PATH, 'rickroll_crop.m4a')

EXPECTED = {
    '3': '1aa6eb6ee6a0fdd6abf65b4222673933ab3b118bedd75f063c282c6f1ce9d830',
    '-5': '0fa938115dce7696e9f48abf0eb5994c5692baff485bb7491f5992855744bf51',
    '60': '31c3134119298fa22a34b8ce881759a399083289143f7119cb83ca8c83c11bab',
    '-60': '37c03b11a69c0c0e3c750ab7edf4d89f32d2740dc77f4925444dd8de0079a061',
}


def find_atom(data, path, start=0, end=None):
    end = len(data) if end is None else end
    pos = start
    while pos < end:
        size, kind = struct.unpack('>I4s', data[pos:pos + 8])
        if size < 8:
            break
        if kind.decode('latin-1') == path[0]:
            if len(path) == 1:
                return pos
            return find_atom(data, path[1:], pos + 8, pos + size)
        pos += size
    return None


def audio_samples(data):
    """The bytes of every sample of the (only) track, in order."""
    stbl = ['moov', 'trak', 'mdia', 'minf', 'stbl']
    stsz = find_atom(data, stbl + ['stsz'])
    fixed, count = struct.unpack('>II', data[stsz + 12:stsz + 20])
    if fixed:
        sizes = [fixed] * count
    else:
        sizes = struct.unpack('>%dI' % count, data[stsz + 20:stsz + 20 + 4 * count])

    stco = find_atom(data, stbl + ['stco'])
    if stco is not None:
        chunks, = struct.unpack('>I', data[stco + 12:stco + 16])
        offsets = struct.unpack('>%dI' % chunks, data[stco + 16:stco + 16 + 4 * chunks])
    else:
        co64 = find_atom(data, stbl + ['co64'])
        chunks, = struct.unpack('>I', data[co64 + 12:co64 + 16])
        offsets = struct.unpack('>%dQ' % chunks, data[co64 + 16:co64 + 16 + 8 * chunks])

    stsc = find_atom(data, stbl + ['stsc'])
    entries, = struct.unpack('>I', data[stsc + 12:stsc + 16])
    runs = [struct.unpack('>III', data[stsc + 16 + 12 * i:stsc + 28 + 12 * i])
            for i in range(entries)]

    out = bytearray()
    sample = 0
    for i, (first_chunk, per_chunk, _) in enumerate(runs):
        last_chunk = runs[i + 1][0] - 1 if i + 1 < len(runs) else chunks
        for chunk in range(first_chunk, last_chunk + 1):
            pos = offsets[chunk - 1]
            for _ in range(per_chunk):
                out += data[pos:pos + sizes[sample]]
                pos += sizes[sample]
                sample += 1
    if sample != count:
        raise Exception("sample table is inconsistent")
    return bytes(out)


def main():
    if len(sys.argv) < 2:
        raise Exception("Give path to aacgain binary on command line")
    binary = sys.argv[1]

    work_dir = tempfile.mkdtemp()
    try:
        for change, expected in sorted(EXPECTED.items()):
            path = os.path.join(work_dir, 'gain.m4a')
            shutil.copyfile(M4A_PATH, path)
            proc = subprocess.Popen([binary, '/q', '/s', 's', '/g', change, path],
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            stdout, stderr = proc.communicate()
            if proc.returncode != 0:
                print(stdout.decode(sys.getdefaultencoding(), 'replace'))
                print(stderr.decode(sys.getdefaultencoding(), 'replace'))
                raise Exception("/g {0} failed (exit code {1})".format(change, proc.returncode))
            with open(path, 'rb') as f:
                digest = hashlib.sha256(audio_samples(f.read())).hexdigest()
            if digest != expected:
                raise Exception("/g {0}: audio samples differ from the expected result "
                                "({1})".format(change, digest))
    finally:
        shutil.rmtree(work_dir)

    print("All gain write tests passed")


if __name__ == "__main__":
    main()
