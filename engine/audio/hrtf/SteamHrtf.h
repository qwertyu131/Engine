#pragma once
// Sound for headphones with Steam Audio (plan F17 Task 15), only in a build with ENG_AUDIO_HRTF=ON: the HRTF (how the head and the
// ears change a sound from each direction) and the rt::IBinaural that apply it, one for each voice.
#include "audio/rt/Spatial.h"

#include <engine/Result.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace eng::audio {

// All functions are for the control side; the callback calls rt::IBinaural::process only, on one thread at a time.
class SteamHrtf {
public:
    static Result<std::unique_ptr<SteamHrtf>> create(uint32_t sampleRate); // 24000, 44100 or 48000: the rates of the HRTF
    ~SteamHrtf();                                                          // frees all, also those that nobody gave back
    SteamHrtf(const SteamHrtf&) = delete;
    SteamHrtf& operator=(const SteamHrtf&) = delete;

    rt::IBinaural* take(); // silent, as a new one; null when Steam Audio cannot make it
    void giveBack(rt::IBinaural*);

private:
    class Binaural;
    struct Data;
    explicit SteamHrtf(std::unique_ptr<Data>);

    std::unique_ptr<Data> data_;
    std::vector<std::unique_ptr<Binaural>> all_;
    std::vector<Binaural*> free_;
};

} // namespace eng::audio
