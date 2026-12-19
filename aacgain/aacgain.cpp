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

//Portions of this file are derived from faad2 file frontend/main.c

//Thanks to Prakash Punoor for help making it portable

#include <string.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdarg.h>
#include <sys/stat.h>

#ifdef WIN32
#include <sys/utime.h>
    #include <process.h>
#else
    #include <utime.h>
    #include <sys/types.h>
    #include <unistd.h>
#endif

#include "neaacdec.h"
#include "aacgain.h"
#include "aacgaini.h"
#include "aac_walk.h"
#include "mp4v2/mp4v2.h"
#include "MP4MetaFile.h"

#ifndef max
#define max(X,Y) ((X)>(Y)?(X):(Y))
#endif

#ifndef min
#define min(X,Y) ((X)<(Y)?(X):(Y))
#endif

#define SQRTHALF            0.70710678118654752440084436210485

#define NEXT_SAMPLE(dest)\
{\
    decode_t s;\
    s = *sample++;\
    dest = s * 32768.0;\
    if (s < 0) s = -s;\
    theGainData->peak = max(s, theGainData->peak);\
}

static GainDataPtr theGainData;

//replay_gain tags
static char *RGTags[num_rg_tags] = 
{
    "replaygain_track_gain",
    "replaygain_album_gain",
    "replaygain_track_peak",
    "replaygain_album_peak",
    "replaygain_track_minmax",
    "replaygain_album_minmax",
    "replaygain_undo"
};

typedef struct
{
    struct stat savedAttributes;
} PreserveTimestamp, *PreserveTimestampPtr;

//used to suppress bogus error messages from mp4lib
static void mp4v2_lib_message_func(MP4LogLevel loglevel, const char* fmt, va_list ap)
{
	char buf[512];
	vsnprintf(buf, sizeof(buf), fmt, ap);
	//ignore this mp4v2 error message:
	if (!strstr(buf, "no such property - moov.iods.audioProfileLevelId"))
	{
		fprintf(stderr, "mp4v2 error: %s\n", buf);
	}
}

static char* temp_file_name(const char* input_file_name)
{
    //find the trailing directory delimiter
#ifdef WIN32
    static const char delim = '\\';
#else
    static const char delim = '/';
#endif
    char* temp_file_buf = (char*)malloc(strlen(input_file_name) + 64);
    const char* lastDelim = strrchr(input_file_name, delim);
    int dirLen;

    if (lastDelim)
    {
        //find the length of input file directory name (including trailing delim)
        dirLen = lastDelim - input_file_name + 1;
        //copy the direcory name (including trailing delim)
        strncpy(temp_file_buf, input_file_name, dirLen);
    } else {
        dirLen = 0;
    }

	uint32_t i;
	for (i = getpid(); i < 0xFFFFFFFF; i++) {
		sprintf(temp_file_buf + dirLen, "tmp%u.mp4", i);
		struct stat status;
		if (stat(temp_file_buf, &status)) {
			break;
		}
	}
	if (i == 0xFFFFFFFF) {
		fprintf(stderr, "Error: unable to create temporary file");
		exit(1);
	}

    //caller is responsible for freeing the memory
    return temp_file_buf;
}

static MP4FileHandle mp4_open_ro(GainDataPtr gd, char *mp4_file_name)
{
	MP4FileHandle fh = MP4Read(mp4_file_name);
	if (fh) 
	{
		gd->mp4File = fh;
		if (!gd->mp4File)
		{
			return NULL;
		}
		gd->itmfList = MP4ItmfGetItems(gd->mp4File);
		if (!gd->itmfList)
		{
			MP4Close(fh, MP4_CLOSE_DO_NOT_COMPUTE_BITRATE);
			gd->mp4File = NULL;
			return NULL;
		}
	}
	return fh;
}

static void mp4_open_rw(GainDataPtr gd, char *mp4_file_name)
{
	static const char *msg = "Unable to open file %s for writing.\n";
	gd->mp4File = MP4Modify(gd->temp_name, 0);
	if (!gd->mp4File)
	{
		fprintf(stderr, msg, gd->temp_name);
		exit(1);
	}
	gd->itmfList = MP4ItmfGetItems(gd->mp4File);
	if (!gd->itmfList)
	{
		fprintf(stderr, msg, gd->temp_name);
		exit(1);
	}
}

