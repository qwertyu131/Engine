/* miniaudio 0.11.26, once per variant of the library (plan F17 Task 1), and the way to its file decoders (Task 3). On iOS it is
   Objective-C: miniaudio_impl.m. */
#define MINIAUDIO_IMPLEMENTATION
#include "Miniaudio.h"

#include "MiniaudioDecoders.h"

#if defined(MA_HAS_AAUDIO)
/* Id 0 is AAUDIO_UNSPECIFIED: Android chooses the device, and moves it. */
static ma_device_info eng_ma_android_output = {.id = {.aaudio = 0}, .name = ENG_MA_ANDROID_OUTPUT, .isDefault = MA_TRUE};
static ma_device_info eng_ma_android_input = {.id = {.aaudio = 0}, .name = "Default microphone (Android)", .isDefault = MA_TRUE};

ma_result eng_ma_get_devices(ma_context* context, ma_device_info** outputs, ma_uint32* outputCount, ma_device_info** inputs,
                             ma_uint32* inputCount) {
    (void)context;
    *outputs = &eng_ma_android_output;
    *inputs = &eng_ma_android_input;
    *outputCount = *inputCount = 1;
    return MA_SUCCESS;
}
#elif !defined(MA_NO_DEVICE_IO) && !ENG_AUDIO_IOS
ma_result eng_ma_get_devices(ma_context* context, ma_device_info** outputs, ma_uint32* outputCount, ma_device_info** inputs,
                             ma_uint32* inputCount) {
    return ma_context_get_devices(context, outputs, outputCount, inputs, inputCount);
}
#endif

struct eng_ma_decoder {
    eng_ma_kind kind;
    eng_ma_file file;
    ma_allocation_callbacks allocations;
    ma_uint64 frames;
    union {
        ma_dr_wav wav;
        ma_dr_flac* flac;
        ma_dr_mp3 mp3;
    } u;
};

static size_t eng_ma_on_read(void* user, void* out, size_t bytes) {
    const eng_ma_file* file = (const eng_ma_file*)user;
    return file->read(file->user, out, bytes);
}
static ma_bool32 eng_ma_on_tell(void* user, ma_int64* position) {
    const eng_ma_file* file = (const eng_ma_file*)user;
    *position = file->tell(file->user);
    return MA_TRUE;
}
/* The three decoders have the same enumeration under three names. */
static ma_bool32 eng_ma_on_seek_wav(void* user, int offset, ma_dr_wav_seek_origin origin) {
    const eng_ma_file* file = (const eng_ma_file*)user;
    return file->seek(file->user, offset, origin == MA_DR_WAV_SEEK_SET ? 0 : origin == MA_DR_WAV_SEEK_CUR ? 1 : 2);
}
static ma_bool32 eng_ma_on_seek_flac(void* user, int offset, ma_dr_flac_seek_origin origin) {
    const eng_ma_file* file = (const eng_ma_file*)user;
    return file->seek(file->user, offset, origin == MA_DR_FLAC_SEEK_SET ? 0 : origin == MA_DR_FLAC_SEEK_CUR ? 1 : 2);
}
static ma_bool32 eng_ma_on_seek_mp3(void* user, int offset, ma_dr_mp3_seek_origin origin) {
    const eng_ma_file* file = (const eng_ma_file*)user;
    return file->seek(file->user, offset, origin == MA_DR_MP3_SEEK_SET ? 0 : origin == MA_DR_MP3_SEEK_CUR ? 1 : 2);
}

static ma_bool32 eng_ma_wav_supported(const ma_dr_wav* wav) { /* else reading gives nothing, without an error */
    switch (wav->translatedFormatTag) {
    case MA_DR_WAVE_FORMAT_PCM:
    case MA_DR_WAVE_FORMAT_ADPCM:
    case MA_DR_WAVE_FORMAT_DVI_ADPCM:
    case MA_DR_WAVE_FORMAT_ALAW:
    case MA_DR_WAVE_FORMAT_MULAW:
        return MA_TRUE;
    case MA_DR_WAVE_FORMAT_IEEE_FLOAT:
        return wav->bitsPerSample == 32 || wav->bitsPerSample == 64;
    default:
        return MA_FALSE;
    }
}

