#!/usr/bin/env python
"""Single-channel gain changes (/l) on stereo AAC.

lr_stereo.m4a is 4 s of rickroll_crop, encoded by FFmpeg's AAC encoder with
M/S and intensity stereo turned off (-aac_ms 0 -aac_is 0), so its two
channel streams are the left and right channels and each can be changed on
its own. rickroll_crop.m4a uses M/S stereo, so /l must refuse it.

The expected digests are of the audio samples after each change. They were
checked against FFmpeg's decoder: the changed channel's output was the
original scaled by the change, within float rounding, and the other
channel's output was bit-identical."""

import hashlib
import os
import os.path
import shutil
import subprocess
import sys
import tempfile

from test_gain_write import audio_samples

DIR_PATH = os.path.dirname(os.path.realpath(__file__))
LR_PATH = os.path.join(DIR_PATH, 'lr_stereo.m4a')
JOINT_PATH = os.path.join(DIR_PATH, 'rickroll_crop.m4a')

EXPECTED = {
    ('0', '2'): '8236cb056afcb71e139c7d0ea0f0a5cf98f2862d035f7b5d8b06db011a4d908c',
    ('1', '-3'): '247989198618edb3eba1204a7976a06d8439592fa807027b3b74d560555c805e',
}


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


def samples(path):
    with open(path, 'rb') as f:
        return audio_samples(f.read())


def digest(path):
    return hashlib.sha256(samples(path)).hexdigest()


def main():
    if len(sys.argv) < 2:
        raise Exception("Give path to aacgain binary on command line")
    binary = sys.argv[1]

    work_dir = tempfile.mkdtemp()
    try:
        path = os.path.join(work_dir, 'lr.m4a')
        orig = samples(LR_PATH)

        # each channel on its own, pinned to output checked with a decoder
        for (channel, steps), expected in sorted(EXPECTED.items()):
            shutil.copyfile(LR_PATH, path)
            run(binary, ['/q', '/s', 's', '/l', channel, steps, path])
            got = digest(path)
            if got != expected:
                raise Exception("/l {0} {1}: audio samples differ from the expected result "
                                "({2})".format(channel, steps, got))
            if samples(path) == orig:
                raise Exception("/l {0} {1} did not change the file".format(channel, steps))

        # the left and right changes together are a whole-file change
        shutil.copyfile(LR_PATH, path)
        run(binary, ['/q', '/s', 's', '/l', '0', '2', path])
        left_only = samples(path)
        run(binary, ['/q', '/s', 's', '/l', '1', '2', path])
        both = digest(path)
        shutil.copyfile(LR_PATH, path)
        run(binary, ['/q', '/s', 's', '/g', '2', path])
        if digest(path) != both:
            raise Exception("/l 0 2 then /l 1 2 differs from /g 2")
        if samples(path) == left_only:
            raise Exception("/l 0 2 changed both channels")

        # undo restores the original samples
        shutil.copyfile(LR_PATH, path)
        run(binary, ['/q', '/l', '1', '-3', path])
        run(binary, ['/q', '/u', path])
        if samples(path) != orig:
            raise Exception("undo after /l 1 -3 did not restore the audio")

        # joint stereo (M/S) files are refused and left alone
        path = os.path.join(work_dir, 'joint.m4a')
        shutil.copyfile(JOINT_PATH, path)
        before = samples(path)
        rc, _, stderr = run(binary, ['/q', '/s', 's', '/l', '0', '2', path], expect_ok=False)
        if rc == 0 or 'joint stereo' not in stderr:
            print(stderr)
            raise Exception("/l was not refused on a joint stereo file")
        if samples(path) != before:
            raise Exception("refused /l modified the file")
    finally:
        shutil.rmtree(work_dir)

    print("All channel gain tests passed")


if __name__ == "__main__":
    main()