static void mp4_close(GainDataPtr gd)
{
	if (gd->mp4File)
	{
		MP4Close(gd->mp4File, MP4_CLOSE_DO_NOT_COMPUTE_BITRATE);
		MP4ItmfItemListFree((MP4ItmfItemList *)gd->itmfList);
		gd->mp4File = NULL;
		gd->itmfList = NULL;
	}
}

static int aac_analyze(void *sample_buffer, long num_samples, unsigned char channels, 
                      int compute_gain)
{
    decode_t *samples = (decode_t *)sample_buffer;
    decode_t *sample = samples;
    rg_t *left_samples;
    rg_t *right_samples;
    long i;
    
    left_samples = new rg_t[num_samples];
    if (!left_samples)
        return 1;
    if ((channels == 2) || (channels == 6))
    {
        right_samples = new rg_t[num_samples];
    } else {
        right_samples = NULL;
    }

    switch (channels)
    {
    case 1:
        for (i=0; i<num_samples; i++)
        {
            NEXT_SAMPLE(left_samples[i])
        }
        break;
    case 2:
        for (i=0; i<num_samples; i++)
        {
            NEXT_SAMPLE(left_samples[i])
            NEXT_SAMPLE(right_samples[i])
        }
       break;
    case 6:
        for (i=0; i<num_samples; i++)
        {
            //faad2 gives samples in following order: c,l,r,bl,br,lfe
            decode_t c, l, r, bl, br, lfe;
            NEXT_SAMPLE(c);
            NEXT_SAMPLE(l);
            NEXT_SAMPLE(r);
            NEXT_SAMPLE(bl);
            NEXT_SAMPLE(br);
            NEXT_SAMPLE(lfe);
            left_samples[i] = l + c*SQRTHALF + bl*SQRTHALF + lfe;
            right_samples[i] = r + c*SQRTHALF + br*SQRTHALF + lfe;
        }
        break;
    default:
        for (i=0; i<num_samples; i++)
        {
            int j;
            decode_t sum = 0;
            for (j=0; j<channels; j++)
            {
                decode_t samp;
                NEXT_SAMPLE(samp)
                sum += samp;
            }
            left_samples[i] = (rg_t)sum / (rg_t)channels;
        }
    }

    if (compute_gain)
        AnalyzeSamples(left_samples, right_samples, num_samples, right_samples ? 2 : 1);

    delete [] left_samples;
    if (right_samples)
        delete [] right_samples;

    return 0;
}

static int parse_mp4_file(GainDataPtr gd, ProgressCallback report_progress, int compute_gain)
{
    NeAACDecHandle hDecoder = gd->hDecoder;
    unsigned char *buffer;
    unsigned int buffer_size;
    void *sample_buffer;
    NeAACDecFrameInfo frameInfo;
    MP4FileHandle mp4File = gd->mp4File;
	struct stat fileStats;
	stat(gd->mp4file_name, &fileStats);

    unsigned long sampleId, numSamples;
    int percent, old_percent = -1;

    theGainData = gd;
    aac_walk_free(gd);
    frameInfo.error = 0;
    numSamples = MP4GetTrackNumberOfSamples(mp4File, gd->track);
	if (!numSamples)
	{
        fprintf(stderr, "Error: No samples found. Reading from MP4 file failed.\n");
        //the decoder is closed by aac_close
        gd->abort = 1;
        return 1;
    }
	
    for (sampleId = 1; sampleId <= numSamples; sampleId++)
    {
        /* get acces unit from MP4 file */
        buffer = NULL;
        buffer_size = 0;

        //set sampleId for use by aac_walk_frame
        gd->sampleId = sampleId;

        if (!MP4ReadSample(mp4File, gd->track, sampleId, (uint8_t**)(&buffer), (uint32_t*)(&buffer_size)))
		{
            fprintf(stderr, "Error: Reading sample from MP4 file failed.\n");
            //the decoder is closed by aac_close
            gd->abort = 1;
            return 1;
        }

        //find every global_gain in the access unit
        int walk_error = aac_walk_frame(gd, &gd->walk_cfg, buffer, buffer_size);

        //decode it for analysis. A frame with a scalefactor out of range is
        //still passed to the decoder, which keeps its state across frames.
        frameInfo.error = 0;
        frameInfo.samples = 0;
        if (gd->analyze && (!walk_error || walk_error == AAC_WALK_ERR_SCALEFACTOR))
        {
            sample_buffer = NeAACDecDecode(hDecoder, &frameInfo, buffer, buffer_size);
            //use the decoder's channel count: HE-AAC v2 decodes mono to stereo
            if ((frameInfo.error == 0) && (frameInfo.samples > 0) && (frameInfo.channels > 0))
                aac_analyze(sample_buffer, frameInfo.samples/frameInfo.channels, frameInfo.channels, compute_gain);
        }

        if (buffer) free(buffer);

        percent = min((int)(sampleId*100)/numSamples, 100);
        if (report_progress && (percent > old_percent))
        {
            old_percent = percent;
            report_progress(percent, fileStats.st_size);
        }

        //ignore error 4 (scalefactor out of range) which seems to happen on some tracks,
        //and whatever the decoder says about such a frame; other errors are fatal
        int error = walk_error ? walk_error : frameInfo.error;
        if ((error > 0) && (error != AAC_WALK_ERR_SCALEFACTOR))
        {
            fprintf(stderr, "Error: invalid file format %s, code=%d\n",
                gd->mp4file_name, error);
            gd->abort = 1;
            return error;
        }
    }

    //error 4 is ignored above, so it must not fail the file just because
    //it happened on the last frame
    return 0;
}

