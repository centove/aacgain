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

static void put_bits(uint8_t *buf, unsigned long pos, uint32_t value, int n)
{
    while (n > 0)
    {
        unsigned long byte = pos >> 3;
        int bit = 7 - (int)(pos & 7);
        uint8_t mask = (uint8_t)(1u << bit);
        if ((value >> (n - 1)) & 1)
            buf[byte] |= mask;
        else
            buf[byte] &= (uint8_t)~mask;
        pos++;
        n--;
    }
}

static int get_bit_at(const uint8_t *buf, unsigned long pos)
{
    return (buf[pos >> 3] >> (7 - (pos & 7))) & 1;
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
    int last_element_id;          /* the channel element an SBR fill element belongs to */
    unsigned int last_element;
    struct SbrFrameResult *sbr;
    int rewrite;                  /* apply change to the access unit */
    int change;                   /* in 1.5 dB steps */
    unsigned char *out;           /* the access unit, when rewriting */
    int squeeze;                  /* energies may move this many steps to save bits */
    int relax;                    /* move the high band this many steps less */
    int joint;                    /* a channel pair is coded jointly (M/S or intensity) */
} Walk;

static uint32_t aac_walk_sample_rate(const AacWalkConfig *cfg)
{
    static const uint32_t rates[12] =
    {
        96000, 88200, 64000, 48000, 44100, 32000,
        24000, 22050, 16000, 12000, 11025, 8000
    };
    return rates[cfg->sf_index];
}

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
    gf->joint = 0;
    gf->next = NULL;
    if (!gd->GainHead)
        gd->GainHead = gd->GainTail = gf;
    else
        gd->GainTail = gd->GainTail->next = gf;
    return gf;
}

/* table 4.50: individual_channel_stream() */
static int individual_channel_stream(Walk *w, Ics *ics, int common_window, uint8_t channel,
                                     GainFixupPtr *fixup)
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
    if (global_gain && w->rewrite)
        put_bits(w->out, gain_pos, (uint32_t)(global_gain + w->change), 8);
    else if (global_gain)
    {
        gf = add_gain_fixup(w, gain_pos, global_gain, channel);
        if (!gf)
            return ERR_NO_MEM;
    }
    if (fixup)
        *fixup = gf;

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
    return individual_channel_stream(w, &ics, 0, channel, NULL);
}

/* Whether the two channel streams of a pair are coded jointly in any band:
** with M/S stereo they carry the sum and difference of the channels, and
** an intensity stereo band of the second channel is the first channel's
** band scaled by a position that doesn't move with global_gain. Either way,
** the two global_gains don't set the levels of the left and right channels
** on their own, and changing one but not the other changes the stereo
** image. Bands where both streams are zero, and noise (PNS) bands, whose
** energy each channel carries itself, are not joint. */
static int pair_is_joint(const Ics *ics1, const Ics *ics2, uint8_t ms_mask_present,
                         uint8_t ms_used[MAX_WINDOW_GROUPS][MAX_SFB])
{
    uint8_t g, sfb;

    for (g = 0; g < ics1->num_window_groups; g++)
    {
        for (sfb = 0; sfb < ics1->max_sfb; sfb++)
        {
            uint8_t cb1 = ics1->sfb_cb[g][sfb];
            uint8_t cb2 = ics2->sfb_cb[g][sfb];

            if (cb2 == INTENSITY_HCB || cb2 == INTENSITY_HCB2)
            {
                /* the band is a copy of the first channel's */
                if (cb1 != ZERO_HCB)
                    return 1;
                continue;
            }
            if (cb1 == NOISE_HCB || cb2 == NOISE_HCB)
                continue;
            if (cb1 == ZERO_HCB && cb2 == ZERO_HCB)
                continue;
            if (ms_mask_present == 2 || (ms_mask_present == 1 && ms_used[g][sfb]))
                return 1;
        }
    }
    return 0;
}

