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

/*
** AAC bitstream walker: finds every global_gain field of an access unit.
**
** References are to ISO/IEC 14496-3 subpart 4 (General Audio). The
** scalefactor band tables are the standard's tables 4.129 - 4.146, as
** found in faad2's specrec.c (GPL-2.0-or-later); the Huffman codebooks are
** in aac_huffman_tables.h.
*/

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "aac_walk.h"
#include "aac_huffman_tables.h"

/* syntax element ids, table 4.85 */
#define ID_SCE 0
#define ID_CPE 1
#define ID_CCE 2
#define ID_LFE 3
#define ID_DSE 4
#define ID_PCE 5
#define ID_FIL 6
#define ID_END 7

/* window sequences, table 4.86 */
#define ONLY_LONG_SEQUENCE   0
#define LONG_START_SEQUENCE  1
#define EIGHT_SHORT_SEQUENCE 2
#define LONG_STOP_SEQUENCE   3

/* codebooks */
#define ZERO_HCB       0
#define ESC_HCB        11
#define RESERVED_HCB   12
#define NOISE_HCB      13
#define INTENSITY_HCB2 14
#define INTENSITY_HCB  15

/* fill element extension types, table 4.121 */
#define EXT_SBR_DATA     13
#define EXT_SBR_DATA_CRC 14

#define AOT_MAIN 1
#define AOT_LC   2
#define AOT_LTP  4

#define MAX_CHANNELS        64
#define MAX_SYNTAX_ELEMENTS 48
#define MAX_SFB             51
#define MAX_WINDOW_GROUPS   8
#define MAX_LTP_SFB         40

/* ---------------------------------------------------------------------- */
/* scalefactor band tables                                                */

static const uint8_t num_swb_1024_window[12] =
{
    41, 41, 47, 49, 49, 51, 47, 47, 43, 43, 43, 40
};

static const uint8_t num_swb_960_window[12] =
{
    40, 40, 45, 49, 49, 49, 46, 46, 42, 42, 42, 40
};

static const uint8_t num_swb_128_window[12] =
{
    12, 12, 12, 14, 14, 14, 15, 15, 15, 15, 15, 15
};

static const uint8_t pred_sfb_max[12] =
{
    33, 33, 38, 40, 40, 40, 41, 41, 37, 37, 37, 34
};

static const uint16_t swb_offset_1024_96[] =
{
    0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56,
    64, 72, 80, 88, 96, 108, 120, 132, 144, 156, 172, 188, 212, 240,
    276, 320, 384, 448, 512, 576, 640, 704, 768, 832, 896, 960, 1024
};

static const uint16_t swb_offset_128_96[] =
{
    0, 4, 8, 12, 16, 20, 24, 32, 40, 48, 64, 92, 128
};

static const uint16_t swb_offset_1024_64[] =
{
    0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56,
    64, 72, 80, 88, 100, 112, 124, 140, 156, 172, 192, 216, 240, 268,
    304, 344, 384, 424, 464, 504, 544, 584, 624, 664, 704, 744, 784, 824,
    864, 904, 944, 984, 1024
};

static const uint16_t swb_offset_128_64[] =
{
    0, 4, 8, 12, 16, 20, 24, 32, 40, 48, 64, 92, 128
};

static const uint16_t swb_offset_1024_48[] =
{
    0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 48, 56, 64, 72,
    80, 88, 96, 108, 120, 132, 144, 160, 176, 196, 216, 240, 264, 292,
    320, 352, 384, 416, 448, 480, 512, 544, 576, 608, 640, 672, 704, 736,
    768, 800, 832, 864, 896, 928, 1024
};

static const uint16_t swb_offset_128_48[] =
{
    0, 4, 8, 12, 16, 20, 28, 36, 44, 56, 68, 80, 96, 112, 128
};

static const uint16_t swb_offset_1024_32[] =
{
    0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 48, 56, 64, 72,
    80, 88, 96, 108, 120, 132, 144, 160, 176, 196, 216, 240, 264, 292,
    320, 352, 384, 416, 448, 480, 512, 544, 576, 608, 640, 672, 704, 736,
    768, 800, 832, 864, 896, 928, 960, 992, 1024
};

static const uint16_t swb_offset_1024_24[] =
{
    0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 52, 60, 68,
    76, 84, 92, 100, 108, 116, 124, 136, 148, 160, 172, 188, 204, 220,
    240, 260, 284, 308, 336, 364, 396, 432, 468, 508, 552, 600, 652, 704,
    768, 832, 896, 960, 1024
};