static void prepare_to_write(GainDataPtr gd)
{
    if (!gd->open_for_write)
    {
		//aacgain always uses a temp file; create it now
		gd->temp_name = temp_file_name(gd->mp4file_name);
		FILE *tmpFile = fopen(gd->temp_name, "wb");
		if (!tmpFile)
		{
			fprintf(stderr, "Error: unable to create temporary file %s\n", gd->temp_name);
			exit(1);
		}
		//close the MP4MetaFile and reopen as stdio file
		mp4_close(gd);
		FILE *inFile = fopen(gd->mp4file_name, "rb");
		if (!inFile)
		{
			fprintf(stderr, "Error: unable to reopen file %s to create temporary file\n",
				gd->mp4file_name);
			exit(1);
		}

		//copy the original file to the temp file
		static const size_t blockSize = 4096;
		uint8_t *buffer = new uint8_t[blockSize];
		int copyFailed = 0;
		for (;;)
		{
			size_t bytesRead = fread(buffer, 1, blockSize, inFile);
			if (bytesRead && (fwrite(buffer, 1, bytesRead, tmpFile) != bytesRead))
			{
				copyFailed = 1;
				break;
			}
			if (bytesRead < blockSize)
			{
				if (ferror(inFile))
					copyFailed = 1;
				break;
			}
		}
		fclose(inFile);
		if (fclose(tmpFile) != 0)
			copyFailed = 1;
		delete [] buffer;
		if (copyFailed)
		{
			//the original file has not been touched; just remove the partial copy
			fprintf(stderr, "Error: unable to copy %s to temporary file %s. The file was not modified.\n",
				gd->mp4file_name, gd->temp_name);
			remove(gd->temp_name);
			exit(1);
		}
		mp4_open_rw(gd, gd->temp_name);
	}
    gd->open_for_write = 1;
}

static MP4ItmfItem *find_metadata(GainDataPtr gd, rg_tag_e tag) {
	char* name = RGTags[tag];
	MP4ItmfItemList *list = (MP4ItmfItemList *)gd->itmfList;
	for (uint32_t i=0; i<list->size; i++)
	{
		MP4ItmfItem *item = &list->elements[i];
		if (item->name && (strcmp(item->name, name) == 0))
		{
			return item;
		}
	}
	return NULL;
}

static void set_tag(GainDataPtr gd, rg_tag_e tag, char *value)
{
	int len = strlen(value);

	MP4ItmfItem *item = find_metadata(gd, tag);
	MP4ItmfData *data = NULL;
	bool found;
	if (item && item->dataList.size == 0)
	{
		//malformed tag with no data; remove it and write a fresh one
		MP4ItmfRemoveItem(gd->mp4File, item);
		item = NULL;
	}
	if (item)
	{
		found = TRUE;
		data = &item->dataList.elements[0];
		free(data->value);
	}
	else
	{
		found = FALSE;
		item = MP4ItmfItemAlloc("----", 1);
		item->name = strdup(RGTags[tag]);
		item->mean = strdup("com.apple.iTunes");
		data = &item->dataList.elements[0];
		data->typeCode = MP4_ITMF_BT_UTF8;
	}

	data->value = (uint8_t *)strdup(value);
	data->valueSize = len;

	if (found)
	{
		MP4ItmfSetItem(gd->mp4File, item);
	}
	else
	{
		MP4ItmfAddItem(gd->mp4File, item);
        MP4ItmfItemFree(item);
	}
}