/* table 4.5: channel_pair_element() */
static int channel_pair_element(Walk *w, uint8_t channel)
{
    BitReader *br = &w->br;
    Ics ics1, ics2;
    GainFixupPtr gf1 = NULL, gf2 = NULL;
    uint8_t ms_used[MAX_WINDOW_GROUPS][MAX_SFB];
    uint8_t ms_mask_present = 0;
    int common_window;
    int err;

    get_bits(br, 4); /* element_instance_tag */
    common_window = (int)get_bits(br, 1);
    if (common_window)
    {
        if ((err = ics_info(w, &ics1, 1)) != 0)
            return err;
        ms_mask_present = (uint8_t)get_bits(br, 2);
        if (ms_mask_present == 3)
            return AAC_WALK_ERR_SYNTAX;
        if (ms_mask_present == 1)
        {
            uint8_t g, sfb;

            for (g = 0; g < ics1.num_window_groups; g++)
                for (sfb = 0; sfb < ics1.max_sfb; sfb++)
                    ms_used[g][sfb] = (uint8_t)get_bits(br, 1);
        }
        memcpy(&ics2, &ics1, sizeof(Ics));
    }

    if ((err = individual_channel_stream(w, &ics1, common_window, channel, &gf1)) != 0)
        return err;
    if ((err = individual_channel_stream(w, &ics2, common_window, (uint8_t)(channel + 1), &gf2)) != 0)
        return err;

    /* intensity stereo and M/S need a common window */
    if (common_window && pair_is_joint(&ics1, &ics2, ms_mask_present, ms_used))
    {
        w->joint = 1;
        /* keep the pair's levels together when a change is clamped */
        if (gf1 && gf2)
            gf1->joint = 1;
    }
    return 0;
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

/* ---------------------------------------------------------------------- */
/* SBR (ISO/IEC 14496-3 4.4.2.8, 4.5.2.8 and 4.6.18)                      */
/*                                                                        */
/* SBR rebuilds the high band from envelope energies that are absolute    */
/* levels, so a gain change must move them by as much as global_gain.     */
/* Energies cannot go below 0 (FDK AAC conceals such frames, faad2 clips  */
/* them), and most frames have bands at 0, so rather than shifting the    */
/* coded values the walker re-encodes each envelope from the target       */
/* energies max(0, E + change), choosing time or frequency deltas,        */
/* whichever is shorter. The new SBR data must fit in the fill element's  */
/* bytes, so every access unit keeps its size.                            */
/*                                                                        */
/* The frequency band tables follow faad2's sbr_fbt.c (float version) and */
/* the Huffman tables are faad2's, both GPL-2.0-or-later.                 */

#include <math.h>
#include "aac_sbr_tables.h"

#define SBR_FIXFIX 0
#define SBR_FIXVAR 1
#define SBR_VARFIX 2
#define SBR_VARVAR 3

#define SBR_LO_RES 0
#define SBR_HI_RES 1

#define SBR_MAX_ENV  5
#define SBR_MAX_BAND 64

/* largest envelope energy a decoder accepts, at amp_res 1 (3 dB steps);
** twice this at amp_res 0. FDK AAC conceals frames that exceed it. */
#define SBR_MAX_ENERGY 35

typedef const int8_t (*SbrHuff)[2];

typedef struct SbrChannelState
{
    int16_t E_prev[SBR_MAX_BAND];  /* energies of the last envelope, as coded */
    int16_t T_prev[SBR_MAX_BAND];  /* the same after the gain change (rewriting) */
    uint8_t f_prev;
    uint8_t have_prev;
} SbrChannelState;

typedef struct SbrElementState
{
    uint8_t header_seen;
    uint8_t tables_ok;
    uint8_t amp_res;
    uint8_t start_freq, stop_freq, xover_band;
    uint8_t freq_scale, alter_scale, noise_bands;
    uint8_t N_high, N_low, N_Q;
    uint8_t n[2];
    uint8_t f_table_res[2][SBR_MAX_BAND + 1];
    SbrChannelState ch[2];
} SbrElementState;

struct AacSbrState
{
    SbrElementState el[MAX_SYNTAX_ELEMENTS];
};

typedef struct SbrGrid
{
    uint8_t frame_class;
    uint8_t L_E, L_Q;
    uint8_t f[SBR_MAX_ENV];
    uint8_t df_env[SBR_MAX_ENV];
    uint8_t df_noise[2];
    unsigned long df_pos;   /* position of the first bs_df_env bit */
} SbrGrid;

/* a replacement of bits in the fill element, while rewriting */
typedef struct SbrEdit
{
    unsigned long pos, len;      /* the bits replaced */
    unsigned long new_pos, new_len; /* the new bits, in Walk.sbr_bits */
} SbrEdit;

#define SBR_MAX_EDITS 16
#define SBR_BITS_BYTES 4096

/* per access unit results */
typedef struct SbrFrameResult
{
    int present;   /* SBR data was found and parsed */
    int bad;       /* SBR data that could not be parsed, or rewritten */
    int coarse;    /* has amp_res 1 (3 dB) envelopes */
    int n_edits;
    SbrEdit edits[SBR_MAX_EDITS];
    /* where padding can go, to make the rewritten data as long as the
    ** fill element: FDK AAC rejects SBR data that leaves 8 bits or more */
    unsigned long extra_pos;     /* bs_data_extra */
    int extra_set, extra_bits;   /* its value, and the bs_reserved bits it adds */
    unsigned long ext_pos;       /* bs_extended_data */
    int ext_set;
    unsigned long ext_cnt_pos, ext_cnt_len, ext_cnt, ext_end;
    unsigned long bits_len;
    uint8_t bits[SBR_BITS_BYTES];
} SbrFrameResult;

static uint8_t sbr_sr_index(uint32_t samplerate)
{
    if (92017 <= samplerate) return 0;
    if (75132 <= samplerate) return 1;
    if (55426 <= samplerate) return 2;
    if (46009 <= samplerate) return 3;
    if (37566 <= samplerate) return 4;
    if (27713 <= samplerate) return 5;
    if (23004 <= samplerate) return 6;
    if (18783 <= samplerate) return 7;
    if (13856 <= samplerate) return 8;
    if (11502 <= samplerate) return 9;
    if (9391 <= samplerate) return 10;
    return 11;
}

/* k0, 4.6.18.3.2 */
static uint8_t sbr_start_channel(uint8_t start_freq, uint32_t sample_rate)
{
    static const uint8_t startMinTable[12] = { 7, 7, 10, 11, 12, 16, 16,
        17, 24, 32, 35, 48 };
    static const uint8_t offsetIndexTable[12] = { 5, 5, 4, 4, 4, 3, 2, 1, 0,
        6, 6, 6 };
    static const int8_t offset[7][16] = {
        { -8, -7, -6, -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7 },
        { -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 11, 13 },
        { -5, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 11, 13, 16 },
        { -6, -4, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 11, 13, 16 },
        { -4, -2, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 11, 13, 16, 20 },
        { -2, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 11, 13, 16, 20, 24 },
        { 0, 1, 2, 3, 4, 5, 6, 7, 9, 11, 13, 16, 20, 24, 28, 33 }
    };
    uint8_t sr = sbr_sr_index(sample_rate);

    /* bs_samplerate_mode is always 1 outside DRM */
    return (uint8_t)(startMinTable[sr] + offset[offsetIndexTable[sr]][start_freq]);
}

/* k2 */
static uint8_t sbr_stop_channel(uint8_t stop_freq, uint32_t sample_rate, uint8_t k0)
{
    static const uint8_t stopMinTable[12] = { 13, 15, 20, 21, 23,
        32, 32, 35, 48, 64, 70, 96 };
    static const int8_t offset[12][14] = {
        { 0, 2, 4, 6, 8, 11, 14, 18, 22, 26, 31, 37, 44, 51 },
        { 0, 2, 4, 6, 8, 11, 14, 18, 22, 26, 31, 36, 42, 49 },
        { 0, 2, 4, 6, 8, 11, 14, 17, 21, 25, 29, 34, 39, 44 },
        { 0, 2, 4, 6, 8, 11, 14, 17, 20, 24, 28, 33, 38, 43 },
        { 0, 2, 4, 6, 8, 11, 14, 17, 20, 24, 28, 32, 36, 41 },
        { 0, 2, 4, 6, 8, 10, 12, 14, 17, 20, 23, 26, 29, 32 },
        { 0, 2, 4, 6, 8, 10, 12, 14, 17, 20, 23, 26, 29, 32 },
        { 0, 1, 3, 5, 7, 9, 11, 13, 15, 17, 20, 23, 26, 29 },
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 16 },
        { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 0, -1, -2, -3, -4, -5, -6, -6, -6, -6, -6, -6, -6, -6 },
        { 0, -3, -6, -9, -12, -15, -18, -20, -22, -24, -26, -28, -30, -32 }
    };
    int k2;

    if (stop_freq == 15)
        k2 = k0 * 3;
    else if (stop_freq == 14)
        k2 = k0 * 2;
    else
    {
        uint8_t sr = sbr_sr_index(sample_rate);
        k2 = stopMinTable[sr] + offset[sr][stop_freq];
    }
    return (uint8_t)(k2 < 64 ? k2 : 64);
}

static int int_cmp(const void *a, const void *b)
{
    return *(const int32_t *)a - *(const int32_t *)b;
}