static const uint16_t swb_offset_128_24[] =
{
    0, 4, 8, 12, 16, 20, 24, 28, 36, 44, 52, 64, 76, 92, 108, 128
};

static const uint16_t swb_offset_1024_16[] =
{
    0, 8, 16, 24, 32, 40, 48, 56, 64, 72, 80, 88, 100, 112, 124,
    136, 148, 160, 172, 184, 196, 212, 228, 244, 260, 280, 300, 320, 344,
    368, 396, 424, 456, 492, 532, 572, 616, 664, 716, 772, 832, 896, 960, 1024
};

static const uint16_t swb_offset_128_16[] =
{
    0, 4, 8, 12, 16, 20, 24, 28, 32, 40, 48, 60, 72, 88, 108, 128
};

static const uint16_t swb_offset_1024_8[] =
{
    0, 12, 24, 36, 48, 60, 72, 84, 96, 108, 120, 132, 144, 156, 172,
    188, 204, 220, 236, 252, 268, 288, 308, 328, 348, 372, 396, 420, 448,
    476, 508, 544, 580, 620, 664, 712, 764, 820, 880, 944, 1024
};

static const uint16_t swb_offset_128_8[] =
{
    0, 4, 8, 12, 16, 20, 24, 28, 36, 44, 52, 60, 72, 88, 108, 128
};

static const uint16_t *const swb_offset_1024_window[12] =
{
    swb_offset_1024_96,      /* 96000 */
    swb_offset_1024_96,      /* 88200 */
    swb_offset_1024_64,      /* 64000 */
    swb_offset_1024_48,      /* 48000 */
    swb_offset_1024_48,      /* 44100 */
    swb_offset_1024_32,      /* 32000 */
    swb_offset_1024_24,      /* 24000 */
    swb_offset_1024_24,      /* 22050 */
    swb_offset_1024_16,      /* 16000 */
    swb_offset_1024_16,      /* 12000 */
    swb_offset_1024_16,      /* 11025 */
    swb_offset_1024_8        /* 8000  */
};

static const uint16_t *const swb_offset_128_window[12] =
{
    swb_offset_128_96,       /* 96000 */
    swb_offset_128_96,       /* 88200 */
    swb_offset_128_64,       /* 64000 */
    swb_offset_128_48,       /* 48000 */
    swb_offset_128_48,       /* 44100 */
    swb_offset_128_48,       /* 32000 */
    swb_offset_128_24,       /* 24000 */
    swb_offset_128_24,       /* 22050 */
    swb_offset_128_16,       /* 16000 */
    swb_offset_128_16,       /* 12000 */
    swb_offset_128_16,       /* 11025 */
    swb_offset_128_8         /* 8000  */
};

/* ---------------------------------------------------------------------- */
/* bit reader                                                             */

typedef struct BitReader
{
    const unsigned char *buf;
    unsigned long size_bits;
    unsigned long pos;
    int overrun;
} BitReader;

static uint32_t get_bits(BitReader *br, int n)
{
    uint32_t value = 0;

    if (br->overrun || n > (long)(br->size_bits - br->pos))
    {
        br->overrun = 1;
        br->pos = br->size_bits;
        return 0;
    }
    while (n > 0)
    {
        unsigned int byte = br->buf[br->pos >> 3];
        int avail = 8 - (int)(br->pos & 7);
        int take = (n < avail) ? n : avail;

        value = (value << take) | ((byte >> (avail - take)) & ((1u << take) - 1));
        br->pos += take;
        n -= take;
    }
    return value;
}

static void skip_bits(BitReader *br, unsigned long n)
{
    if (br->overrun || n > br->size_bits - br->pos)
    {
        br->overrun = 1;
        br->pos = br->size_bits;
        return;
    }
    br->pos += n;
}

static void byte_align(BitReader *br)
{
    unsigned long rem = br->pos & 7;
    if (rem)
        skip_bits(br, 8 - rem);
}

/* ---------------------------------------------------------------------- */
/* Huffman decoding                                                       */

/* A decode tree per codebook. node[n][bit] is either the next node (> 0),
** a leaf holding symbol s as -(s + 1), or 0 for a code that doesn't exist.
** A code with N symbols has N - 1 internal nodes. */
typedef int16_t HuffNode[2];

static HuffNode sf_tree[121];
static HuffNode spec_tree[11][289];
static int trees_built = 0;