//the lowest change a channel stream can take: its scalefactors must stay at
//0 or more, and its global_gain at 1 or more
static int fixup_lowest(GainFixupPtr gf)
{
	int lowest = -(int)gf->sf_min;
	if (lowest < 1 - (int)gf->orig_gain)
		lowest = 1 - (int)gf->orig_gain;
	return lowest;
}

static int make_gain_adjustments(GainDataPtr gd, int left, int right)
{
	//cast the file handle as MP4MetaFile, so we can modify the gain
	MP4MetaFile *mf = (MP4MetaFile *)gd->mp4File;

	unsigned long clamped = 0;
	unsigned long last_clamped = 0; //sample ids start at 1

	//loop over all global_gain fields in the track
	GainFixupPtr gf = gd->GainHead;
	while (gf)
	{
		//compute new global_gain, saturating like mp3gain does for mp3.
		//Every scalefactor in the frame moves with global_gain and must stay
		//within 0..255. global_gain itself must stay at 1 or more: 0 means
		//silence, and such a frame is never adjusted again.
		//The two streams of a jointly coded pair (M/S or intensity stereo)
		//get the same change, clamped to what both can take, so that the
		//stereo image does not change. Per-channel changes are refused for
		//such files by aac_modify_gain.
		int change = (gf->channel == 0) ? left : right;
		int lowest = fixup_lowest(gf);
		int highest = 255 - (int)gf->sf_max;
		GainFixupPtr partner = gf->joint ? gf->next : NULL;
		if (partner)
		{
			if (fixup_lowest(partner) > lowest)
				lowest = fixup_lowest(partner);
			if (255 - (int)partner->sf_max < highest)
				highest = 255 - (int)partner->sf_max;
		}
		int wanted = change;
		if (change < lowest)
			change = lowest;
		else if (change > highest)
			change = highest;
		//count frames, not channel streams
		if ((change != wanted) && (gf->sampleId != last_clamped))
		{
			clamped++;
			last_clamped = gf->sampleId;
		}

		for (int i = 0; i < (partner ? 2 : 1); i++)
		{
			uint8_t new_gain = (uint8_t)(gf->orig_gain + change);

			//update global_gain in the sample
			mf->ModifySampleByte(gd->track, gf->sampleId, new_gain, gf->sample_offset, gf->bit_offset);

			GainFixupPtr prev = gf;
			gf = gf->next;
			free(prev);
		}
	}

	gd->GainHead = NULL;

	if (clamped)
	{
		fprintf(stderr, "Warning: the gain change was limited in %lu frame(s) of %s to keep\n"
			"them valid; undo will not restore those frames exactly.\n", clamped, gd->mp4file_name);
	}

	return 0;
}