/* The count of frames in the header (chunks "fact" and "ds64") may be anything; the file has at most this. */
static ma_uint64 eng_ma_wav_frames(ma_dr_wav* wav, ma_uint64 fileSize) {
    const ma_uint64 bytes = ma_min(wav->dataChunkDataSize, fileSize);
    const ma_bool32 halfBytes = wav->translatedFormatTag == MA_DR_WAVE_FORMAT_ADPCM || /* 4 bits per sample */
                                wav->translatedFormatTag == MA_DR_WAVE_FORMAT_DVI_ADPCM;
    return ma_min(wav->totalPCMFrameCount, halfBytes ? bytes * 2 : bytes / ma_dr_wav_get_bytes_per_pcm_frame(wav));
}

ma_result eng_ma_open(eng_ma_kind kind, const eng_ma_file* file, const ma_allocation_callbacks* allocations, eng_ma_info* info,
                      eng_ma_decoder** decoder) {
    eng_ma_decoder* d = (eng_ma_decoder*)ma_calloc(sizeof(*d), allocations);
    ma_result result = MA_INVALID_FILE;
    *decoder = NULL;
    if (d == NULL) {
        return MA_OUT_OF_MEMORY;
    }
    d->kind = kind;
    d->file = *file;
    d->allocations = *allocations;
    switch (kind) {
    case ENG_MA_WAV:
        if (ma_dr_wav_init(&d->u.wav, eng_ma_on_read, eng_ma_on_seek_wav, eng_ma_on_tell, &d->file, allocations)) {
            result = MA_SUCCESS;
            info->frames = eng_ma_wav_frames(&d->u.wav, d->file.size);
            info->channels = d->u.wav.channels;
            info->sampleRate = d->u.wav.sampleRate;
            if (!eng_ma_wav_supported(&d->u.wav)) {
                ma_dr_wav_uninit(&d->u.wav);
                result = MA_FORMAT_NOT_SUPPORTED;
            }
        }
        break;
    case ENG_MA_FLAC:
        d->u.flac = ma_dr_flac_open(eng_ma_on_read, eng_ma_on_seek_flac, eng_ma_on_tell, &d->file, allocations);
        if (d->u.flac != NULL) {
            result = MA_SUCCESS;
            info->frames = d->u.flac->totalPCMFrameCount;
            info->channels = d->u.flac->channels;
            info->sampleRate = d->u.flac->sampleRate;
        }
        break;
    case ENG_MA_MP3:
        if (ma_dr_mp3_init(&d->u.mp3, eng_ma_on_read, eng_ma_on_seek_mp3, eng_ma_on_tell, NULL, &d->file, allocations)) {
            result = MA_SUCCESS;
            /* Without an "Info" frame, ma_dr_mp3_get_pcm_frame_count would read the whole file. */
            info->frames = d->u.mp3.totalPCMFrameCount != MA_UINT64_MAX ? ma_dr_mp3_get_pcm_frame_count(&d->u.mp3) : 0;
            info->channels = d->u.mp3.channels;
            info->sampleRate = d->u.mp3.sampleRate;
        }
        break;
    }
    if (result != MA_SUCCESS) {
        ma_free(d, allocations);
        return result;
    }
    d->frames = info->frames;
    *decoder = d;
    return MA_SUCCESS;
}

ma_uint64 eng_ma_read(eng_ma_decoder* d, float* interleaved, ma_uint64 frames) {
    switch (d->kind) {
    case ENG_MA_WAV: return ma_dr_wav_read_pcm_frames_f32(&d->u.wav, frames, interleaved);
    case ENG_MA_FLAC: return ma_dr_flac_read_pcm_frames_f32(d->u.flac, frames, interleaved);
    default: return ma_dr_mp3_read_pcm_frames_f32(&d->u.mp3, frames, interleaved);
    }
}

ma_bool32 eng_ma_seek(eng_ma_decoder* d, ma_uint64 frame) {
    if (d->frames != 0 && frame > d->frames) { /* they would go to the end and report success */
        return MA_FALSE;
    }
    switch (d->kind) {
    case ENG_MA_WAV: return ma_dr_wav_seek_to_pcm_frame(&d->u.wav, frame);
    case ENG_MA_FLAC: return ma_dr_flac_seek_to_pcm_frame(d->u.flac, frame);
    default: return ma_dr_mp3_seek_to_pcm_frame(&d->u.mp3, frame);
    }
}

void eng_ma_close(eng_ma_decoder* d) {
    if (d == NULL) {
        return;
    }
    {
        const ma_allocation_callbacks allocations = d->allocations;
        switch (d->kind) {
        case ENG_MA_WAV: ma_dr_wav_uninit(&d->u.wav); break;
        case ENG_MA_FLAC: ma_dr_flac_close(d->u.flac); break;
        default: ma_dr_mp3_uninit(&d->u.mp3); break;
        }
        ma_free(d, &allocations);
    }
}