static void build_tree(HuffNode *tree, int symbols, const uint32_t *codes32,
                       const uint16_t *codes16, const uint8_t *bits)
{
    int used = 1;
    int s;

    memset(tree, 0, sizeof(HuffNode) * symbols);
    for (s = 0; s < symbols; s++)
    {
        uint32_t code = codes32 ? codes32[s] : codes16[s];
        int len = bits[s];
        int node = 0;
        int i;

        for (i = len - 1; i >= 0; i--)
        {
            int b = (code >> i) & 1;
            if (i == 0)
            {
                tree[node][b] = (int16_t)-(s + 1);
            } else {
                if (tree[node][b] <= 0)
                    tree[node][b] = (int16_t)used++;
                node = tree[node][b];
            }
        }
    }
}

static void build_trees(void)
{
    int cb;

    if (trees_built)
        return;
    build_tree(sf_tree, 121, aac_sf_codes, NULL, aac_sf_bits);
    for (cb = 0; cb < 11; cb++)
        build_tree(spec_tree[cb], aac_spec_sizes[cb], NULL, aac_spec_codes[cb], aac_spec_bits[cb]);
    trees_built = 1;
}

/* returns the symbol, or -1 for an invalid code or the end of the data */
static int huff_decode(BitReader *br, const HuffNode *tree)
{
    int node = 0;

    for (;;)
    {
        int16_t next = tree[node][get_bits(br, 1)];
        if (br->overrun || next == 0)
            return -1;
        if (next < 0)
            return -next - 1;
        node = next;
    }
}

/* ---------------------------------------------------------------------- */
/* channel streams                                                        */

typedef struct Ics
{
    uint8_t window_sequence;
    uint8_t max_sfb;
    uint8_t num_swb;
    uint8_t num_windows;
    uint8_t num_window_groups;
    uint8_t window_group_length[MAX_WINDOW_GROUPS];
    uint16_t sect_sfb_offset[MAX_WINDOW_GROUPS][MAX_SFB + 1];
    uint8_t num_sec[MAX_WINDOW_GROUPS];
    uint8_t sect_cb[MAX_WINDOW_GROUPS][MAX_SFB];
    uint8_t sect_start[MAX_WINDOW_GROUPS][MAX_SFB];
    uint8_t sect_end[MAX_WINDOW_GROUPS][MAX_SFB];
    uint8_t sfb_cb[MAX_WINDOW_GROUPS][MAX_SFB];
} Ics;

typedef struct Walk
{
    GainDataPtr gd;
    const AacWalkConfig *cfg;
    BitReader br;
    int sf_error;
} Walk;

/* 4.6.11 / 4.5.2.3.4: window grouping and band offsets */
static int window_grouping_info(const AacWalkConfig *cfg, Ics *ics, uint8_t scale_factor_grouping)
{
    uint8_t i, g;

    if (ics->window_sequence == EIGHT_SHORT_SEQUENCE)
    {
        const uint16_t *swb = swb_offset_128_window[cfg->sf_index];

        ics->num_windows = 8;
        ics->num_window_groups = 1;
        ics->window_group_length[0] = 1;
        ics->num_swb = num_swb_128_window[cfg->sf_index];
        if (ics->max_sfb > ics->num_swb)
            return AAC_WALK_ERR_SFB;

        for (i = 0; i < 7; i++)
        {
            if ((scale_factor_grouping & (1 << (6 - i))) == 0)
            {
                ics->num_window_groups++;
                ics->window_group_length[ics->num_window_groups - 1] = 1;
            } else {
                ics->window_group_length[ics->num_window_groups - 1]++;
            }
        }

        for (g = 0; g < ics->num_window_groups; g++)
        {
            uint16_t offset = 0;
            for (i = 0; i < ics->num_swb; i++)
            {
                uint16_t width;
                if (i + 1 == ics->num_swb)
                    width = (cfg->frame_length / 8) - swb[i];
                else
                    width = swb[i + 1] - swb[i];
                ics->sect_sfb_offset[g][i] = offset;
                offset += width * ics->window_group_length[g];
            }
            ics->sect_sfb_offset[g][ics->num_swb] = offset;
        }
    } else {
        const uint16_t *swb = swb_offset_1024_window[cfg->sf_index];

        ics->num_windows = 1;
        ics->num_window_groups = 1;
        ics->window_group_length[0] = 1;
        if (cfg->frame_length == 1024)
            ics->num_swb = num_swb_1024_window[cfg->sf_index];
        else
            ics->num_swb = num_swb_960_window[cfg->sf_index];
        if (ics->max_sfb > ics->num_swb)
            return AAC_WALK_ERR_SFB;

        for (i = 0; i < ics->num_swb; i++)
            ics->sect_sfb_offset[0][i] = swb[i];
        ics->sect_sfb_offset[0][ics->num_swb] = cfg->frame_length;
    }
    return 0;
}