int aac_open(char *mp4_file_name, int use_temp, int preserve_timestamp, int track_index, AACGainHandle *gh)
{
    FILE* mp4_file;
    GainDataPtr gd;
    unsigned char header[8];
    size_t file_name_len;
    PreserveTimestampPtr pt = NULL;

    *gh = NULL;

    //In order to allow processed files to play on very old iPods, which are extremely sensitive to
    // file format, we always use a temp file. This runs the MP4Optimize function,
    // which rewrites the processed file in the canonical order.
    use_temp = true;

    file_name_len = strlen(mp4_file_name);
    if ((file_name_len >= 5) && (strcmp(mp4_file_name + file_name_len - 4, ".m4p") == 0))
    {
        fprintf(stderr, "Error: DRM protected file %s is not supported.\n", mp4_file_name);
        return 1;
    }

    mp4_file = fopen(mp4_file_name, "rb");
    if (!mp4_file)
    {
        //caller's responsibility to give error message so we can use aac_open to test for aac file
        return 0;
    }

    size_t headerRead = fread(header, 1, 8, mp4_file);
    fclose(mp4_file);
    if (headerRead < 8 || header[4] != 'f' || header[5] != 't' || header[6] != 'y' || header[7] != 'p')
    {
        //no error - use this to tell if a file is mp3 or mp4
        return 0;
    }

    if (preserve_timestamp)
    {
        pt = new PreserveTimestamp;
        stat(mp4_file_name, &pt->savedAttributes);
    }

    gd = new GainData;
	gd->track = MP4_INVALID_TRACK_ID;
    gd->analyze = 0;
    gd->use_temp = use_temp;
    gd->open_for_write = 0;
    gd->gain_read = 0;
    gd->peak = 0;
    gd->hDecoder = NULL;
    gd->mp4File = NULL;
    gd->itmfList = NULL;
    gd->abort = 0;
    gd->sbr = 0;
    gd->preserve_timestamp = pt;
    gd->GainHead = gd->GainTail = NULL;
    gd->joint_frames = gd->sbr_units = gd->sbr_coarse = gd->sbr_bad = gd->sbr_squeezed = gd->sbr_relaxed = 0;
    gd->sbr_state = NULL;

    gd->mp4file_name = strdup(mp4_file_name);
    gd->temp_name = NULL;

    unsigned char *buffer = NULL;
    unsigned int buffer_size = 0;

	MP4SetLogCallback(&mp4v2_lib_message_func);

	MP4FileHandle fh = mp4_open_ro(gd, mp4_file_name);
	if (fh)
	{
        int num_audio_tracks = MP4GetNumberOfTracks(fh, MP4_AUDIO_TRACK_TYPE);
        if (num_audio_tracks == 0)
        {
            fprintf(stderr, "Error: File must contain at least one audio track.\n");
            gd->abort = 1;
            aac_close(gd);
            return 1;
        }

        /* Print a warning if there are multiple audio tracks */
        if (num_audio_tracks > 1)
        {
            fprintf(stderr, "File contains %d audio tracks, using track index %d. (Use -i option to override)\n", num_audio_tracks, track_index);
        }

		/* Find the audio track given by track_index.  Store in GainData struct. */
		gd->track = MP4FindTrackId(fh, track_index, MP4_AUDIO_TRACK_TYPE);
        if (gd->track == MP4_INVALID_TRACK_ID)
        {
            fprintf(stderr, "Error: Audio track index %d is not found in file.\n", track_index);
            gd->abort = 1;
            aac_close(gd);
            return 1;
        }

		//check for Apple Lossless
		if (MP4HaveTrackAtom(fh, gd->track, "mdia.minf.stbl.stsd.alac"))
		{
			fprintf(stderr, "Error: Apple Lossless files are not supported.\n");
			gd->abort = 1;
            aac_close(gd);
            return 1;
		}

        MP4GetTrackESConfiguration(fh, gd->track, (uint8_t**)(&buffer), (uint32_t*)(&buffer_size));
	} else {
        fprintf(stderr, "Error opening file: %s\n", gd->mp4file_name);
        gd->abort = 1;
        aac_close(gd);
        return 1;
	}

    NeAACDecHandle hDecoder;
    NeAACDecConfigurationPtr config;
    mp4AudioSpecificConfig mp4ASC;

    hDecoder = gd->hDecoder = NeAACDecOpen();

    /* Set configuration */
    config = NeAACDecGetCurrentConfiguration(hDecoder);
    config->outputFormat = FAAD_FMT_DOUBLE;
    config->downMatrix = 0;
    NeAACDecSetConfiguration(hDecoder, config);

    if (NeAACDecInit2(hDecoder, buffer, buffer_size,
                    &gd->samplerate, &gd->channels) < 0)
    {
        /* If some error initializing occurred, skip the file */
        if (buffer)
            free(buffer);
        fprintf(stderr, "Error: file format not recognized.\n");
        gd->abort = 1;
        aac_close(gd);
        return 1;
    }

    unsigned char object_type = 0;
    int walk_rc = aac_walk_config_asc(&gd->walk_cfg, buffer, buffer_size, &object_type);
    memset(&mp4ASC, 0, sizeof(mp4ASC));
    if (NeAACDecAudioSpecificConfig(buffer, buffer_size, &mp4ASC) < 0)
        walk_rc = AAC_WALK_ERR_END_OF_DATA;
    free(buffer);

    //HE-AAC files can be analyzed, but not adjusted: see aac_modify_gain
    if (mp4ASC.sbr_present_flag == 1)
        gd->sbr = 1;

    if (walk_rc)
    {
        if (walk_rc == AAC_WALK_ERR_OBJECT_TYPE)
            fprintf(stderr, "Error: AAC object type %d is not supported; only AAC LC, Main and LTP are.\n",
                object_type);
        else
            fprintf(stderr, "Error: file format not recognized.\n");
        gd->abort = 1;
        aac_close(gd);
        return 1;
    }

    *gh = gd;
    return 0;
}

