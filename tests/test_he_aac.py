#!/usr/bin/env python
"""HE-AAC (SBR) files can be analyzed and tagged, but gain changes are
refused because SBR rebuilds the high band from absolute energies.
he_aac.m4a is 2 s of pink noise and a tone, encoded by FDK AAC as HE-AAC
at 48 kbit/s."""

import hashlib
import os
import os.path
import shutil
import subprocess
import sys
import tempfile

DIR_PATH = os.path.dirname(os.path.realpath(__file__))
M4A_PATH = os.path.join(DIR_PATH, 'he_aac.m4a')


def run(binary, args):
    proc = subprocess.Popen([binary] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    stdout, stderr = proc.communicate()
    stdout = stdout.decode(sys.getdefaultencoding(), 'replace')
    stderr = stderr.decode(sys.getdefaultencoding(), 'replace')
    if 'Sanitizer' in stderr:
        print(stderr)
        raise Exception("aacgain {0}: sanitizer error".format(' '.join(args)))
    return proc.returncode, stdout, stderr


def sha256(path):
    with open(path, 'rb') as f:
        return hashlib.sha256(f.read()).hexdigest()


def main():
    if len(sys.argv) < 2:
        raise Exception("Give path to aacgain binary on command line")
    binary = sys.argv[1]

    work_dir = tempfile.mkdtemp()
    try:
        path = os.path.join(work_dir, 'he.m4a')

        # analysis and tagging work
        shutil.copyfile(M4A_PATH, path)
        rc, stdout, stderr = run(binary, ['/q', '/s', 'r', path])
        if rc != 0 or 'Recommended "Track"' not in stdout:
            print(stdout, stderr)
            raise Exception("HE-AAC analysis failed (exit code {0})".format(rc))
        rc, stdout, stderr = run(binary, ['/q', '/s', 'c', path])
        if rc != 0 or 'Recommended "Track"' not in stdout:
            print(stdout, stderr)
            raise Exception("no stored ReplayGain tags after /s r")

        # gain changes are refused and leave the file untouched
        for args in (['/g', '2'], ['/r'], ['/a'], ['/l', '0', '2']):
            shutil.copyfile(M4A_PATH, path)
            rc, stdout, stderr = run(binary, ['/q', '/s', 's'] + args + [path])
            if rc == 0 or 'HE-AAC' not in stderr:
                print(stdout, stderr)
                raise Exception("gain change {0} was not refused".format(' '.join(args)))
            if sha256(path) != sha256(M4A_PATH):
                raise Exception("refused gain change {0} modified the file".format(' '.join(args)))
    finally:
        shutil.rmtree(work_dir)

    print("All HE-AAC tests passed")


if __name__ == "__main__":
    main()