/* master frequency band table, bs_freq_scale = 0. Returns the number of
** bands, or 0 on error. */
static int sbr_master_fs0(uint8_t *f_master, uint8_t k0, uint8_t k2, uint8_t alter_scale)
{
    int32_t vDk[64] = {0};
    int dk = alter_scale ? 2 : 1;
    int nrBands, k2Diff, k;

    if (k2 <= k0)
        return 0;
    if (alter_scale)
        nrBands = ((k2 - k0 + 2) >> 2) << 1;
    else
        nrBands = ((k2 - k0) >> 1) << 1;
    if (nrBands > 63)
        nrBands = 63;
    if (nrBands <= 0)
        return 0;

    k2Diff = k2 - (k0 + nrBands * dk);
    for (k = 0; k < nrBands; k++)
        vDk[k] = dk;
    if (k2Diff)
    {
        int incr = (k2Diff > 0) ? -1 : 1;
        k = (k2Diff > 0) ? (nrBands - 1) : 0;
        while (k2Diff != 0)
        {
            if (k < 0 || k >= nrBands)
                return 0;
            vDk[k] -= incr;
            k += incr;
            k2Diff += incr;
        }
    }

    f_master[0] = k0;
    for (k = 1; k <= nrBands; k++)
        f_master[k] = (uint8_t)(f_master[k - 1] + vDk[k - 1]);
    return nrBands;
}

static int32_t sbr_find_bands(int warp, uint8_t bands, uint8_t a0, uint8_t a1)
{
    double div = log(2.0);
    if (warp)
        div *= 1.3;
    return (int32_t)(bands * log((float)a1 / (float)a0) / div + 0.5);
}

static double sbr_initial_power(uint8_t bands, uint8_t a0, uint8_t a1)
{
    return pow((double)a1 / (double)a0, 1.0 / (double)bands);
}

/* master frequency band table, bs_freq_scale > 0 */
static int sbr_master(uint8_t *f_master, uint8_t k0, uint8_t k2,
                      uint8_t freq_scale, uint8_t alter_scale)
{
    static const uint8_t temp1[] = { 6, 5, 4 };
    int32_t vDk0[64] = {0}, vDk1[64] = {0};
    int32_t vk0[64] = {0}, vk1[64] = {0};
    uint8_t bands, k1;
    int twoRegions, nrBand0, nrBand1, k;
    double q, qk;
    int32_t A_1;

    (void)alter_scale;
    if (k2 <= k0)
        return 0;
    bands = temp1[freq_scale - 1];

    if ((float)k2 / (float)k0 > 2.2449)
    {
        twoRegions = 1;
        k1 = (uint8_t)(k0 << 1);
    }
    else
    {
        twoRegions = 0;
        k1 = k2;
    }

    nrBand0 = 2 * sbr_find_bands(0, bands, k0, k1);
    if (nrBand0 > 63)
        nrBand0 = 63;
    if (nrBand0 <= 0)
        return 0;

    q = sbr_initial_power((uint8_t)nrBand0, k0, k1);
    qk = k0;
    A_1 = (int32_t)(qk + .5);
    for (k = 0; k <= nrBand0; k++)
    {
        int32_t A_0 = A_1;
        qk *= q;
        A_1 = (int32_t)(qk + 0.5);
        vDk0[k] = A_1 - A_0;
    }
    qsort(vDk0, nrBand0, sizeof(vDk0[0]), int_cmp);

    vk0[0] = k0;
    for (k = 1; k <= nrBand0; k++)
    {
        vk0[k] = vk0[k - 1] + vDk0[k - 1];
        if (vDk0[k - 1] == 0)
            return 0;
    }

    if (!twoRegions)
    {
        for (k = 0; k <= nrBand0; k++)
            f_master[k] = (uint8_t)vk0[k];
        return nrBand0;
    }

    nrBand1 = 2 * sbr_find_bands(1, bands, k1, k2);
    if (nrBand1 > 63)
        nrBand1 = 63;
    if (nrBand1 <= 0)
        return 0;

    q = sbr_initial_power((uint8_t)nrBand1, k1, k2);
    qk = k1;
    A_1 = (int32_t)(qk + .5);
    for (k = 0; k <= nrBand1 - 1; k++)
    {
        int32_t A_0 = A_1;
        qk *= q;
        A_1 = (int32_t)(qk + 0.5);
        vDk1[k] = A_1 - A_0;
    }

    if (vDk1[0] < vDk0[nrBand0 - 1])
    {
        int32_t change;
        qsort(vDk1, nrBand1 + 1, sizeof(vDk1[0]), int_cmp);
        change = vDk0[nrBand0 - 1] - vDk1[0];
        vDk1[0] = vDk0[nrBand0 - 1];
        vDk1[nrBand1 - 1] = vDk1[nrBand1 - 1] - change;
    }
    qsort(vDk1, nrBand1, sizeof(vDk1[0]), int_cmp);

    vk1[0] = k1;
    for (k = 1; k <= nrBand1; k++)
    {
        vk1[k] = vk1[k - 1] + vDk1[k - 1];
        if (vDk1[k - 1] == 0)
            return 0;
    }

    if (nrBand0 + nrBand1 > 64)
        return 0;
    for (k = 0; k <= nrBand0; k++)
        f_master[k] = (uint8_t)vk0[k];
    for (k = nrBand0 + 1; k <= nrBand0 + nrBand1; k++)
        f_master[k] = (uint8_t)vk1[k - nrBand0];
    return nrBand0 + nrBand1;
}

/* derive N_high, N_low, N_Q and the envelope band tables from the header.
** Returns 0, or 1 if the header gives no valid tables. */
static int sbr_calc_tables(SbrElementState *s, uint32_t sample_rate)
{
    uint8_t f_master[SBR_MAX_BAND + 1];
    uint8_t k0, k2, kx, M;
    int N_master, k, minus;

    k0 = sbr_start_channel(s->start_freq, sample_rate);
    k2 = sbr_stop_channel(s->stop_freq, sample_rate, k0);

    if (sample_rate >= 48000)
    {
        if (k2 - k0 > 32)
            return 1;
    }
    else if (sample_rate <= 32000)
    {
        if (k2 - k0 > 48)
            return 1;
    }
    else if (k2 - k0 > 45)
        return 1;

    if (s->freq_scale == 0)
        N_master = sbr_master_fs0(f_master, k0, k2, s->alter_scale);
    else
        N_master = sbr_master(f_master, k0, k2, s->freq_scale, s->alter_scale);
    if (N_master <= 0 || N_master <= s->xover_band)
        return 1;

    s->N_high = (uint8_t)(N_master - s->xover_band);
    s->N_low = (uint8_t)((s->N_high >> 1) + (s->N_high & 1));
    s->n[SBR_LO_RES] = s->N_low;
    s->n[SBR_HI_RES] = s->N_high;

    for (k = 0; k <= s->N_high; k++)
        s->f_table_res[SBR_HI_RES][k] = f_master[k + s->xover_band];

    kx = s->f_table_res[SBR_HI_RES][0];
    M = (uint8_t)(s->f_table_res[SBR_HI_RES][s->N_high] - kx);
    if (M > 49 || kx > 32 || kx + M > 64)
        return 1;

    minus = (s->N_high & 1) ? 1 : 0;
    for (k = 0; k <= s->N_low; k++)
        s->f_table_res[SBR_LO_RES][k] = s->f_table_res[SBR_HI_RES][k ? 2 * k - minus : 0];

    if (s->noise_bands == 0)
        s->N_Q = 1;
    else
    {
        int32_t nq = sbr_find_bands(0, s->noise_bands, kx, k2);
        if (nq < 1)
            nq = 1;
        if (nq > 5)
            nq = 5;
        s->N_Q = (uint8_t)nq;
    }
    return 0;
}