unsigned int aac_get_sample_rate(AACGainHandle gh)
{
    GainDataPtr gd = (GainDataPtr)gh;

    return gd->samplerate;
}

int aac_compute_gain(AACGainHandle gh, rg_t *peak, unsigned char *min_gain, 
                     unsigned char *max_gain, ProgressCallback reportProgress)
{
    int rc = 0;
    GainDataPtr gd = (GainDataPtr)gh;

    if (!gd->gain_read || !gd->analyze)
    {
	    gd->analyze = 1;
        gd->peak = 0;
        gd->min_gain = 255;
        gd->max_gain = 0;
        rc = parse_mp4_file(gd, reportProgress, 1);
        gd->gain_read = 1;
    }
    if (peak)
    {
        *peak = gd->peak * 32768.0;
    }
    if (min_gain)
        *min_gain = gd->min_gain;
    if (max_gain)
        *max_gain = gd->max_gain;
    
    return rc;
}

int aac_compute_peak(AACGainHandle gh, rg_t *peak, unsigned char *min_gain,
                     unsigned char *max_gain, ProgressCallback reportProgress)
{
    int rc = 0;
    GainDataPtr gd = (GainDataPtr)gh;

    if (!gd->gain_read || !gd->analyze)
    {
		gd->analyze = 1;
        gd->peak = 0;
        gd->min_gain = 255;
        gd->max_gain = 0;
        rc = parse_mp4_file(gd, reportProgress, 0);
        gd->gain_read = 1;
    }
    if (peak)
    {
        *peak = gd->peak * 32768.0;
    }
    if (min_gain)
        *min_gain = gd->min_gain;
    if (max_gain)
        *max_gain = gd->max_gain;
    
    return rc;
}

//round a change toward zero to an even number of 1.5 dB steps
static int round_even(int change)
{
    return (change >= 0) ? (change & ~1) : -((-change) & ~1);
}

