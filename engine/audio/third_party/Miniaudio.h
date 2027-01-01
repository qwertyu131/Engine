#pragma once
// The only way to include miniaudio.h (plan F17): its structures depend on these switches, so the implementation file and every
// user need the same ones. ENG_AUDIO_TEST_BACKENDS=1 (engine_audio_test) leaves only the backend without hardware.
#if ENG_AUDIO_TEST_BACKENDS
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_NULL
#endif
#if defined(__EMSCRIPTEN__) // the devices of a browser are web/WebBackend.cpp; miniaudio decodes and converts
#define MA_NO_DEVICE_IO
#endif
#if defined(__ANDROID__) // every version that the engine runs on has AAudio (API 26)
#define MA_NO_OPENSL
#endif
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MA_NO_ENCODING
#include <miniaudio.h>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
#define ENG_AUDIO_IOS 1
#else
#define ENG_AUDIO_IOS 0
#endif

#define ENG_MA_ANDROID_OUTPUT "Default output (Android)"

#ifdef __cplusplus
extern "C" {
#endif
#ifndef MA_NO_DEVICE_IO
/* ma_context_get_devices, from any thread: on iOS it leaves objects behind that need an autorelease pool. On Android it is a list of
   our own, the default output and the default microphone: AAudio has no list, and miniaudio looks for a default device by opening one,
   the microphone too. */
ma_result eng_ma_get_devices(ma_context* context, ma_device_info** outputs, ma_uint32* outputCount, ma_device_info** inputs,
                             ma_uint32* inputCount);
#endif
#if ENG_AUDIO_IOS
/* Of a device that ma_device_init has made. Its object listens to the audio session: it stops the device in an interruption, and it can
   run on another thread while the device is closed. SessionIos.mm listens instead. */
void eng_ma_ios_remove_observer(ma_device* device);
#endif
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace eng::audio {

// For every ma_* configuration that takes allocation callbacks. The test program puts counting ones here before it makes an Audio;
// else they are malloc, realloc and free.
ma_allocation_callbacks& miniaudioAllocations() noexcept;

} // namespace eng::audio
#endif