static int16_t sbr_huff_dec(BitReader *br, SbrHuff t_huff)
{
    int16_t index = 0;

    while (index >= 0)
    {
        if (br->overrun)
            return 0;
        index = t_huff[index][get_bits(br, 1)];
    }
    return (int16_t)(index + 64);
}


/* table 4.65: sbr_header(). Returns 1 if the band tables must be recomputed. */
static int sbr_header(BitReader *br, SbrElementState *s)
{
    uint8_t start_freq, stop_freq, xover_band;
    uint8_t freq_scale = 2, alter_scale = 1, noise_bands = 2;
    uint8_t extra_1, extra_2;
    int changed;

    s->amp_res = (uint8_t)get_bits(br, 1);
    start_freq = (uint8_t)get_bits(br, 4);
    stop_freq = (uint8_t)get_bits(br, 4);
    xover_band = (uint8_t)get_bits(br, 3);
    get_bits(br, 2); /* bs_reserved */
    extra_1 = (uint8_t)get_bits(br, 1);
    extra_2 = (uint8_t)get_bits(br, 1);
    if (extra_1)
    {
        freq_scale = (uint8_t)get_bits(br, 2);
        alter_scale = (uint8_t)get_bits(br, 1);
        noise_bands = (uint8_t)get_bits(br, 2);
    }
    if (extra_2)
        get_bits(br, 2 + 2 + 1 + 1); /* limiter_bands, limiter_gains, interpol_freq, smoothing_mode */

    changed = !s->header_seen ||
        start_freq != s->start_freq || stop_freq != s->stop_freq ||
        xover_band != s->xover_band || freq_scale != s->freq_scale ||
        alter_scale != s->alter_scale || noise_bands != s->noise_bands;

    s->start_freq = start_freq;
    s->stop_freq = stop_freq;
    s->xover_band = xover_band;
    s->freq_scale = freq_scale;
    s->alter_scale = alter_scale;
    s->noise_bands = noise_bands;
    s->header_seen = 1;
    return changed;
}

/* table 4.69: sbr_grid(). Returns 0 or 1 on an invalid grid. */
static int sbr_grid(BitReader *br, SbrGrid *g)
{
    static const uint8_t log2tab[] = { 0, 0, 1, 2, 2, 3, 3, 3, 3, 4 };
    uint8_t num_env = 0, env, i;

    g->frame_class = (uint8_t)get_bits(br, 2);
    switch (g->frame_class)
    {
    case SBR_FIXFIX:
        i = (uint8_t)get_bits(br, 2);
        num_env = (uint8_t)(1 << i);
        if (num_env > 4)
            return 1;
        i = (uint8_t)get_bits(br, 1);
        for (env = 0; env < num_env; env++)
            g->f[env] = i;
        break;
    case SBR_FIXVAR:
    case SBR_VARFIX:
        get_bits(br, 2); /* bs_abs_bord */
        num_env = (uint8_t)(get_bits(br, 2) + 1);
        skip_bits(br, 2 * (unsigned long)(num_env - 1)); /* bs_rel_bord */
        get_bits(br, log2tab[num_env + 1]); /* bs_pointer */
        for (env = 0; env < num_env; env++)
        {
            /* FIXVAR lists the frequency resolutions from the last envelope */
            uint8_t e = (g->frame_class == SBR_FIXVAR) ? (uint8_t)(num_env - env - 1) : env;
            g->f[e] = (uint8_t)get_bits(br, 1);
        }
        break;
    case SBR_VARVAR:
    {
        uint8_t num_rel_0, num_rel_1;

        get_bits(br, 2 + 2); /* bs_abs_bord_0, bs_abs_bord_1 */
        num_rel_0 = (uint8_t)get_bits(br, 2);
        num_rel_1 = (uint8_t)get_bits(br, 2);
        num_env = (uint8_t)(num_rel_0 + num_rel_1 + 1);
        if (num_env > 5)
            return 1;
        skip_bits(br, 2 * (unsigned long)(num_rel_0 + num_rel_1));
        get_bits(br, log2tab[num_rel_0 + num_rel_1 + 2]); /* bs_pointer */
        for (env = 0; env < num_env; env++)
            g->f[env] = (uint8_t)get_bits(br, 1);
        break;
    }
    }
    g->L_E = num_env;
    g->L_Q = (num_env > 1) ? 2 : 1;
    return 0;
}

/* table 4.70: sbr_dtdf() */
static void sbr_dtdf(BitReader *br, SbrGrid *g)
{
    uint8_t i;

    g->df_pos = br->pos;
    for (i = 0; i < g->L_E; i++)
        g->df_env[i] = (uint8_t)get_bits(br, 1);
    for (i = 0; i < g->L_Q; i++)
        g->df_noise[i] = (uint8_t)get_bits(br, 1);
}


/* Huffman encoding tables, built from the decoding trees */
typedef struct SbrHuffEnc
{
    uint32_t code[256];  /* by value + 128 */
    uint8_t len[256];    /* 0: no codeword */
} SbrHuffEnc;

static void sbr_huff_enc_build(SbrHuffEnc *enc, SbrHuff tree, int node, uint32_t code, int len)
{
    int bit;

    for (bit = 0; bit < 2; bit++)
    {
        int next = tree[node][bit];
        uint32_t c = (code << 1) | (uint32_t)bit;
        if (next < 0)
        {
            int value = next + 64;
            enc->code[value + 128] = c;
            enc->len[value + 128] = (uint8_t)(len + 1);
        }
        else
            sbr_huff_enc_build(enc, tree, next, c, len + 1);
    }
}

enum
{
    HUFF_T_ENV_15, HUFF_F_ENV_15, HUFF_T_BAL_15, HUFF_F_BAL_15,
    HUFF_T_ENV_30, HUFF_F_ENV_30, HUFF_T_BAL_30, HUFF_F_BAL_30,
    HUFF_COUNT
};

static SbrHuff const sbr_huff_trees[HUFF_COUNT] =
{
    t_huffman_env_1_5dB, f_huffman_env_1_5dB, t_huffman_env_bal_1_5dB, f_huffman_env_bal_1_5dB,
    t_huffman_env_3_0dB, f_huffman_env_3_0dB, t_huffman_env_bal_3_0dB, f_huffman_env_bal_3_0dB
};