/* 4.4.2.7 table 4.48: ltp_data() */
static int ltp_data(Walk *w, const Ics *ics)
{
    BitReader *br = &w->br;
    uint8_t sfb, last_band;
    uint16_t lag = (uint16_t)get_bits(br, 11);

    if (lag > (w->cfg->frame_length << 1))
        return AAC_WALK_ERR_LTP_LAG;
    get_bits(br, 3); /* ltp_coef */

    /* ltp_data is only present in long windows */
    last_band = (ics->max_sfb < MAX_LTP_SFB) ? ics->max_sfb : MAX_LTP_SFB;
    for (sfb = 0; sfb < last_band; sfb++)
        get_bits(br, 1); /* ltp_long_used */
    return 0;
}

/* table 4.6: ics_info() */
static int ics_info(Walk *w, Ics *ics, int common_window)
{
    BitReader *br = &w->br;
    uint8_t scale_factor_grouping = 0;
    int err;

    if (get_bits(br, 1) != 0) /* ics_reserved_bit */
        return AAC_WALK_ERR_SYNTAX;
    ics->window_sequence = (uint8_t)get_bits(br, 2);
    get_bits(br, 1); /* window_shape */

    if (ics->window_sequence == EIGHT_SHORT_SEQUENCE)
    {
        ics->max_sfb = (uint8_t)get_bits(br, 4);
        scale_factor_grouping = (uint8_t)get_bits(br, 7);
    } else {
        ics->max_sfb = (uint8_t)get_bits(br, 6);
    }

    if ((err = window_grouping_info(w->cfg, ics, scale_factor_grouping)) != 0)
        return err;

    if (ics->window_sequence != EIGHT_SHORT_SEQUENCE)
    {
        if (get_bits(br, 1)) /* predictor_data_present */
        {
            if (w->cfg->object_type == AOT_MAIN)
            {
                uint8_t sfb;
                uint8_t limit = pred_sfb_max[w->cfg->sf_index];
                if (ics->max_sfb < limit)
                    limit = ics->max_sfb;

                if (get_bits(br, 1)) /* predictor_reset */
                    get_bits(br, 5); /* predictor_reset_group_number */
                for (sfb = 0; sfb < limit; sfb++)
                    get_bits(br, 1); /* prediction_used */
            } else if (w->cfg->object_type == AOT_LTP) {
                if (get_bits(br, 1)) /* ltp_data_present */
                {
                    if ((err = ltp_data(w, ics)) != 0)
                        return err;
                }
                if (common_window)
                {
                    if (get_bits(br, 1)) /* ltp_data_present, second channel */
                    {
                        if ((err = ltp_data(w, ics)) != 0)
                            return err;
                    }
                }
            } else {
                /* AAC LC has no prediction */
                return AAC_WALK_ERR_SYNTAX;
            }
        }
    }
    return 0;
}

/* table 4.52: section_data() */
static int section_data(Walk *w, Ics *ics)
{
    BitReader *br = &w->br;
    uint8_t g;
    int sect_bits = (ics->window_sequence == EIGHT_SHORT_SEQUENCE) ? 3 : 5;
    uint32_t sect_esc_val = (1u << sect_bits) - 1;

    for (g = 0; g < ics->num_window_groups; g++)
    {
        unsigned int k = 0;
        unsigned int i = 0;

        while (k < ics->max_sfb)
        {
            unsigned int sect_len = 0;
            uint32_t sect_len_incr;
            uint8_t cb;
            unsigned int sfb;

            if (br->overrun)
                return AAC_WALK_ERR_END_OF_DATA;
            if (i >= MAX_SFB)
                return AAC_WALK_ERR_SECTION;

            cb = (uint8_t)get_bits(br, 4);
            if (cb == RESERVED_HCB)
                return AAC_WALK_ERR_SYNTAX;

            sect_len_incr = get_bits(br, sect_bits);
            while (sect_len_incr == sect_esc_val && !br->overrun)
            {
                sect_len += sect_len_incr;
                sect_len_incr = get_bits(br, sect_bits);
            }
            sect_len += sect_len_incr;

            /* the sections of a group must add up to max_sfb */
            if (k + sect_len > ics->max_sfb)
                return AAC_WALK_ERR_SYNTAX;

            ics->sect_cb[g][i] = cb;
            ics->sect_start[g][i] = (uint8_t)k;
            ics->sect_end[g][i] = (uint8_t)(k + sect_len);
            for (sfb = k; sfb < k + sect_len; sfb++)
                ics->sfb_cb[g][sfb] = cb;

            k += sect_len;
            i++;
        }
        ics->num_sec[g] = (uint8_t)i;
    }
    return 0;
}

