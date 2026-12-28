/* stb_vorbis 1.25 (plan F17 Task 1), and the functions of StbVorbis.h, which close its holes from outside (Task 3): the pinned file
   is not edited. It reads from memory only; the engine opens the files. */
#define STB_VORBIS_NO_STDIO
/* Nobody reads the comments, and the reader trusts their lengths: a file of 60 bytes can ask for 2 GB. */
#define STB_VORBIS_NO_COMMENTS
/* Not used: float samples only, and never a whole file by its own functions. */
#define STB_VORBIS_NO_INTEGER_CONVERSION
#define STB_VORBIS_NO_PUSHDATA_API

/* A file can reach some of its assertions (a seek into a packet that is shorter than its head): no reason to end the program. Without
   them the seek fails, or lands at another place of the same buffers; eng_vorbis_seek checks what is left. */
#ifndef NDEBUG
#define NDEBUG
#endif

/* The code books of a file of 17 KB can ask for 700 MB. Every malloc of stb_vorbis is in a function with the decoder `f`, which
   counts what it has asked for; above the limit the file is an error (VORBIS_outofmem). Measured need of files of libvorbis
   (best quality, 2 to 8 channels, 44100 and 96000 Hz): 0.8 MB at most. */
#include <stdlib.h>
#if defined(_MSC_VER) || defined(__MINGW32__)
#include <malloc.h>
#endif
#define ENG_VORBIS_MEMORY (8u << 20)
#define malloc(size) ((size) > ENG_VORBIS_MEMORY || f->setup_memory_required > ENG_VORBIS_MEMORY ? NULL : (malloc)(size))
#include <stb_vorbis.c>
#undef malloc

#include "StbVorbis.h"

/* What decoding one block needs beside the setup. The file sets it with the part size of its residues: 8 channels with 8192 frames
   per block need 64 KB with the 32 of libvorbis, 2 MB with 1. */
#define ENG_VORBIS_TEMP_MEMORY (1u << 20)

/* stb_vorbis takes this memory from the stack (alloca), as much as the file wants, unless the decoder has a buffer. The buffer comes
   after the setup, which knows the exact size (temp_memory_required) and needs none itself. So the setup keeps its mallocs, whose
   ends an address sanitizer watches. */
static int eng_vorbis_temp(stb_vorbis* f) {
    const unsigned size = (f->temp_memory_required + 7u) & ~7u;
    if (f->temp_memory_required > ENG_VORBIS_TEMP_MEMORY || (f->alloc.alloc_buffer = (char*)calloc(size, 1)) == NULL) {
        return 0;
    }
    f->alloc.alloc_buffer_length_in_bytes = (int)size;
    f->setup_offset = 0;
    f->temp_offset = (int)size;
    return 1;
}

/* A sparse code book without a used entry has no table, but decoding reads the entry before its first one, which says "no value". */
static int eng_vorbis_empty_books(stb_vorbis* f) {
    for (int i = 0; i < f->codebook_count; ++i) {
        Codebook* book = f->codebooks + i;
        if (book->sparse && book->sorted_values == NULL) {
            int* values = (int*)malloc(sizeof(int));
            if (values == NULL) {
                return 0;
            }
            values[0] = -1;
            book->sorted_values = values + 1; /* vorbis_deinit frees [-1] */
        }
    }
    return 1;
}

/* stb_vorbis looks for pages by their checksum, from every "OggS" in the file: a seek among 1.5 MB of them took 20 seconds. The two functions that
   follow go from page to page instead, as decoding does, so its search (vorbis_find_page) never runs. */
#define ENG_VORBIS_MAX_TIME ((int64)1 << 50) /* the limit of start_page */

/* 0: no whole page starts there. */
static int eng_vorbis_page(const stb_vorbis* f, int64 at, ProbedPage* page) {
    const int64 left = f->stream_len - at;
    uint8* p = f->stream_start + at;
    int64 size = 27;
    if (left < 27 || memcmp(p, ogg_page_header, 4) != 0 || left < 27 + p[26]) {
        return 0;
    }
    size += p[26];
    for (int i = 0; i < p[26]; ++i) {
        size += p[27 + i];
    }
    if (left < size) {
        return 0;
    }
    page->page_start = at;
    page->page_end = at + size;
    page->last_decoded_sample = (int64)get64raw(p + 6); /* -1: no packet ends here */
    return 1;
}

/* The time of the last page, which nobody else checks. A negative one makes a read return more frames than it was asked for, and
   with 0 every read looks for the last page again. */