static SbrHuffEnc sbr_huff_enc[HUFF_COUNT];
static int sbr_huff_enc_built = 0;

static void sbr_build_encoders(void)
{
    int i;

    if (sbr_huff_enc_built)
        return;
    memset(sbr_huff_enc, 0, sizeof(sbr_huff_enc));
    for (i = 0; i < HUFF_COUNT; i++)
        sbr_huff_enc_build(&sbr_huff_enc[i], sbr_huff_trees[i], 0, 0, 0);
    sbr_huff_enc_built = 1;
}

/* append n bits of value to the result's new bits. Returns 0, or 1 if full. */
static int sbr_put(SbrFrameResult *res, uint32_t value, int n)
{
    if (res->bits_len + (unsigned long)n > SBR_BITS_BYTES * 8UL)
        return 1;
    put_bits(res->bits, res->bits_len, value, n);
    res->bits_len += (unsigned long)n;
    return 0;
}

/* the energy of the previous envelope that envelope band k at resolution f
** is coded against, as 4.6.18.3.3 and faad2's extract_envelope_data() map it */
static int16_t sbr_prev_energy(const SbrElementState *s, const int16_t *prev,
                               uint8_t g, uint8_t f, uint8_t k)
{
    int16_t E_prev = 0;
    uint8_t i;

    if (f == g)
        E_prev = prev[k];
    else if (g == SBR_HI_RES && f == SBR_LO_RES)
    {
        for (i = 0; i < s->N_high; i++)
        {
            if (s->f_table_res[SBR_HI_RES][i] == s->f_table_res[SBR_LO_RES][k])
                E_prev = prev[i];
        }
    }
    else
    {
        for (i = 0; i < s->N_low; i++)
        {
            if (s->f_table_res[SBR_LO_RES][i] <= s->f_table_res[SBR_HI_RES][k] &&
                s->f_table_res[SBR_HI_RES][k] < s->f_table_res[SBR_LO_RES][i + 1])
                E_prev = prev[i];
        }
    }
    return E_prev;
}

/* Encode envelope T (target energies, in coded units) into res's new bits,
** as frequency deltas or time deltas against P, whichever is shorter.
** Sets *df to the coding used. Returns 0, or 1 if it cannot be coded. */
static int sbr_encode_envelope(SbrFrameResult *res, const int16_t *T, const int16_t *P,
                               uint8_t n, int start_width, int can_time,
                               const SbrHuffEnc *t_enc, const SbrHuffEnc *f_enc, uint8_t *df)
{
    unsigned long f_bits = (unsigned long)start_width, t_bits = 0;
    int f_ok = 1, t_ok = can_time;
    uint8_t k;

    if (T[0] < 0 || T[0] >= (1 << start_width))
        f_ok = 0;
    for (k = 1; k < n && f_ok; k++)
    {
        int d = T[k] - T[k - 1];
        if (d < -128 || d > 127 || !f_enc->len[d + 128])
            f_ok = 0;
        else
            f_bits += f_enc->len[d + 128];
    }
    for (k = 0; k < n && t_ok; k++)
    {
        int d = T[k] - P[k];
        if (d < -128 || d > 127 || !t_enc->len[d + 128])
            t_ok = 0;
        else
            t_bits += t_enc->len[d + 128];
    }
    if (!f_ok && !t_ok)
        return 1;

    if (t_ok && (!f_ok || t_bits < f_bits))
    {
        *df = 1;
        for (k = 0; k < n; k++)
        {
            int d = T[k] - P[k];
            if (sbr_put(res, t_enc->code[d + 128], t_enc->len[d + 128]))
                return 1;
        }
    }
    else
    {
        *df = 0;
        if (sbr_put(res, (uint32_t)T[0], start_width))
            return 1;
        for (k = 1; k < n; k++)
        {
            int d = T[k] - T[k - 1];
            if (sbr_put(res, f_enc->code[d + 128], f_enc->len[d + 128]))
                return 1;
        }
    }
    return 0;
}

static int sbr_add_edit(SbrFrameResult *res, unsigned long pos, unsigned long len,
                        unsigned long new_pos, unsigned long new_len)
{
    SbrEdit *e;

    if (res->n_edits >= SBR_MAX_EDITS)
        return 1;
    e = &res->edits[res->n_edits++];
    e->pos = pos;
    e->len = len;
    e->new_pos = new_pos;
    e->new_len = new_len;
    return 0;
}

