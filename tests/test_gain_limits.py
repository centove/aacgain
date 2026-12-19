#!/usr/bin/env python
"""Gain changes that run past the limits of the global_gain field, and
auto-clipping in track mode (dgilman/aacgain issues #8 and #9)."""

import os
import os.path
import re
import shutil
import subprocess
import sys
import tempfile

DIR_PATH = os.path.dirname(os.path.realpath(__file__))
M4A_PATH = os.path.join(DIR_PATH, 'rickroll_crop.m4a')

MIN_GAIN = re.compile(r'Min mp3 global gain field: (\d+)')
MAX_GAIN = re.compile(r'Max mp3 global gain field: (\d+)')


def run(binary, args):
    proc = subprocess.Popen([binary] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    stdout, stderr = proc.communicate()
    stdout = stdout.decode(sys.getdefaultencoding(), 'replace')
    stderr = stderr.decode(sys.getdefaultencoding(), 'replace')
    if proc.returncode != 0 or 'Sanitizer' in stderr:
        print(stdout)
        print(stderr)
        raise Exception("aacgain {0} failed (exit code {1})".format(' '.join(args), proc.returncode))
    return stdout, stderr


def gain_range(binary, path):
    """Re-analyze the file (which must still decode) and return its min and max global_gain."""
    stdout, _ = run(binary, ['/q', '/s', 'r', '/s', 's', path])
    return int(MIN_GAIN.search(stdout).group(1)), int(MAX_GAIN.search(stdout).group(1))


def check_large_change(binary, work_dir, change):
    path = os.path.join(work_dir, 'limits.m4a')
    shutil.copyfile(M4A_PATH, path)
    _, stderr = run(binary, ['/q', '/s', 's', '/g', str(change), path])
    if 'was limited' not in stderr:
        raise Exception("gain change {0}: expected a warning that it was limited".format(change))
    low, high = gain_range(binary, path)
    if low < 1 or high > 255:
        raise Exception("gain change {0}: global gain out of range: {1}..{2}".format(change, low, high))
    return low, high


def check_autoclip_at_zero_change(binary, work_dir):
    # Raise the gain by 8 steps (12 dB) so the track clips; the suggested
    # change is then -4, and /m 4 brings it to 0. Auto-clip (/k) must still
    # lower the gain so the track no longer clips.
    path = os.path.join(work_dir, 'clipping.m4a')
    shutil.copyfile(M4A_PATH, path)
    run(binary, ['/q', '/s', 's', '/g', '8', path])
    stdout, _ = run(binary, ['/s', 'r', '/r', '/k', '/m', '4', path])
    if 'auto-clipped' not in stdout or 'Applying mp3 gain change of -2' not in stdout:
        print(stdout)
        raise Exception("auto-clip was not applied when the suggested change was 0")


def main():
    if len(sys.argv) < 2:
        raise Exception("Give path to aacgain binary on command line")
    binary = sys.argv[1]

    work_dir = tempfile.mkdtemp()
    try:
        low, _ = check_large_change(binary, work_dir, -150)
        if low != 1:
            raise Exception("gain change -150: expected the quietest frames at 1, got {0}".format(low))
        _, high = check_large_change(binary, work_dir, 200)
        if high != 255:
            raise Exception("gain change 200: expected the loudest frames at 255, got {0}".format(high))
        check_autoclip_at_zero_change(binary, work_dir)
    finally:
        shutil.rmtree(work_dir)

    print("All gain limit tests passed")


if __name__ == "__main__":
    main()