/* table 4.53: scale_factor_data(); also records the range of the spectral
** scalefactors in gf, if any */
static int scale_factor_data(Walk *w, const Ics *ics, uint8_t global_gain, GainFixupPtr gf)
{
    BitReader *br = &w->br;
    uint8_t g, sfb;
    int noise_pcm_flag = 1;
    int scale_factor = global_gain;

    for (g = 0; g < ics->num_window_groups; g++)
    {
        for (sfb = 0; sfb < ics->max_sfb; sfb++)
        {
            int t;

            switch (ics->sfb_cb[g][sfb])
            {
            case ZERO_HCB:
                break;
            case INTENSITY_HCB:
            case INTENSITY_HCB2:
                /* intensity stereo position; doesn't move with global_gain */
                if (huff_decode(br, sf_tree) < 0)
                    return AAC_WALK_ERR_HUFFMAN;
                break;
            case NOISE_HCB:
                /* noise energy; doesn't move with global_gain either */
                if (noise_pcm_flag)
                {
                    noise_pcm_flag = 0;
                    get_bits(br, 9);
                } else if (huff_decode(br, sf_tree) < 0) {
                    return AAC_WALK_ERR_HUFFMAN;
                }
                break;
            default:
                t = huff_decode(br, sf_tree);
                if (t < 0)
                    return AAC_WALK_ERR_HUFFMAN;
                scale_factor += t - 60;
                if (scale_factor < 0 || scale_factor > 255)
                {
                    /* the decoder rejects this frame; keep walking so
                    ** that the rest of the access unit is still found */
                    w->sf_error = 1;
                } else if (gf) {
                    if (scale_factor < gf->sf_min)
                        gf->sf_min = (unsigned char)scale_factor;
                    if (scale_factor > gf->sf_max)
                        gf->sf_max = (unsigned char)scale_factor;
                }
                break;
            }
        }
    }
    return br->overrun ? AAC_WALK_ERR_END_OF_DATA : 0;
}

/* table 4.7: pulse_data() */
static int pulse_data(Walk *w, const Ics *ics)
{
    BitReader *br = &w->br;
    uint8_t i;
    uint8_t number_pulse = (uint8_t)get_bits(br, 2);
    uint8_t pulse_start_sfb = (uint8_t)get_bits(br, 6);

    if (pulse_start_sfb > ics->num_swb)
        return AAC_WALK_ERR_SFB;
    for (i = 0; i < number_pulse + 1; i++)
        get_bits(br, 5 + 4); /* pulse_offset, pulse_amp */
    return 0;
}

/* table 4.48: tns_data() */
static void tns_data(Walk *w, const Ics *ics)
{
    BitReader *br = &w->br;
    int is_short = (ics->window_sequence == EIGHT_SHORT_SEQUENCE);
    int n_filt_bits = is_short ? 1 : 2;
    int length_bits = is_short ? 4 : 6;
    int order_bits = is_short ? 3 : 5;
    uint8_t win;

    for (win = 0; win < ics->num_windows; win++)
    {
        uint8_t n_filt = (uint8_t)get_bits(br, n_filt_bits);
        int start_coef_bits = 3;
        uint8_t filt;

        if (n_filt)
            start_coef_bits = get_bits(br, 1) ? 4 : 3; /* coef_res */

        for (filt = 0; filt < n_filt; filt++)
        {
            uint8_t order;

            get_bits(br, length_bits);
            order = (uint8_t)get_bits(br, order_bits);
            if (order)
            {
                int coef_bits;
                get_bits(br, 1); /* direction */
                coef_bits = start_coef_bits - (int)get_bits(br, 1); /* coef_compress */
                skip_bits(br, (unsigned long)order * coef_bits);
            }
        }
    }
}

/* escape sequence of codebook 11, 4.6.3.3 */
static int skip_escape(BitReader *br)
{
    int i;

    for (i = 4; i < 16; i++)
    {
        if (get_bits(br, 1) == 0)
            break;
    }
    if (i >= 16)
        return AAC_WALK_ERR_HUFFMAN;
    get_bits(br, i);
    return 0;
}