/* table 4.71: sbr_envelope(), with the decoding of 4.6.18.3.3. level is 0
** for the balance channel of a coupled pair, whose values do not move.
** When rewriting, re-encodes the envelopes for the gain change. */
static int sbr_envelope(Walk *w, SbrElementState *s, SbrChannelState *cs,
                        const SbrGrid *g, int level, SbrFrameResult *res)
{
    BitReader *br = &w->br;
    int16_t E[SBR_MAX_ENV][SBR_MAX_BAND];
    unsigned long start = br->pos;
    uint8_t amp_res, l, k;
    int delta = level ? 0 : 1;
    int start_width;
    int tab;

    if (g->L_E == 1 && g->frame_class == SBR_FIXFIX)
        amp_res = 0;
    else
        amp_res = s->amp_res;
    if (level && amp_res)
        res->coarse = 1;

    tab = (amp_res ? HUFF_T_ENV_30 : HUFF_T_ENV_15) + (level ? 0 : 2);
    start_width = (amp_res ? 6 : 7) - (level ? 0 : 1);

    for (l = 0; l < g->L_E; l++)
    {
        uint8_t n = s->n[g->f[l]];
        SbrHuff t_huff = sbr_huff_trees[tab];
        SbrHuff f_huff = sbr_huff_trees[tab + 1];

        if (g->df_env[l] == 0)
        {
            /* balance values are stored doubled, as faad2 does */
            E[l][0] = (int16_t)(get_bits(br, start_width) << delta);
            for (k = 1; k < n; k++)
                E[l][k] = (int16_t)(E[l][k - 1] + sbr_huff_dec(br, f_huff) * (1 << delta));
        }
        else
        {
            uint8_t gres = l ? g->f[l - 1] : cs->f_prev;
            const int16_t *prev = l ? E[l - 1] : cs->E_prev;

            /* time deltas in the first envelope need the previous frame */
            if (l == 0 && !cs->have_prev)
                return 1;
            for (k = 0; k < n; k++)
                E[l][k] = (int16_t)(sbr_prev_energy(s, prev, gres, g->f[l], k) +
                                    sbr_huff_dec(br, t_huff) * (1 << delta));
        }
    }
    if (br->overrun)
        return AAC_WALK_ERR_END_OF_DATA;

    if (w->rewrite)
    {
        int16_t T[SBR_MAX_ENV][SBR_MAX_BAND];
        uint8_t dfs[SBR_MAX_ENV];
        int max = SBR_MAX_ENERGY << (1 - amp_res);
        int shift = 0;
        unsigned long new_start = res->bits_len;

        /* the change is in 1.5 dB steps; 3 dB envelopes take half of it */
        if (level)
            shift = (w->change >= 0) ? (w->change >> amp_res) : -((-w->change) >> amp_res);
        /* last resort when the data does not fit: move this frame's high
        ** band less */
        if (shift > 0)
            shift = (shift > w->relax) ? shift - w->relax : 0;
        else if (shift < 0)
            shift = (-shift > w->relax) ? shift + w->relax : 0;

        for (l = 0; l < g->L_E; l++)
        {
            uint8_t n = s->n[g->f[l]];
            uint8_t gres = l ? g->f[l - 1] : cs->f_prev;
            const int16_t *Tprev = l ? T[l - 1] : cs->T_prev;
            int16_t P[SBR_MAX_BAND];
            uint8_t df = g->df_env[l];

            for (k = 0; k < n; k++)
            {
                int v = E[l][k];
                /* balance values are coded in steps of 2 */
                if (level && v >= 0 && v <= max)
                {
                    v += shift;
                    if (v < 0)
                        v = 0;
                    if (v > max)
                        v = max;
                }
                T[l][k] = (int16_t)v;
                P[k] = sbr_prev_energy(s, Tprev, gres, g->f[l], k);
            }
            /* when the data does not fit: energies within squeeze steps of
            ** the previous envelope's, or of the band below, take that value,
            ** whose code is the shortest */
            if (w->squeeze && level)
            {
                int can_time = l ? 1 : (cs->have_prev && g->df_env[0]);
                /* each value stays within squeeze steps of its target */
                for (k = 0; k < n; k++)
                {
                    int ref = can_time ? P[k] : (k ? T[l][k - 1] : T[l][k]);
                    if (abs(T[l][k] - ref) <= w->squeeze)
                        T[l][k] = (int16_t)ref;
                }
            }
            if (delta)
            {
                int16_t T1[SBR_MAX_BAND], P1[SBR_MAX_BAND];
                for (k = 0; k < n; k++)
                {
                    T1[k] = (int16_t)(T[l][k] >> 1);
                    P1[k] = (int16_t)(P[k] >> 1);
                }
                if (sbr_encode_envelope(res, T1, P1, n, start_width, l ? 1 : (cs->have_prev && g->df_env[0]),
                                        &sbr_huff_enc[tab], &sbr_huff_enc[tab + 1], &df))
                    return 1;
            }
            else if (sbr_encode_envelope(res, T[l], P, n, start_width, l ? 1 : (cs->have_prev && g->df_env[0]),
                                         &sbr_huff_enc[tab], &sbr_huff_enc[tab + 1], &df))
                return 1;

            dfs[l] = df;
        }
        if (sbr_add_edit(res, start, br->pos - start, new_start, res->bits_len - new_start))
            return 1;
        /* the bs_df_env bits that change */
        for (l = 0; l < g->L_E; l++)
        {
            if (dfs[l] != g->df_env[l])
            {
                unsigned long bit_pos = res->bits_len;
                if (sbr_put(res, dfs[l], 1) || sbr_add_edit(res, g->df_pos + l, 1, bit_pos, 1))
                    return 1;
            }
        }
        l = (uint8_t)(g->L_E - 1);
        for (k = 0; k < s->n[g->f[l]]; k++)
            cs->T_prev[k] = T[l][k];
    }

    l = (uint8_t)(g->L_E - 1);
    for (k = 0; k < s->n[g->f[l]]; k++)
        cs->E_prev[k] = E[l][k];
    cs->f_prev = g->f[l];
    cs->have_prev = 1;
    return 0;
}

/* table 4.72: sbr_noise() */
static void sbr_noise(BitReader *br, const SbrElementState *s, const SbrGrid *g, int level)
{
    SbrHuff t_huff = level ? t_huffman_noise_3_0dB : t_huffman_noise_bal_3_0dB;
    SbrHuff f_huff = level ? f_huffman_env_3_0dB : f_huffman_env_bal_3_0dB;
    uint8_t q, k;

    for (q = 0; q < g->L_Q; q++)
    {
        if (g->df_noise[q] == 0)
        {
            get_bits(br, 5);
            for (k = 1; k < s->N_Q; k++)
                sbr_huff_dec(br, f_huff);
        }
        else
        {
            for (k = 0; k < s->N_Q; k++)
                sbr_huff_dec(br, t_huff);
        }
    }
}

/* bs_add_harmonic_flag and sinusoidal_coding() */
static void sbr_harmonics(BitReader *br, const SbrElementState *s)
{
    if (get_bits(br, 1))
        skip_bits(br, s->N_high);
}

/* bs_extended_data: parametric stereo and other extensions */
static void sbr_extended(BitReader *br, SbrFrameResult *res)
{
    res->ext_pos = br->pos;
    res->ext_set = (int)get_bits(br, 1);
    if (res->ext_set)
    {
        unsigned long cnt;

        res->ext_cnt_pos = br->pos;
        cnt = get_bits(br, 4);
        if (cnt == 15)
            cnt += get_bits(br, 8);
        res->ext_cnt_len = br->pos - res->ext_cnt_pos;
        res->ext_cnt = cnt;
        skip_bits(br, 8 * cnt);
        res->ext_end = br->pos;
    }
}

static int sbr_data_extra(BitReader *br, SbrFrameResult *res, int bits)
{
    res->extra_pos = br->pos;
    res->extra_bits = bits;
    res->extra_set = (int)get_bits(br, 1);
    if (res->extra_set)
        get_bits(br, bits); /* bs_reserved */
    return 0;
}