//Apply a gain change to an HE-AAC file: walk every access unit again and
//rewrite its global_gain fields and SBR envelopes in place.
static int modify_gain_sbr(GainDataPtr gd, int left, int right)
{
    if (left != right)
    {
        fprintf(stderr, "Error: individual channel adjustments are not supported on\n"
            "HE-AAC (SBR) files.\n");
        gd->abort = 1;
        return 1;
    }
    if (gd->sbr_bad)
    {
        fprintf(stderr, "Error: %lu frame(s) of %s have SBR data aacgain cannot read;\n"
            "the gain was not changed.\n", gd->sbr_bad, gd->mp4file_name);
        gd->abort = 1;
        return 1;
    }

    int change = left;
    //3 dB envelopes can only move in steps of 3 dB
    if (gd->sbr_coarse && (change & 1))
    {
        int rounded = round_even(change);
        fprintf(stderr, "Warning: HE-AAC gain changes are made in 3 dB steps; using %+.1f dB\n"
            "instead of %+.1f dB for %s.\n", rounded * 1.5, change * 1.5, gd->mp4file_name);
        change = rounded;
    }
    if (change == 0)
        return 0;

    prepare_to_write(gd);
    MP4MetaFile *mf = (MP4MetaFile *)gd->mp4File;
    unsigned long numSamples = MP4GetTrackNumberOfSamples(gd->mp4File, gd->track);
    unsigned long clamped = 0;
    GainFixupPtr gf = gd->GainHead;

    aac_walk_reset_sbr(gd);
    for (unsigned long sampleId = 1; sampleId <= numSamples; sampleId++)
    {
        //the change this frame can take: every scalefactor must stay within
        //0..255 and global_gain at 1 or more
        int lowest = -255, highest = 255;
        for (; gf && gf->sampleId < sampleId; gf = gf->next)
            ;
        for (; gf && gf->sampleId == sampleId; gf = gf->next)
        {
            int lo = -(int)gf->sf_min;
            if (lo < 1 - (int)gf->orig_gain)
                lo = 1 - (int)gf->orig_gain;
            if (lo > lowest)
                lowest = lo;
            if (255 - (int)gf->sf_max < highest)
                highest = 255 - (int)gf->sf_max;
        }
        int frame_change = change;
        if (frame_change < lowest)
            frame_change = lowest;
        if (frame_change > highest)
            frame_change = highest;
        if (gd->sbr_coarse)
            frame_change = round_even(frame_change);
        if (frame_change != change)
            clamped++;

        unsigned char *buffer = NULL;
        unsigned int buffer_size = 0;
        if (!MP4ReadSample(gd->mp4File, gd->track, sampleId, (uint8_t **)&buffer, (uint32_t *)&buffer_size))
        {
            fprintf(stderr, "Error: Reading sample from MP4 file failed.\n");
            gd->abort = 1;
            return 1;
        }
        gd->sampleId = sampleId;
        int err = aac_walk_rewrite(gd, &gd->walk_cfg, buffer, buffer_size, frame_change);
        if (err && err != AAC_WALK_ERR_SCALEFACTOR)
        {
            free(buffer);
            if (err == AAC_WALK_ERR_SBR)
                fprintf(stderr, "Error: the SBR data of frame %lu of %s cannot be rewritten for\n"
                    "this gain change; the file was not changed.\n", sampleId, gd->mp4file_name);
            else
                fprintf(stderr, "Error: invalid file format %s, code=%d\n", gd->mp4file_name, err);
            gd->abort = 1;
            return 1;
        }
        bool ok = mf->ReplaceSample(gd->track, sampleId, buffer, buffer_size);
        free(buffer);
        if (!ok)
        {
            fprintf(stderr, "Error: unable to write frame %lu of %s.\n", sampleId, gd->mp4file_name);
            gd->abort = 1;
            return 1;
        }
    }

    aac_walk_free(gd);
    gd->gain_read = 0;
    if (gd->sbr_squeezed || gd->sbr_relaxed)
    {
        fprintf(stderr, "Warning: the high band of %lu frame(s) of %s was changed by up to 3 dB\n"
            "more or less than the gain, to fit the frame's SBR data in place.\n",
            gd->sbr_squeezed + gd->sbr_relaxed, gd->mp4file_name);
    }

    if (clamped)
    {
        fprintf(stderr, "Warning: the gain change was limited in %lu frame(s) of %s to keep\n"
            "them valid; undo will not restore those frames exactly.\n", clamped, gd->mp4file_name);
    }
    return 0;
}

int aac_modify_gain(AACGainHandle gh, int left, int right,
                    ProgressCallback reportProgress)
{
	GainDataPtr gd = (GainDataPtr)gh;
    int rc = 0;

	if ((gd->channels != 2) && (left != right))
    {
        fprintf(stderr, "Error: individual channel adjustments are only supported on\n"
            "2-channel (stereo) files.\n");
        gd->abort = 1;
        return -1;
    }

    if (!gd->gain_read)
    {
        gd->analyze = 0;
        rc = parse_mp4_file(gd, reportProgress, 0);
        gd->gain_read = 1;
        if (rc)
        {
            gd->abort = 1;
            return rc;
        }
    }

    //With M/S stereo the two channel streams carry the sum and difference
    //of the channels, and intensity stereo bands copy the left channel:
    //their global_gains can't change one channel's level on its own.
    //mp3gain refuses joint stereo MP3 files the same way.
    if ((left != right) && gd->joint_frames && !gd->sbr)
    {
        fprintf(stderr, "Error: can't adjust a single channel of %s: %lu of its frames use\n"
            "joint stereo coding (M/S or intensity stereo), which mixes the two channels.\n",
            gd->mp4file_name, gd->joint_frames);
        gd->abort = 1;
        return 1;
    }

    //SBR rebuilds the high band from absolute energy levels, which must
    //move with global_gain
    if (gd->sbr)
        return modify_gain_sbr(gd, left, right);

    //gains that would leave 1..255 are clamped by make_gain_adjustments
    prepare_to_write(gd);

    make_gain_adjustments(gd, left, right);

    return rc;
}

int aac_set_tag_float(AACGainHandle gh, rg_tag_e tag, rg_t value)
{
    GainDataPtr gd = (GainDataPtr)gh;
    prepare_to_write(gd);

	//format the value
    char vstr[32];
    sprintf(vstr, "%-.2f", value);

	set_tag(gd, tag, vstr);
    return 0;
}

