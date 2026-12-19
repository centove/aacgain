/*
** aacgain - modifications to mp3gain to support mp4/m4a files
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

#ifndef AAC_WALK_H
#define AAC_WALK_H

/*
** A minimal AAC bitstream walker. It parses each raw_data_block() of an
** AAC Main, LC or LTP access unit only as far as it needs to, to find the
** position of every global_gain field and the range of the scalefactors
** that move with it, and the SBR envelopes of HE-AAC files, which it can
** re-encode for a gain change. It does not decode audio: aacgain uses
** libfaad's public API for that.
*/

#include "aacgaini.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* error codes; values below 100 match libfaad's error codes */
#define AAC_WALK_ERR_SCALEFACTOR   4   /* scalefactor out of range (ignored by aacgain) */
#define AAC_WALK_ERR_CCE           6   /* coupling channel elements are not supported */
#define AAC_WALK_ERR_HUFFMAN       10  /* invalid Huffman codeword */
#define AAC_WALK_ERR_ELEMENTS      12  /* too many channels */
#define AAC_WALK_ERR_END_OF_DATA   14  /* access unit ended inside an element */
#define AAC_WALK_ERR_SECTION       15  /* section data out of range */
#define AAC_WALK_ERR_SFB           16  /* max_sfb or pulse_start_sfb out of range */
#define AAC_WALK_ERR_LTP_LAG       18  /* LTP lag out of range */
#define AAC_WALK_ERR_PCE           31  /* PCE that is not the first element */
#define AAC_WALK_ERR_SYNTAX        32  /* reserved or invalid value in the bitstream */
#define AAC_WALK_ERR_GAIN_CONTROL  1   /* gain control data (SSR only) */
#define AAC_WALK_ERR_OBJECT_TYPE   100 /* audio object type not supported */
#define AAC_WALK_ERR_SAMPLE_RATE   101 /* sampling frequency index not supported */
#define AAC_WALK_ERR_SBR           102 /* SBR data that could not be rewritten */

/* Set up cfg from the values of the AudioSpecificConfig.
** Returns 0, AAC_WALK_ERR_OBJECT_TYPE or AAC_WALK_ERR_SAMPLE_RATE. */
int aac_walk_config(AacWalkConfig *cfg, unsigned char object_type,
                    unsigned char sf_index, unsigned char frame_length_flag);

/* Set up cfg from an AudioSpecificConfig (ISO/IEC 14496-3 1.6.2.1), using
** the core coder's object type and sampling rate when SBR is signalled.
** Sets *object_type to the core object type, for messages. Returns 0,
** AAC_WALK_ERR_OBJECT_TYPE, AAC_WALK_ERR_SAMPLE_RATE or
** AAC_WALK_ERR_END_OF_DATA. */
int aac_walk_config_asc(AacWalkConfig *cfg, const unsigned char *asc,
                        unsigned long asc_size, unsigned char *object_type);

/* Walk one access unit (one MP4 sample) and append a GainFixup to gd's list
** for every channel stream with a non-zero global_gain, tagged with
** gd->sampleId. Also updates gd->min_gain and gd->max_gain, and sets
** gd->sbr if the access unit carries SBR (HE-AAC) data.
** Returns 0 or one of the AAC_WALK_ERR_ codes. On
** AAC_WALK_ERR_SCALEFACTOR the whole access unit is still walked. */
int aac_walk_frame(GainDataPtr gd, const AacWalkConfig *cfg,
                   const unsigned char *buffer, unsigned long buffer_size);

/* Walk one access unit again, in order, and apply a gain change of change
** 1.5 dB steps to it in place: every non-zero global_gain, and the SBR
** envelopes, which are re-encoded within their fill elements. The caller
** keeps change within the frame's limits; it must be even when the unit
** has 3 dB envelopes. Call aac_walk_reset_sbr() before the first unit.
** Returns 0, AAC_WALK_ERR_SBR if the SBR data could not be rewritten, or
** another AAC_WALK_ERR_ code. */
int aac_walk_rewrite(GainDataPtr gd, const AacWalkConfig *cfg,
                     unsigned char *buffer, unsigned long buffer_size, int change);

/* Forget the SBR state before walking the access units again. */
void aac_walk_reset_sbr(GainDataPtr gd);

/* Free the fixup lists and SBR state that aac_walk_frame built up. */
void aac_walk_free(GainDataPtr gd);

#ifdef __cplusplus
}
#endif

#endif