/* tables 4.66 - 4.68: sbr_data() */
static int sbr_data(Walk *w, SbrElementState *s, int is_cpe, SbrFrameResult *res)
{
    BitReader *br = &w->br;
    SbrGrid g0, g1;
    int err;

    if (!is_cpe)
    {
        sbr_data_extra(br, res, 4);
        if (sbr_grid(br, &g0))
            return 1;
        sbr_dtdf(br, &g0);
        skip_bits(br, 2 * (unsigned long)s->N_Q); /* bs_invf_mode */
        if ((err = sbr_envelope(w, s, &s->ch[0], &g0, 1, res)) != 0)
            return err;
        sbr_noise(br, s, &g0, 1);
        sbr_harmonics(br, s);
        sbr_extended(br, res);
        return br->overrun ? AAC_WALK_ERR_END_OF_DATA : 0;
    }

    sbr_data_extra(br, res, 8);
    if (get_bits(br, 1)) /* bs_coupling */
    {
        if (sbr_grid(br, &g0))
            return 1;
        g1 = g0;
        sbr_dtdf(br, &g0);
        sbr_dtdf(br, &g1);
        skip_bits(br, 2 * (unsigned long)s->N_Q);
        if ((err = sbr_envelope(w, s, &s->ch[0], &g0, 1, res)) != 0)
            return err;
        sbr_noise(br, s, &g0, 1);
        if ((err = sbr_envelope(w, s, &s->ch[1], &g1, 0, res)) != 0)
            return err;
        sbr_noise(br, s, &g1, 0);
    }
    else
    {
        if (sbr_grid(br, &g0) || sbr_grid(br, &g1))
            return 1;
        sbr_dtdf(br, &g0);
        sbr_dtdf(br, &g1);
        skip_bits(br, 4 * (unsigned long)s->N_Q); /* bs_invf_mode, both channels */
        if ((err = sbr_envelope(w, s, &s->ch[0], &g0, 1, res)) != 0)
            return err;
        if ((err = sbr_envelope(w, s, &s->ch[1], &g1, 1, res)) != 0)
            return err;
        sbr_noise(br, s, &g0, 1);
        sbr_noise(br, s, &g1, 1);
    }
    sbr_harmonics(br, s);
    sbr_harmonics(br, s);
    sbr_extended(br, res);
    return br->overrun ? AAC_WALK_ERR_END_OF_DATA : 0;
}

static int edit_cmp(const void *a, const void *b)
{
    const SbrEdit *x = (const SbrEdit *)a, *y = (const SbrEdit *)b;
    return (x->pos > y->pos) - (x->pos < y->pos);
}

/* Write the rewritten SBR data over the original in the access unit,
** padded to the fill element's size. Returns 0, or 1 if it does not fit. */
static int sbr_commit(Walk *w, SbrFrameResult *res, unsigned long from,
                      unsigned long sbr_end, unsigned long payload_end)
{
    static uint8_t out[SBR_BITS_BYTES + 512];
    unsigned long pos = from, n = 0, i;
    int e;

    qsort(res->edits, (size_t)res->n_edits, sizeof(SbrEdit), edit_cmp);
    if (payload_end - from > sizeof(out) * 8UL)
        return 1;
    memset(out, 0, sizeof(out));

    for (e = 0; e <= res->n_edits; e++)
    {
        unsigned long until = (e < res->n_edits) ? res->edits[e].pos : sbr_end;

        for (; pos < until; pos++)
            put_bits(out, n++, (uint32_t)get_bit_at(w->br.buf, pos), 1);
        if (e < res->n_edits)
        {
            const SbrEdit *ed = &res->edits[e];
            if (n + ed->new_len > payload_end - from)
                return 1;
            for (i = 0; i < ed->new_len; i++)
                put_bits(out, n++, (uint32_t)get_bit_at(res->bits, ed->new_pos + i), 1);
            pos = ed->pos + ed->len;
        }
    }
    if (n > payload_end - from)
        return 1;

    /* the rest of the fill element is bs_fill_bits */
    for (i = 0; i < payload_end - from; i++)
        put_bits(w->out, from + i, (uint32_t)get_bit_at(out, i), 1);
    return 0;
}

/* the length of the SBR data after the edits */
static unsigned long sbr_new_length(const SbrFrameResult *res, unsigned long from, unsigned long sbr_end)
{
    unsigned long len = sbr_end - from;
    int e;

    for (e = 0; e < res->n_edits; e++)
        len = len - res->edits[e].len + res->edits[e].new_len;
    return len;
}

/* add zero bits to the new data: n bits replacing len bits at pos, the
** first of which is value (first_bits wide) */
static int sbr_pad_edit(SbrFrameResult *res, unsigned long pos, unsigned long len,
                        uint32_t value, int first_bits, unsigned long zeros)
{
    unsigned long new_pos = res->bits_len, i;

    if (sbr_put(res, value, first_bits))
        return 1;
    for (i = 0; i < zeros; i++)
    {
        if (sbr_put(res, 0, 1))
            return 1;
    }
    return sbr_add_edit(res, pos, len, new_pos, res->bits_len - new_pos);
}

/* write cnt as an extended data count field */
static int sbr_put_cnt(uint32_t *value, int *bits, unsigned long cnt)
{
    if (cnt < 15)
    {
        *value = (uint32_t)cnt;
        *bits = 4;
    }
    else if (cnt - 15 <= 255)
    {
        *value = (15u << 8) | (uint32_t)(cnt - 15);
        *bits = 12;
    }
    else
        return 1;
    return 0;
}

/* Make the rewritten SBR data leave fewer than 8 bits of the fill element:
** decoders such as FDK AAC reject it otherwise. Padding goes into
** bs_reserved (by setting bs_data_extra) and into the extended data, as
** zero bytes after the extensions, which decoders skip. Returns 0, or 1 if
** the data cannot be made to fit. */
static int sbr_pad(SbrFrameResult *res, unsigned long from, unsigned long sbr_end,
                   unsigned long payload_end)
{
    unsigned long len = sbr_new_length(res, from, sbr_end);
    long room = (long)(payload_end - from) - (long)len;
    int use_extra;

    if (room < 0)
        return 1;
    if (room <= 7)
        return 0;

    /* try without and with bs_reserved, then fill the rest with extended data */
    for (use_extra = 0; use_extra <= 1; use_extra++)
    {
        long left = room;
        unsigned long c;

        if (use_extra)
        {
            if (res->extra_set)
                break;
            left -= res->extra_bits;
            if (left < 0)
                break;
        }
        if (left <= 7)
        {
            if (use_extra)
                return sbr_pad_edit(res, res->extra_pos, 1, 1, 1, (unsigned long)res->extra_bits);
            return 0;
        }

        /* extended data: c more bytes */
        for (c = 1; c <= 270; c++)
        {
            uint32_t value;
            int bits;
            long add;

            if (res->ext_set)
            {
                if (sbr_put_cnt(&value, &bits, res->ext_cnt + c))
                    break;
                add = (long)(8 * c) + bits - (long)res->ext_cnt_len;
            }
            else
            {
                if (sbr_put_cnt(&value, &bits, c))
                    break;
                add = (long)(8 * c) + bits;
            }
            if (add > left)
                break;
            if (left - add <= 7)
            {
                if (use_extra &&
                    sbr_pad_edit(res, res->extra_pos, 1, 1, 1, (unsigned long)res->extra_bits))
                    return 1;
                if (res->ext_set)
                {
                    /* a longer count, and zero bytes after the extensions */
                    if (sbr_pad_edit(res, res->ext_cnt_pos, res->ext_cnt_len, value, bits, 0))
                        return 1;
                    return sbr_pad_edit(res, res->ext_end, 0, 0, 0, 8 * c);
                }
                /* bs_extended_data = 1, the count, and zero bytes: an
                ** extension with id 0 and no content */
                return sbr_pad_edit(res, res->ext_pos, 1, (1u << bits) | value, bits + 1, 8 * c);
            }
        }
    }
    return 1;
}