/* one codeword of spectral data, with its sign and escape bits */
static int spectral_codeword(BitReader *br, uint8_t cb)
{
    int sym = huff_decode(br, spec_tree[cb - 1]);
    int v[4];
    int i, n;

    if (sym < 0)
        return AAC_WALK_ERR_HUFFMAN;

    switch (cb)
    {
    case 1: case 2:
    case 5: case 6:
        /* signed codebooks: no sign bits */
        return 0;
    case 3: case 4:
        /* unsigned quadruples, values 0..2 */
        v[0] = sym / 27;
        v[1] = (sym / 9) % 3;
        v[2] = (sym / 3) % 3;
        v[3] = sym % 3;
        n = 4;
        break;
    case 7: case 8:
        v[0] = sym / 8;
        v[1] = sym % 8;
        n = 2;
        break;
    case 9: case 10:
        v[0] = sym / 13;
        v[1] = sym % 13;
        n = 2;
        break;
    default: /* ESC_HCB */
        v[0] = sym / 17;
        v[1] = sym % 17;
        n = 2;
        break;
    }

    for (i = 0; i < n; i++)
    {
        if (v[i])
            get_bits(br, 1); /* sign */
    }
    if (cb == ESC_HCB)
    {
        for (i = 0; i < 2; i++)
        {
            if (v[i] == 16)
            {
                int err = skip_escape(br);
                if (err)
                    return err;
            }
        }
    }
    return 0;
}

/* table 4.56: spectral_data() */
static int spectral_data(Walk *w, const Ics *ics)
{
    BitReader *br = &w->br;
    uint8_t g, i;

    for (g = 0; g < ics->num_window_groups; g++)
    {
        for (i = 0; i < ics->num_sec[g]; i++)
        {
            uint8_t cb = ics->sect_cb[g][i];
            unsigned int inc, k, end;

            if (cb == ZERO_HCB || cb >= NOISE_HCB)
                continue;

            inc = (cb >= 5) ? 2 : 4;
            end = ics->sect_sfb_offset[g][ics->sect_end[g][i]];
            for (k = ics->sect_sfb_offset[g][ics->sect_start[g][i]]; k < end; k += inc)
            {
                int err = spectral_codeword(br, cb);
                if (err)
                    return err;
                if (br->overrun)
                    return AAC_WALK_ERR_END_OF_DATA;
            }
        }
    }
    return 0;
}

static GainFixupPtr add_gain_fixup(Walk *w, unsigned long pos, uint8_t global_gain, uint8_t channel)
{
    GainDataPtr gd = w->gd;
    GainFixupPtr gf = (GainFixupPtr)malloc(sizeof(GainFixup));

    if (!gf)
        return NULL;

    if (global_gain < gd->min_gain)
        gd->min_gain = global_gain;
    if (global_gain > gd->max_gain)
        gd->max_gain = global_gain;

    /* ModifySampleByte takes the byte holding the first bit, and how many
    ** of the 8 bits are in that byte when they don't start on a boundary */
    gf->sample_offset = pos >> 3;
    gf->bit_offset = (unsigned char)((8 - (pos & 7)) & 7);
    gf->sampleId = gd->sampleId;
    gf->orig_gain = global_gain;
    gf->sf_min = gf->sf_max = global_gain;
    gf->channel = channel;
    gf->next = NULL;
    if (!gd->GainHead)
        gd->GainHead = gd->GainTail = gf;
    else
        gd->GainTail = gd->GainTail->next = gf;
    return gf;
}

/* table 4.50: individual_channel_stream() */
static int individual_channel_stream(Walk *w, Ics *ics, int common_window, uint8_t channel)
{
    BitReader *br = &w->br;
    unsigned long gain_pos = br->pos;
    uint8_t global_gain = (uint8_t)get_bits(br, 8);
    GainFixupPtr gf = NULL;
    int err;

    if (!common_window)
    {
        if ((err = ics_info(w, ics, 0)) != 0)
            return err;
    }
    if ((err = section_data(w, ics)) != 0)
        return err;
    if (br->overrun)
        return AAC_WALK_ERR_END_OF_DATA;

    /* global_gain 0 means silence; such a channel is never adjusted */
    if (global_gain)
    {
        gf = add_gain_fixup(w, gain_pos, global_gain, channel);
        if (!gf)
            return ERR_NO_MEM;
    }

    if ((err = scale_factor_data(w, ics, global_gain, gf)) != 0)
        return err;

    if (get_bits(br, 1)) /* pulse_data_present */
    {
        if (ics->window_sequence == EIGHT_SHORT_SEQUENCE)
            return 2; /* pulse coding is not allowed in short blocks */
        if ((err = pulse_data(w, ics)) != 0)
            return err;
    }
    if (get_bits(br, 1)) /* tns_data_present */
        tns_data(w, ics);
    if (get_bits(br, 1)) /* gain_control_data_present: SSR only */
        return AAC_WALK_ERR_GAIN_CONTROL;

    if ((err = spectral_data(w, ics)) != 0)
        return err;

    return br->overrun ? AAC_WALK_ERR_END_OF_DATA : 0;
}

