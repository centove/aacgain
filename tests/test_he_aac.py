#!/usr/bin/env python
"""Gain changes on HE-AAC (SBR) files. he_aac.m4a is 2 s of pink noise and
a tone, encoded by FDK AAC as HE-AAC at 48 kbit/s.

aacgain re-analyzes the file with libfaad, which decodes the SBR high band,
so a gain change that left the high band behind would show up as a track
gain that moved by less than the change."""

import os
import os.path
import re
import shutil
import subprocess
import sys
import tempfile

DIR_PATH = os.path.dirname(os.path.realpath(__file__))
M4A_PATH = os.path.join(DIR_PATH, 'he_aac.m4a')


def run(binary, args, expect_ok=True):
    proc = subprocess.Popen([binary] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    stdout, stderr = proc.communicate()
    stdout = stdout.decode(sys.getdefaultencoding(), 'replace')
    stderr = stderr.decode(sys.getdefaultencoding(), 'replace')
    if 'Sanitizer' in stderr or (expect_ok and proc.returncode != 0):
        print(stdout)
        print(stderr)
        raise Exception("aacgain {0} failed (exit code {1})".format(' '.join(args), proc.returncode))
    return proc.returncode, stdout, stderr


def track_gain(binary, path):
    _, stdout, _ = run(binary, ['/q', '/s', 's', path])
    m = re.search(r'Recommended "Track" dB change: (-?[0-9.]+)', stdout)
    if not m:
        print(stdout)
        raise Exception("no track gain for " + path)
    return float(m.group(1))


def main():
    if len(sys.argv) < 2:
        raise Exception("Give path to aacgain binary on command line")
    binary = sys.argv[1]

    work_dir = tempfile.mkdtemp()
    try:
        path = os.path.join(work_dir, 'he.m4a')
        shutil.copyfile(M4A_PATH, path)
        orig = track_gain(binary, path)

        # whole-file changes move the low and high bands together
        for steps in (-4, 6, -2):
            shutil.copyfile(M4A_PATH, path)
            run(binary, ['/q', '/s', 's', '/g', str(steps), path])
            moved = orig - track_gain(binary, path)
            if abs(moved - steps * 1.5) > 0.1:
                raise Exception("/g {0} moved the track gain by {1:.2f} dB".format(steps, moved))

        # odd steps round toward zero to 3 dB steps, with a warning
        shutil.copyfile(M4A_PATH, path)
        _, _, stderr = run(binary, ['/q', '/s', 's', '/g', '3', path])
        if '3 dB steps' not in stderr:
            print(stderr)
            raise Exception("no warning for an odd number of steps")
        moved = orig - track_gain(binary, path)
        if abs(moved - 3.0) > 0.1:
            raise Exception("/g 3 moved the track gain by {0:.2f} dB, not 3.0".format(moved))

        # /r applies the track gain, and undo restores the original
        shutil.copyfile(M4A_PATH, path)
        run(binary, ['/q', '/r', path])
        after = track_gain(binary, path)
        if abs(after) > 1.6:
            raise Exception("after /r the track gain is still {0:.2f} dB".format(after))
        run(binary, ['/q', '/u', path])
        undone = track_gain(binary, path)
        if abs(undone - orig) > 0.01:
            raise Exception("undo left the track gain at {0:.2f} dB, not {1:.2f}".format(undone, orig))

        # per-channel changes are refused and leave the file untouched
        shutil.copyfile(M4A_PATH, path)
        with open(path, 'rb') as f:
            before = f.read()
        rc, stdout, stderr = run(binary, ['/q', '/s', 's', '/l', '0', '2', path], expect_ok=False)
        if rc == 0 or 'HE-AAC' not in stderr:
            print(stdout, stderr)
            raise Exception("/l was not refused")
        with open(path, 'rb') as f:
            if f.read() != before:
                raise Exception("refused /l modified the file")
    finally:
        shutil.rmtree(work_dir)

    print("All HE-AAC tests passed")


if __name__ == "__main__":
    main()