static void eng_vorbis_length(stb_vorbis* f) {
    ProbedPage page;
    int64 length = SAMPLE_unknown;
    for (int64 at = f->p_first.page_start; eng_vorbis_page(f, at, &page); at = page.page_end) {
        if (page.last_decoded_sample != -1) {
            length = page.last_decoded_sample;
        }
        if (f->stream_start[at + 5] & PAGEFLAG_last_page) {
            break;
        }
    }
    f->total_samples = length > 0 && length < ENG_VORBIS_MAX_TIME ? length : SAMPLE_unknown;
}

/* Does the last packet that ends on this page start on it too? Decoding can begin there. */
static int eng_vorbis_can_start(const stb_vorbis* f, const ProbedPage* page) {
    const uint8* p = f->stream_start + page->page_start;
    int i = p[26] - 1;
    while (i >= 0 && p[27 + i] == 255) {
        --i;
    }
    if (i < 0) { /* no packet ends here, whatever its time says */
        return 0;
    }
    while (i > 0 && p[27 + i - 1] == 255) {
        --i;
    }
    return i > 0 || !(p[5] & PAGEFLAG_continued_packet);
}

/* seek_to_sample_coarse starts at p_first when p_last follows it at once, and at the start of the file when p_first is late enough.
   So this gives it the last page before the frame. */
static void eng_vorbis_seek_page(stb_vorbis* f, int64 frame) {
    const int64 limit = frame - ((f->blocksize_1 - f->blocksize_0) >> 2);
    ProbedPage page, best = f->p_first;
    best.last_decoded_sample = ENG_VORBIS_MAX_TIME;
    for (int64 at = f->p_first.page_start; eng_vorbis_page(f, at, &page); at = page.page_end) {
        if (page.last_decoded_sample >= limit) {
            break;
        }
        if (page.last_decoded_sample >= 0 && eng_vorbis_can_start(f, &page)) {
            best = page;
        }
    }
    f->p_first = best;
    f->p_last.page_start = best.page_end;
    f->p_last.last_decoded_sample = ENG_VORBIS_MAX_TIME;
}

void eng_vorbis_close(eng_vorbis* f) {
    if (f != NULL) {
        void* temp = f->alloc.alloc_buffer;
        f->alloc.alloc_buffer = NULL; /* else nothing is freed */
        stb_vorbis_close(f);
        free(temp);
    }
}

eng_vorbis* eng_vorbis_open(const unsigned char* data, int size, eng_vorbis_info* info, int* error) {
    /* As stb_vorbis_open_memory, which decodes the first block at once. */
    stb_vorbis p;
    stb_vorbis* f = NULL;
    vorbis_init(&p, NULL);
    p.stream = p.stream_start = (uint8*)data;
    p.stream_end = p.stream + size;
    p.stream_len = (uint32)size;
    if (start_decoder(&p)) {
        p.error = VORBIS_outofmem; /* the only reason below */
        f = vorbis_alloc(&p);
    }
    if (f == NULL) {
        *error = p.error;
        vorbis_deinit(&p);
        return NULL;
    }
    *f = p;
    f->error = VORBIS__no_error;
    if (!eng_vorbis_temp(f) || !eng_vorbis_empty_books(f)) {
        *error = VORBIS_outofmem;
        eng_vorbis_close(f);
        return NULL;
    }
    vorbis_pump_first_frame(f);

    eng_vorbis_length(f);
    info->frames = f->total_samples == SAMPLE_unknown ? 0 : (uint64_t)f->total_samples;
    info->channels = (uint32_t)f->channels;
    info->sampleRate = f->sample_rate;
    *error = VORBIS__no_error;
    return f;
}

int eng_vorbis_read(eng_vorbis* f, uint32_t channels, float* interleaved, int frames) {
    return stb_vorbis_get_samples_float_interleaved(f, (int)channels, interleaved, frames * (int)channels);
}

int eng_vorbis_seek(eng_vorbis* f, uint64_t frame) {
    const ProbedPage first = f->p_first;
    int found;
    if (frame == 0) {
        return stb_vorbis_seek_start(f);
    }
    if (f->total_samples == SAMPLE_unknown || frame >= (uint64_t)f->total_samples) {
        return 0;
    }
    eng_vorbis_seek_page(f, (int64)frame);
    found = stb_vorbis_seek64(f, (int64)frame);
    f->p_first = first;
    /* It goes to a place in the next block without a look whether that block could be decoded and is long enough. */
    if (!found || f->channel_buffer_start < 0 || f->channel_buffer_start > f->channel_buffer_end) {
        f->channel_buffer_start = f->channel_buffer_end = 0;
        return 0;
    }
    return 1;
}