/* table 4.4: single_channel_element(), also lfe_channel_element() */
static int single_channel_element(Walk *w, uint8_t channel)
{
    Ics ics;

    get_bits(&w->br, 4); /* element_instance_tag */
    return individual_channel_stream(w, &ics, 0, channel);
}

/* table 4.5: channel_pair_element() */
static int channel_pair_element(Walk *w, uint8_t channel)
{
    BitReader *br = &w->br;
    Ics ics1, ics2;
    int common_window;
    int err;

    get_bits(br, 4); /* element_instance_tag */
    common_window = (int)get_bits(br, 1);
    if (common_window)
    {
        uint8_t ms_mask_present;

        if ((err = ics_info(w, &ics1, 1)) != 0)
            return err;
        ms_mask_present = (uint8_t)get_bits(br, 2);
        if (ms_mask_present == 3)
            return AAC_WALK_ERR_SYNTAX;
        if (ms_mask_present == 1)
            skip_bits(br, (unsigned long)ics1.num_window_groups * ics1.max_sfb);
        memcpy(&ics2, &ics1, sizeof(Ics));
    }

    /* Both channel streams are tagged with the element's first channel, as
    ** aacgain always has. With M/S or intensity stereo the two streams are
    ** not left and right, so adjusting them separately would change the
    ** stereo image rather than one channel's level. */
    if ((err = individual_channel_stream(w, &ics1, common_window, channel)) != 0)
        return err;
    return individual_channel_stream(w, &ics2, common_window, channel);
}

/* table 4.15: data_stream_element() */
static void data_stream_element(BitReader *br)
{
    unsigned long count;
    int byte_aligned;

    get_bits(br, 4); /* element_instance_tag */
    byte_aligned = (int)get_bits(br, 1);
    count = get_bits(br, 8);
    if (count == 255)
        count += get_bits(br, 8);
    if (byte_aligned)
        byte_align(br);
    skip_bits(br, count * 8);
}

/* table 4.2: program_config_element() */
static void program_config_element(BitReader *br)
{
    uint32_t front, side, back, lfe, assoc, cc;

    get_bits(br, 4 + 2 + 4); /* element_instance_tag, object_type, sampling_frequency_index */
    front = get_bits(br, 4);
    side = get_bits(br, 4);
    back = get_bits(br, 4);
    lfe = get_bits(br, 2);
    assoc = get_bits(br, 3);
    cc = get_bits(br, 4);
    if (get_bits(br, 1)) /* mono_mixdown_present */
        get_bits(br, 4);
    if (get_bits(br, 1)) /* stereo_mixdown_present */
        get_bits(br, 4);
    if (get_bits(br, 1)) /* matrix_mixdown_idx_present */
        get_bits(br, 2 + 1);
    skip_bits(br, (front + side + back) * 5 + lfe * 4 + assoc * 4 + cc * 5);
    byte_align(br);
    skip_bits(br, get_bits(br, 8) * 8); /* comment_field_bytes */
}

/* table 4.11: fill_element() */
static int fill_element(Walk *w)
{
    BitReader *br = &w->br;
    unsigned long count = get_bits(br, 4);

    if (count == 15)
        count = 14 + get_bits(br, 8); /* 15 + esc_count - 1 */
    if (count > 0)
    {
        BitReader peek = *br;
        uint32_t extension_type = get_bits(&peek, 4);
        if (extension_type == EXT_SBR_DATA || extension_type == EXT_SBR_DATA_CRC)
            w->gd->sbr = 1;
        skip_bits(br, count * 8);
    }
    return 0;
}