int aac_get_tag_float(AACGainHandle gh, rg_tag_e tag, rg_t *value)
{
    GainDataPtr gd = (GainDataPtr)gh;
    MP4ItmfItem *item = find_metadata(gd, tag);
    if (item && item->dataList.size > 0 && item->dataList.elements[0].value)
    {
		MP4ItmfData *data = &item->dataList.elements[0];

		//null terminate the value
		char buf[128];
		memset(buf, 0, sizeof(buf));
		memcpy(buf, data->value, min(data->valueSize, sizeof(buf)-1));

		sscanf(buf, "%lf", value);
        return 0;
    }

    return 1;
}

int aac_set_tag_int_2(AACGainHandle gh, rg_tag_e tag, int p1, int p2)
{
    GainDataPtr gd = (GainDataPtr)gh;
    prepare_to_write(gd);

    char vstr[128];
    sprintf(vstr, "%d,%d", p1, p2);
   
	set_tag(gd, tag, vstr);

    return 0;
}

int aac_get_tag_int_2(AACGainHandle gh, rg_tag_e tag, int *p1, int *p2)
{
    GainDataPtr gd = (GainDataPtr)gh;
    MP4ItmfItem *item = find_metadata(gd, tag);
	if (item && item->dataList.size > 0 && item->dataList.elements[0].value)
    {
		MP4ItmfData *data = &item->dataList.elements[0];

		//null terminate the value
		char buf[128];
		memset(buf, 0, sizeof(buf));
		memcpy(buf, data->value, min(data->valueSize, sizeof(buf)-1));

		sscanf(buf, "%d,%d", p1, p2);
        return 0;
    }

    return 1;
}

int aac_clear_rg_tags(AACGainHandle gh)
{
    GainDataPtr gd = (GainDataPtr)gh;
    prepare_to_write(gd);
    uint32_t i;

    for (i=0; i<num_rg_tags; i++)
    {
        MP4ItmfItem *item = find_metadata(gd, (rg_tag_e)i);
		if (item)
		{
			MP4ItmfRemoveItem(gd->mp4File, item);
		}
    }

    return 0;
}

int aac_close(AACGainHandle gh)
{
    GainDataPtr gd = (GainDataPtr)gh;
    int rc = 0;
    PreserveTimestampPtr pt = (PreserveTimestampPtr)gd->preserve_timestamp;
    const char *temp_name = NULL;

    //close the faad decoder if open
    if (gd->hDecoder)
    {
        NeAACDecClose(gd->hDecoder);
        gd->hDecoder = NULL;
    }

    //delete the gain change lists and SBR state if present
    aac_walk_free(gd);

    if (gd->mp4File)
    {
        if (gd->use_temp && gd->temp_name)
            temp_name = temp_file_name(gd->mp4file_name);

        mp4_close(gd);
    }

    if (temp_name)
    {
        if (!gd->abort)
        {
            //use MP4Optimize to undo the wasted space created by MP4File::Modify
            //send optimize output to a temp file "just in case"
            if(MP4Optimize(gd->temp_name, temp_name)){
                //move the optimized file over the original
#ifdef WIN32
                //rename() on Windows does not replace an existing file
                rc = remove(gd->mp4file_name);
                if (rc == 0)
                    rc = rename(temp_name, gd->mp4file_name);
#else
                //rename() replaces the original atomically, so it is never lost
                rc = rename(temp_name, gd->mp4file_name);
#endif
                if (rc)
                {
                    fprintf(stderr, "Error: attempt to create file %s failed. Your output file is named %s\n",
                        gd->mp4file_name, temp_name);
                    rc = 1;
                }
            }
            else{
                //Optimize failed, keep the originals and remove temp files.
                //The unoptimized temp file does not play in the app I tried it with, so you will not want it anyway.
                fprintf(stderr, "Error: attempt to optimize file %s failed. The file was not modified.\n", gd->mp4file_name);
                remove(temp_name); //Probably does not exist, but no harm in trying to remove it.
                rc = 1;
            }
        }
        free((void*)temp_name);
        remove(gd->temp_name);
        free((void*)gd->temp_name);
    }

    if (pt)
    {
        if (!gd->abort)
        {
			struct utimbuf setTime;	
			
			setTime.actime = pt->savedAttributes.st_atime;
			setTime.modtime = pt->savedAttributes.st_mtime;
			utime(gd->mp4file_name, &setTime);
        }
        delete pt;
    }

    free(gd->mp4file_name);
    delete gd;

    return rc;
}
