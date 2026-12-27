#pragma once
/* The file decoders of miniaudio (plan F17 Task 3). miniaudio.h declares them only inside its implementation, and its public
   ma_decoder hides what we need: whether an MP3 file names its length (else asking reads the whole file) and the encoding of a WAV
   file. Bodies in miniaudio_impl.c. */
#include "Miniaudio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct eng_ma_file {
    void* user;
    ma_uint64 size;
    size_t (*read)(void* user, void* out, size_t bytes);
    ma_bool32 (*seek)(void* user, ma_int64 offset, int whence); /* 0 = start, 1 = here, 2 = end; MA_FALSE outside the file */
    ma_int64 (*tell)(void* user);
} eng_ma_file;

typedef enum eng_ma_kind { ENG_MA_WAV, ENG_MA_FLAC, ENG_MA_MP3 } eng_ma_kind;

typedef struct eng_ma_info {
    ma_uint64 frames; /* as the header says; 0 = it does not say */
    ma_uint32 channels;
    ma_uint32 sampleRate;
} eng_ma_info;

typedef struct eng_ma_decoder eng_ma_decoder;

/* MA_SUCCESS, MA_INVALID_FILE (damaged, or another format), MA_FORMAT_NOT_SUPPORTED (a WAV file with an unknown encoding) or
   MA_OUT_OF_MEMORY. */
ma_result eng_ma_open(eng_ma_kind kind, const eng_ma_file* file, const ma_allocation_callbacks* allocations, eng_ma_info* info,
                      eng_ma_decoder** decoder);
ma_uint64 eng_ma_read(eng_ma_decoder* decoder, float* interleaved, ma_uint64 frames);
ma_bool32 eng_ma_seek(eng_ma_decoder* decoder, ma_uint64 frame);
void eng_ma_close(eng_ma_decoder* decoder); /* null: nothing */

#ifdef __cplusplus
}
#endif