/* table 4.64: sbr_extension_data(). br is limited to the fill element. */
static int sbr_extension_data(Walk *w, SbrElementState *s, int is_cpe,
                              uint32_t extension_type, SbrFrameResult *res)
{
    BitReader *br = &w->br;
    uint32_t sample_rate = 2 * aac_walk_sample_rate(w->cfg);
    unsigned long from = br->pos;
    int err;

    if (extension_type == EXT_SBR_DATA_CRC)
    {
        /* the CRC would have to be recomputed */
        if (w->rewrite)
            return 1;
        get_bits(br, 10); /* bs_sbr_crc_bits */
    }

    if (get_bits(br, 1)) /* bs_header_flag */
    {
        SbrElementState saved = *s;

        if (sbr_header(br, s))
        {
            if (sbr_calc_tables(s, sample_rate))
            {
                /* like faad2, keep the previous tables if there were any */
                if (saved.tables_ok)
                {
                    uint8_t amp_res = s->amp_res;
                    *s = saved;
                    s->amp_res = amp_res;
                }
                else
                    s->tables_ok = 0;
            }
            else
                s->tables_ok = 1;
        }
    }
    if (br->overrun)
        return AAC_WALK_ERR_END_OF_DATA;
    if (!s->header_seen)
        return 0; /* no SBR before the first header */
    if (!s->tables_ok)
        return 1;

    res->n_edits = 0;
    res->bits_len = 0;
    err = sbr_data(w, s, is_cpe, res);
    if (err)
        return err;
    res->present = 1;
    if (w->rewrite)
    {
        if (sbr_pad(res, from, br->pos, br->size_bits))
            return 1;
        return sbr_commit(w, res, from, br->pos, br->size_bits);
    }
    return 0;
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
        {
            w->gd->sbr = 1;
            if (count * 8 <= br->size_bits - br->pos && w->last_element_id >= 0)
            {
                /* parse the SBR data of the channel element before this one,
                ** within the fill element's bytes */
                GainDataPtr gd = w->gd;
                BitReader saved = *br;
                int err;

                if (!gd->sbr_state)
                {
                    gd->sbr_state = (struct AacSbrState *)calloc(1, sizeof(struct AacSbrState));
                    if (!gd->sbr_state)
                        return ERR_NO_MEM;
                }
                br->size_bits = br->pos + count * 8;
                br->pos += 4;
                if (w->rewrite)
                {
                    /* If the re-encoded data does not fit in the fill
                    ** element, retry letting energies move up to 2 steps
                    ** from their targets to save bits, then moving this
                    ** frame's high band by less than the gain. */
                    SbrElementState *el = &gd->sbr_state->el[w->last_element];
                    SbrElementState el_saved = *el;
                    BitReader br_saved = *br;
                    int relax, squeeze;

                    err = 1;
                    for (relax = 0; relax <= 64 && err == 1; relax++)
                    {
                        for (squeeze = 0; squeeze <= 2; squeeze++)
                        {
                            w->relax = relax;
                            w->squeeze = squeeze;
                            *el = el_saved;
                            *br = br_saved;
                            err = sbr_extension_data(w, el, w->last_element_id == ID_CPE,
                                                     extension_type, w->sbr);
                            if (err != 1)
                                break;
                        }
                    }
                    if (w->relax)
                        gd->sbr_relaxed++;
                    else if (w->squeeze)
                        gd->sbr_squeezed++;
                    w->squeeze = w->relax = 0;
                }
                else
                    err = sbr_extension_data(w, &gd->sbr_state->el[w->last_element],
                                             w->last_element_id == ID_CPE, extension_type, w->sbr);
                if (err == ERR_NO_MEM)
                    return err;
                if (err)
                    w->sbr->bad = 1;
                *br = saved;
            }
            else
                w->sbr->bad = 1;
        }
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
static int walk_frame(GainDataPtr gd, const AacWalkConfig *cfg,
                      unsigned char *buffer, unsigned long buffer_size,
                      int rewrite, int change)
{
    Walk w;
    BitReader *br = &w.br;
    unsigned int channels = 0;
    unsigned int channel_elements = 0;
    unsigned int elements = 0;
    uint32_t id;
    int err = 0;

    static SbrFrameResult sbr;

    sbr.present = sbr.bad = sbr.coarse = 0;
    w.rewrite = rewrite;
    w.squeeze = 0;
    w.relax = 0;
    w.change = change;
    w.out = buffer;
    w.gd = gd;
    w.cfg = cfg;
    w.sf_error = 0;
    w.joint = 0;
    w.last_element_id = -1;
    w.last_element = 0;
    w.sbr = &sbr;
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
            w.last_element_id = (int)id;
            w.last_element = channel_elements;
            channels += 1;
            channel_elements++;
            break;
        case ID_CPE:
            if (channels + 2 > MAX_CHANNELS)
                return AAC_WALK_ERR_ELEMENTS;
            if (channel_elements + 1 > MAX_SYNTAX_ELEMENTS)
                return AAC_WALK_ERR_ELEMENTS + 1;
            err = channel_pair_element(&w, (uint8_t)channels);
            w.last_element_id = (int)id;
            w.last_element = channel_elements;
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

    if (rewrite)
        return sbr.bad ? AAC_WALK_ERR_SBR : 0;
    if (w.joint)
        gd->joint_frames++;
    if (sbr.bad)
        gd->sbr_bad++;
    else if (sbr.present)
    {
        gd->sbr_units++;
        if (sbr.coarse)
            gd->sbr_coarse++;
    }

    return w.sf_error ? AAC_WALK_ERR_SCALEFACTOR : 0;
}

int aac_walk_frame(GainDataPtr gd, const AacWalkConfig *cfg,
                   const unsigned char *buffer, unsigned long buffer_size)
{
    /* the buffer is only read when not rewriting */
    return walk_frame(gd, cfg, (unsigned char *)buffer, buffer_size, 0, 0);
}

int aac_walk_rewrite(GainDataPtr gd, const AacWalkConfig *cfg,
                     unsigned char *buffer, unsigned long buffer_size, int change)
{
    sbr_build_encoders();
    return walk_frame(gd, cfg, buffer, buffer_size, 1, change);
}

void aac_walk_reset_sbr(GainDataPtr gd)
{
    free(gd->sbr_state);
    gd->sbr_state = NULL;
    gd->sbr_squeezed = gd->sbr_relaxed = 0;
}

void aac_walk_free(GainDataPtr gd)
{
    while (gd->GainHead)
    {
        GainFixupPtr next = gd->GainHead->next;
        free(gd->GainHead);
        gd->GainHead = next;
    }
    gd->GainTail = NULL;
    gd->joint_frames = gd->sbr_units = gd->sbr_coarse = gd->sbr_bad = 0;
    free(gd->sbr_state);
    gd->sbr_state = NULL;
}
