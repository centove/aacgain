# aacgain

aacgain is a modification of Glen Sawyer's [mp3gain](http://mp3gain.sourceforge.net)
that supports AAC (mp4/m4a/QuickTime) files as well as mp3 files. It analyzes
how loud your music sounds and changes the volume without re-encoding it. If
you are not familiar with mp3gain, read about it first.

## About this fork

This is a fork of [dgilman/aacgain](https://github.com/dgilman/aacgain), based
on its version 2.0.0. The program is the work of the people below; this fork
builds on it.

- **Glen Sawyer** created mp3gain.
- **David Lasker** (Altos Design, Inc.) created aacgain, which added AAC
  support to mp3gain, and maintained it through version 1.9.
- **David Gilman** moved the project to GitHub, rewrote the build system and
  released version 2.0.0.
- **Carter Thaxton** added support for files with multiple audio tracks, and
  **Sappharad** fixed files being deleted on error.

See [Acknowledgements](#acknowledgements) for everyone else who helped, and
[License](#license) for the terms.

## Changes in this fork

These changes were made after version 2.0.0 and have not been released. The
program still reports its version as 2.0.0.

### New features

- **HE-AAC files are supported** (SBR, including HE-AAC v2), for analysis, tags
  and gain changes. Gain changes are rounded toward zero to steps of 3 dB, with
  a warning, because most of these files store their SBR energies in 3 dB steps.
- **`/l` changes one channel of a stereo AAC file**, without loss, when the
  channels are coded as plain left and right. Joint stereo files are refused.
  Before, `/l 0` changed both channels and `/l 1` changed neither.
- **The system's faad2 library is used** instead of a patched copy, so aacgain
  builds against current faad2 releases (2.11, and 2.12 over FAAD3). aacgain now
  finds the gain fields with its own bitstream parser.

### Fixes

- Gain can no longer be lowered to 0, which silenced frames for good. Changes
  now stop at the lowest or highest value that keeps a frame valid, and aacgain
  warns when that happens to an AAC file
  ([upstream issue 9](https://github.com/dgilman/aacgain/issues/9)).
- `/r /k` now lowers the gain of a track that clips even when its suggested
  change is 0 ([upstream issue 8](https://github.com/dgilman/aacgain/issues/8)).
- Saving is safer: if copying to the temp file fails, for example on a full
  disk, the original is left untouched. On Linux and macOS the new file replaces
  the original in one step, so a failed rename can't lose it.
- Fixed crashes on truncated mp4 files and on mp4 files that can't be opened.
- A file is no longer rejected because its last frame has a decoding error that
  aacgain ignores in every other frame.

### Development

- GitHub Actions builds and tests every pull request, including with
  AddressSanitizer.
- There are new regression tests for the changes above.
- aacgain's own code builds without compiler warnings, and CI fails on new ones.

## Usage notes

1. **Back up your music files before using aacgain!** Unlike mp3gain, aacgain is
   not completely reversible. The undo option is intended to restore a music
   file to be functionally equivalent to its original state, but it will not be
   bit-for-bit identical to the original file. It is possible for Apple to
   change the iTunes music file format in ways that are incompatible with
   aacgain, resulting in corrupted music files that cannot be restored to their
   original state. The authors are not responsible for damaged files.
2. aacgain supports files in the mp4/QuickTime file format. These files usually
   have a file extension of .mp4, .m4a or .m4v. Raw AAC files and Apple Lossless
   files are not supported.
3. On HE-AAC (SBR) files, gain changes are made in steps of 3 dB, and `/l` (one
   channel) is not supported.
4. On other stereo AAC files, `/l` works only when the channels are coded as
   plain left and right. Most AAC encoders use joint stereo coding (M/S or
   intensity stereo), where one channel can't be changed without re-encoding
   the file, so aacgain refuses, as mp3gain does for joint stereo MP3 files.
   Files encoded with `ffmpeg -aac_ms 0 -aac_is 0` or `faac --joint 0` can be
   changed one channel at a time.
5. DRM'ed files purchased from the iTunes music store are not supported. You
   may convert these to .m4a format by burning them to a CD-ROM and importing
   them back into iTunes, or by using one of the underground methods to
   losslessly convert them to .m4a.
6. aacgain takes the same command line options as mp3gain, plus `/i <n>`, which
   chooses the audio track in a file that has several (the default is 0, the
   first). Run `aacgain -h` for the full list. Options can start with `/`
   or `-`.
7. If you rename aacgain.exe to mp3gain.exe, it will work with the Visual Basic
   front end MP3GainGUI.exe.
8. When calculating or applying album gain, you may mix AAC and mp3 files in the
   same command.
9. The `/t` (use temp file) option is ignored for AAC files. A temp file is
   always used. The mp4v2 Optimize function is used to copy the processed file
   back to the original name. Experience has shown that this is required for
   processed music files to play on older iPods.
10. The `/w` (wrap) option is ignored for AAC files, since allowing an AAC file
    to wrap will leave it in an unplayable state.
11. The `/f` (assume input file is an MPEG 2 Layer III) option is ignored for
    mp4/m4a/m4v files. If a file starts with an `ftyp` atom, it is assumed to be
    an mp4 container, even if `/f` was specified.
12. The `/s i` (ID3v2) option is ignored for mp4/m4a/m4v files. The tags for
    these files are stored in iTunes metadata format as described below.

### Tags

aacgain adds these metadata tags to mp4/m4a files:

- `replaygain_track_gain`
- `replaygain_album_gain`
- `replaygain_track_peak`
- `replaygain_album_peak`
- `replaygain_track_minmax`
- `replaygain_album_minmax`
- `replaygain_undo`

These are all free-form metadata tags (`moov.udta.meta.ilst.----`) with `data`
text fields in the same format as the mp3gain equivalents. You may use
AtomicParsley to view them.

## Building

aacgain builds with CMake and links the faad2 library (libfaad) that your system
provides, through its public API only. Install its development package first:
`libfaad-dev` on Debian and Ubuntu, `faad2-devel` on Fedora, `faad2` on Arch and
Homebrew. It is tested with faad2 2.11 and 2.12 (the compatibility library over
FAAD3); note that 2.12 no longer decodes AAC Main and LTP files. mp4v2 is still
bundled, so on Linux you also need autoconf, automake and libtool:

```sh
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
for t in tests/test*.py; do python3 "$t" build/aacgain/aacgain; done
```

The binary is `build/aacgain/aacgain`.

| CMake option | Default | Effect |
| --- | --- | --- |
| `AACGAIN_BUNDLED_FAAD2` | `OFF` (always `ON` on Windows) | Builds the faad2 submodule in `3rdparty/faad2` instead of using the system library |
| `AACGAIN_WERROR` | `OFF` | Treats compiler warnings in aacgain's own code as errors |

GitHub Actions runs the same steps against Ubuntu's and Debian testing's
libfaad, against the bundled faad2, and in an AddressSanitizer build, on pushes
to master and on pull requests. Only Linux is covered.

## How aacgain works

**mp4v2** parses the mp4/QuickTime file format, reads the individual samples
that are passed to faad2, and reads and writes the ReplayGain metadata tags.

**faad2** decodes the AAC frames into linear PCM for analysis by the ReplayGain
algorithm.

**`aac_walk.c`** is a small AAC bitstream parser of aacgain's own. It walks each
frame far enough to find the offset and original value of every `global_gain`
field, and the range of the scalefactors that move with it, which limits how far
`global_gain` can be changed. It handles AAC LC, Main and LTP. Its Huffman
tables, `aac_huffman_tables.h`, are generated from FFmpeg's copy of the
standard's tables by `tools/gen_huffman_tables.py`. (aacgain 2.0 and earlier did
this with patched copies of faad2's `syntax.c` and `decoder.c`, which tied it to
faad2's internals.)

**HE-AAC files** rebuild the high band by SBR from energies stored as absolute
levels, so they must move with `global_gain`. Energies cannot go below 0, and
most frames have bands at 0, so aacgain does not just shift the coded values: it
decodes each SBR envelope, computes the new energies (clamped at 0), and
re-encodes them, as time or frequency deltas, whichever is shorter. The new SBR
data is padded to the size of its fill element, so every frame keeps its size.
When the new data does not fit, energies may move up to 2 steps from their
targets to shorten it, and failing that the frame's high band moves by less than
the gain; aacgain warns when this happens.

**To apply a gain change**, aacgain copies the file to a temp file, changes the
frames in place there, writes an optimized copy with mp4v2, and replaces the
original with it.

`aacgain.cpp` is a wrapper for the above. `mp3gain.c` calls it when the symbol
`AACGAIN` is defined; mp3gain versions 1.5 and later include this modification.

## Support

This is free software. No support is provided. The changes listed under
[Changes in this fork](#changes-in-this-fork) are not the work of the original
authors, so please don't send them questions about those.

You may try to post questions on the Hydrogenaudio
[AAC Tech forum](http://www.hydrogenaudio.org/forums/index.php?showforum=14),
which David Lasker used to announce new releases of aacgain.

## Release history

These are the original release notes, up to the version this fork is based on.

### Version 2.0

- Fixed a bug where mp4 files would be silently deleted on error.
  Thanks to Sappharad for the fix. http://www.sappharad.com/
- Add support for files with multiple audio tracks.
  Thanks to Carter Thaxton for the fix.
- Rewrote the build system
- Updated faad2 to 2.9.1, mp4v2 to 3.0.4

### Version 1.9

- Fixed a bug in mp4v2 which caused iTunes music video files
  to fail with "not a valid mp4/m4a file" error.
- Gives a more meaningful error message when attempting to
  process Apple Lossless files.
- Built with updated mp4v2 from Google Code, which should build
  error-free on modern Windows and Linux systems.
- Built with updated faad2 code, which should build error-free
  on modern Windows and Linux systems.
- Built with latest mp3gain version 1.5.2 sources checked into CVS,
  which include id3v2 tag support.
- MSVC++ solution and project files have been converted to Visual
  C++ 2010 Express Edition.

### Version 1.8

- Built with mpeg4ip/mp4v2 version 1.6.1. aacgain 1.7.1 was built with
  version 1.5.20. mp4v2 version 1.6.1 corrects problems that corrupted
  video files containing Quicktime chapter markers.
- Built with latest mp3gain version 1.4.7 sources checked into CVS.
  The mp3gain changes made since 1.7.1 support sample rates up to 96000.
  Previous versions had a maxmimum sample rate of 48000.
- Ignores faad2 "scalefactor out of range" errors. These errors resulted
  in "invalid file format" errors on apparently good files.

### Version 1.7.1

- MSVC++ solution and project files have been converted to Visual
  C++ 2005 Express Edition. Other than the version number, no other
  source code changes have been made.

### Version 1.7

- If the total length of the directory plus file name path exceeded
  64 bytes, memory corruption would occur. This has been corrected.

### Version 1.6

- Files with a 'cprt' (copyright) tag are now processed correctly.
  Previous versions of aacgain corrupted the metadata of files with a
  copyright tag.
- AACGain now works on video or other files where the first audio track
  has a track number of other than 1. Previous versions required the
  audio track to have a number of 1. AACGain will still only process
  the first audio track found on a file. Thanks to Arthur Yarwood at
  Sony Computer Entertainment Europe for this fix.

### Version 1.5

- Running AACGain on Apple lossless or other unsupported file format
  resulted in a crash with an unhandled exception. This is now fixed.

### Version 1.4

- Temporary files are created in the same directory as the input file.
  Formerly they were created in the same directory that the program was run
  in. This solves a problem only seen on Unix systems where the temporary
  file could not be renamed back to the original input filename, if the
  input file was located on a different filesystem from where the program
  was run. Windows users are unaffected by this problem and can continue to
  use 1.3.

### Version 1.3

- Always uses the /t (use temp file) option, even if it is not specified
  on the command line. This resolves issues where processed files would
  not play on the iPod Shuffle.
- Preserves original values of MP4 properties bufferSizeDB, maxBitrate and
  avgBitrate. Without this change, mpeg4ip/mp4vs was recalulating the
  actual values of these parameters. This caused bitrate as displayed by
  iTunes to change slightly, i.e. songs ripped at 320KB would display as
  319KB.
- Incorporates recent changes to mp3gain which prevent crashes when
  working with 48KB files on Linux.
- Source code directory structure was reorganized to be compatible with mp3gain
  CVS on sourceforge. Thanks to Glen Sawyer, the AACGain source code is now
  hosted on sourceforge's CVS repository as part of the mp3gain project.

### Version 1.2

- Fixes compatibility issue with MP3GainGUI version 1.2.5 or 1.3.4.
- All temporary files created are erased.

### Version 1.1

- Multi-channel and mono files now work.
- Fixes compatibility issues with MP3GainGUI:
  - /o option always outputs Album gain
- /f option is ignored for AAC files - see usage notes below.
- Uses portable versions of all library functions, and has been
  successfully compiled under Linux. Thanks to Prakash Punnoor
  for his help with this.

## Acknowledgements

From David Lasker, the original author of aacgain:

> I am a total newbie to digital audio, and I created AACGain primarily as a
> learning exercise. I couldn't have done it without the help of others:
>
> 1. Thanks to the user community at hydrogenaudio.org and audiocoding.com,
>    especially Menno and Hans-Jürgen.
> 2. Thanks to Bill May for helping me get started with mp4v2.
> 3. Thanks to Prakash Punnoor, Hardloaf, Ben Allison, and Miguel Angel Alvarez
>    for their help with Linux and Mac.
> 4. Last, but not least, thanks to Glen Sawyer for creating mp3gain.
>
> Dave Lasker\
> dave@altosdesign.com

This fork also uses tables from [FFmpeg](https://ffmpeg.org) (AAC Huffman
tables) and from faad2 (scalefactor band and SBR tables; code from FAAD2 is
copyright (c) Nero AG, www.nero.com).

## License

aacgain - modifications to mp3gain to support mp4/m4a files\
Copyright (C) 2004-2010 David Lasker, Altos Design, Inc.

This program is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free Software
Foundation; either version 2 of the License, or (at your option) any later
version.

This program is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the [GNU General Public License](aacgain/COPYING) for
more details.

mp3gain is copyright (C) 2001-2009 Glen Sawyer and is licensed under the
[GNU Lesser General Public License](mp3gain/lgpl.txt), version 2.1 or later.
