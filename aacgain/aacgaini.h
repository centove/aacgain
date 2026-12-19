/*
** aacgain - modifications to mp3gain to support mp4/m4a files
** Copyright (C) David Lasker, 2004-2010 Altos Design, Inc.
**
** This program is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 2 of the License, or
** (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
**/

#ifndef __AACGAINI_H__
#define __AACGAINI_H__

//internal interface for aacgain.c

typedef double decode_t;

#define ERR_NO_MEM    1000

//stream parameters the bitstream walker needs (see aac_walk.h)
typedef struct AacWalkConfig
{
    unsigned char object_type;  //1 = Main, 2 = LC, 4 = LTP
    unsigned char sf_index;     //sampling frequency index, 0..11
    unsigned short frame_length; //1024 or 960
} AacWalkConfig;

typedef struct GainFixup
{
    struct GainFixup *next;
    unsigned long sampleId;
    unsigned long sample_offset;
    unsigned char bit_offset;
    unsigned char channel; //0=>left or mono, 1=>right; more in multichannel files
    //first stream of a channel pair coded jointly (M/S or intensity stereo)
    //in this frame; the next fixup is the pair's second stream
    unsigned char joint;
    unsigned char orig_gain;
    //smallest and largest spectral scalefactor in the frame (global_gain included).
    //All scalefactors move with global_gain and must stay within 0..255.
    unsigned char sf_min, sf_max;
} GainFixup, *GainFixupPtr;

typedef struct GainData
{
    char *mp4file_name;
    char *temp_name;
	void *mp4File;
	void *itmfList;
    void *hDecoder;
    void* preserve_timestamp;
    int track;
    AacWalkConfig walk_cfg;
    unsigned long samplerate;
    unsigned char channels;
    int gain_read, abort;
    int sbr; //HE-AAC: SBR signalled in the header or found in the stream
    int analyze, use_temp, open_for_write;
    unsigned long sampleId;
    GainFixupPtr GainHead, GainTail;
    unsigned long joint_frames; //access units with a jointly coded channel pair
    unsigned long sbr_units;  //access units with SBR data
    unsigned long sbr_coarse; //of those, units with 3 dB envelopes
    unsigned long sbr_bad;    //access units whose SBR data could not be parsed
    unsigned long sbr_squeezed; //rewritten units with energies moved up to 2 steps to fit
    unsigned long sbr_relaxed; //rewritten units whose high band moved less than the gain
    struct AacSbrState *sbr_state;
    decode_t peak;
    unsigned char min_gain, max_gain;
} GainData, *GainDataPtr;

#endif