int aac_walk_config(AacWalkConfig *cfg, unsigned char object_type,
                    unsigned char sf_index, unsigned char frame_length_flag)
{
    if (object_type != AOT_MAIN && object_type != AOT_LC && object_type != AOT_LTP)
        return AAC_WALK_ERR_OBJECT_TYPE;
    if (sf_index >= 12)
        return AAC_WALK_ERR_SAMPLE_RATE;
    cfg->object_type = object_type;
    cfg->sf_index = sf_index;
    cfg->frame_length = frame_length_flag ? 960 : 1024;
    build_trees();
    return 0;
}

static uint32_t asc_object_type(BitReader *br)
{
    uint32_t aot = get_bits(br, 5);
    if (aot == 31)
        aot = 32 + get_bits(br, 6);
    return aot;
}

static uint32_t asc_sf_index(BitReader *br)
{
    static const uint32_t rates[12] =
    {
        96000, 88200, 64000, 48000, 44100, 32000,
        24000, 22050, 16000, 12000, 11025, 8000
    };
    uint32_t index = get_bits(br, 4);

    if (index == 15)
    {
        /* explicit frequency: accept it only if it is a standard one */
        uint32_t rate = get_bits(br, 24);
        for (index = 0; index < 12; index++)
        {
            if (rates[index] == rate)
                break;
        }
        if (index == 12)
            index = 15;
    }
    return index;
}

int aac_walk_config_asc(AacWalkConfig *cfg, const unsigned char *asc,
                        unsigned long asc_size, unsigned char *object_type)
{
    BitReader br;
    uint32_t aot, sf_index, frame_length_flag;

    br.buf = asc;
    br.size_bits = asc_size * 8;
    br.pos = 0;
    br.overrun = 0;

    aot = asc_object_type(&br);
    sf_index = asc_sf_index(&br);
    get_bits(&br, 4); /* channelConfiguration */
    if (aot == 5 || aot == 29)
    {
        /* explicit hierarchical SBR signalling: the extension's sampling
        ** rate, then the core coder's object type */
        asc_sf_index(&br);
        aot = asc_object_type(&br);
    }
    frame_length_flag = get_bits(&br, 1); /* GASpecificConfig */
    if (br.overrun)
        return AAC_WALK_ERR_END_OF_DATA;

    *object_type = (unsigned char)aot;
    if (aot > 255)
        return AAC_WALK_ERR_OBJECT_TYPE;
    return aac_walk_config(cfg, (unsigned char)aot, (unsigned char)sf_index,
                           (unsigned char)frame_length_flag);
}

/* table 4.3: raw_data_block() */
int aac_walk_frame(GainDataPtr gd, const AacWalkConfig *cfg,
                   const unsigned char *buffer, unsigned long buffer_size)
{
    Walk w;
    BitReader *br = &w.br;
    unsigned int channels = 0;
    unsigned int channel_elements = 0;
    unsigned int elements = 0;
    uint32_t id;
    int err = 0;

    w.gd = gd;
    w.cfg = cfg;
    w.sf_error = 0;
    br->buf = buffer;
    br->size_bits = buffer_size * 8;
    br->pos = 0;
    br->overrun = 0;

    while ((id = get_bits(br, 3)) != ID_END)
    {
        if (br->overrun)
            return AAC_WALK_ERR_END_OF_DATA;

        switch (id)
        {
        case ID_SCE:
        case ID_LFE:
            if (channels + 1 > MAX_CHANNELS)
                return AAC_WALK_ERR_ELEMENTS;
            if (channel_elements + 1 > MAX_SYNTAX_ELEMENTS)
                return AAC_WALK_ERR_ELEMENTS + 1;
            err = single_channel_element(&w, (uint8_t)channels);
            channels += 1;
            channel_elements++;
            break;
        case ID_CPE:
            if (channels + 2 > MAX_CHANNELS)
                return AAC_WALK_ERR_ELEMENTS;
            if (channel_elements + 1 > MAX_SYNTAX_ELEMENTS)
                return AAC_WALK_ERR_ELEMENTS + 1;
            err = channel_pair_element(&w, (uint8_t)channels);
            channels += 2;
            channel_elements++;
            break;
        case ID_CCE:
            return AAC_WALK_ERR_CCE;
        case ID_DSE:
            data_stream_element(br);
            break;
        case ID_PCE:
            if (elements != 0)
                return AAC_WALK_ERR_PCE;
            program_config_element(br);
            break;
        case ID_FIL:
            err = fill_element(&w);
            break;
        }
        if (err)
            return err;
        if (br->overrun)
            return AAC_WALK_ERR_END_OF_DATA;
        elements++;
    }

    return w.sf_error ? AAC_WALK_ERR_SCALEFACTOR : 0;
}
