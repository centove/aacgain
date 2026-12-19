#!/usr/bin/env python
"""A fill element whose count is 15 with an escape count of 0 holds 14
bytes. fill_escape.m4a (pink noise and a tone, encoded by FDK AAC at
256 kbit/s) has one; aacgain must accept the file, analyze it and change
its gain."""

import os
import os.path
import shutil
import subprocess
import sys
import tempfile

DIR_PATH = os.path.dirname(os.path.realpath(__file__))
M4A_PATH = os.path.join(DIR_PATH, 'fill_escape.m4a')


def run(binary, args):
    proc = subprocess.Popen([binary] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    stdout, stderr = proc.communicate()
    stdout = stdout.decode(sys.getdefaultencoding(), 'replace')
    stderr = stderr.decode(sys.getdefaultencoding(), 'replace')
    if proc.returncode != 0 or 'Sanitizer' in stderr:
        print(stdout)
        print(stderr)
        raise Exception("aacgain {0} failed (exit code {1})".format(' '.join(args), proc.returncode))
    return stdout


def main():
    if len(sys.argv) < 2:
        raise Exception("Give path to aacgain binary on command line")
    binary = sys.argv[1]

    work_dir = tempfile.mkdtemp()
    try:
        path = os.path.join(work_dir, 'fill.m4a')
        shutil.copyfile(M4A_PATH, path)
        stdout = run(binary, ['/q', '/s', 'r', '/s', 's', path])
        if 'Recommended "Track"' not in stdout:
            print(stdout)
            raise Exception("no track gain for a file with an escaped fill element")
        run(binary, ['/q', '/s', 's', '/g', '2', path])
        run(binary, ['/q', '/s', 'r', '/s', 's', path])
    finally:
        shutil.rmtree(work_dir)

    print("All fill element tests passed")


if __name__ == "__main__":
    main()
