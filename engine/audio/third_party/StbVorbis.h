#pragma once
/* The only way to stb_vorbis (plan F17 Task 3). Files are hostile and stb_vorbis 1.25 has holes that its public functions leave
   open; stb_vorbis_impl.c names and closes them. Every function here works on one decoder, for one thread at a time. */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct stb_vorbis eng_vorbis;

typedef struct eng_vorbis_info {
    uint64_t frames; /* 0 = the file does not say */
    uint32_t channels;
    uint32_t sampleRate;
} eng_vorbis_info;

/* `data` outlives the decoder. Null: `error` is a STBVorbisError. */
eng_vorbis* eng_vorbis_open(const unsigned char* data, int size, eng_vorbis_info* info, int* error);
int eng_vorbis_read(eng_vorbis* decoder, uint32_t channels, float* interleaved, int frames); /* 0 to `frames`; 0 = the end */
int eng_vorbis_seek(eng_vorbis* decoder, uint64_t frame);                                    /* 0 = no such frame */
void eng_vorbis_close(eng_vorbis* decoder);                                                  /* null: nothing */

#ifdef __cplusplus
}
#endif
