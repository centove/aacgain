#!/usr/bin/env python

import subprocess
import sys
import os
import os.path
import re
import shutil
import tempfile

# Gain intentionally lowered by 4dB, resulting in a ~5dB positive ReplayGain adjustment

MATCHER = re.compile('Recommended "Album" dB change for all files: ([0-9.]+)')

DIR_PATH = os.path.dirname(os.path.realpath(__file__))
MP3_PATH = os.path.join(DIR_PATH, 'rickroll_crop.mp3')
M4A_PATH = os.path.join(DIR_PATH, 'rickroll_crop.m4a')


def run(binary, args):
    proc = subprocess.Popen([binary] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    stdout, stderr = proc.communicate()
    return (proc.returncode,
            stdout.decode(sys.getdefaultencoding(), 'replace'),
            stderr.decode(sys.getdefaultencoding(), 'replace'))


def check_album_gain(binary, src_path, expected, extra_args=(), tolerance=0.0):
    # Work on a copy: analysis can write ReplayGain tags back to the file.
    work_dir = tempfile.mkdtemp()
    try:
        path = os.path.join(work_dir, os.path.basename(src_path))
        shutil.copyfile(src_path, path)
        rc, stdout, stderr = run(binary, list(extra_args) + [path])
    finally:
        shutil.rmtree(work_dir)
    match = MATCHER.search(stdout)
    if rc != 0 or not match:
        print(stdout)
        print(stderr)
        raise Exception("{0} test failed (exit code {1})".format(os.path.basename(path), rc))
    db_change = match.groups(1)[0]
    if abs(float(db_change) - float(expected)) > tolerance:
        raise Exception("{0} test returned invalid dB change: {1}".format(
            os.path.basename(path), db_change))


def check_truncated_m4a(binary):
    """A truncated m4a must be rejected cleanly: an error exit code, no crash,
    the file left as it was, and no temporary file left behind."""
    with open(M4A_PATH, 'rb') as f:
        data = f.read()
    work_dir = tempfile.mkdtemp()
    try:
        for size in (5000, 150000):
            for args in (['/s', 'r'], ['/r', '/c']):
                path = os.path.join(work_dir, 'truncated.m4a')
                with open(path, 'wb') as f:
                    f.write(data[:size])
                rc, stdout, stderr = run(binary, ['/q'] + args + [path])
                label = "truncated m4a ({0} bytes, {1})".format(size, ' '.join(args))
                if rc < 0 or 'Sanitizer' in stderr:
                    print(stderr)
                    raise Exception("{0}: aacgain crashed (exit code {1})".format(label, rc))
                if rc == 0:
                    print(stdout)
                    print(stderr)
                    raise Exception("{0}: expected an error exit code".format(label))
                with open(path, 'rb') as f:
                    if f.read() != data[:size]:
                        raise Exception("{0}: file was modified".format(label))
                leftovers = [n for n in os.listdir(work_dir) if n != 'truncated.m4a']
                if leftovers:
                    raise Exception("{0}: left files behind: {1}".format(label, leftovers))
    finally:
        shutil.rmtree(work_dir)


def main():
    if len(sys.argv) < 2:
        raise Exception("Give path to aacgain binary on command line")
    binary = sys.argv[1]

    # The test files carry stored ReplayGain tags. The first pass reads them;
    # the second (/s r) ignores them and runs the analysis. The m4a is decoded
    # by the system's faad2, whose output differs slightly between versions,
    # so its analysis gets a small tolerance.
    check_album_gain(binary, MP3_PATH, "5.580000")
    check_album_gain(binary, M4A_PATH, "5.390000")
    check_album_gain(binary, MP3_PATH, "5.580000", ['/s', 'r'])
    check_album_gain(binary, M4A_PATH, "5.390000", ['/s', 'r'], tolerance=0.05)

    check_truncated_m4a(binary)

    print("All tests passed")


if __name__ == "__main__":
    main()
