#pragma once
// The animations a behaviour graph plays (plan F16 Task 4; KHR_interactivity "Animation Control Operations"). It keeps
// the animation state array of the specification and writes the sampled values into the pose of the Object Model. It
// activates no flow: Runtime schedules the `done` flows at the times this class returns.
#include "interactivity/Value.h"
#include "scene/Animation.h"

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace eng::interactivity {

// "Effective input timestamp" of the requested timestamp `r` for an animation whose last key is at `duration`: always in
// [0, duration]; r = duration stays duration (scene::wrapTime would give 0).
double effectiveTime(double r, double duration);

class AnimationControl {
public:
    // All three must outlive this object.
    AnimationControl(const asset::ModelData& model, const scene::ChannelTargets& targets, scene::Pose& pose, uint32_t sessionId);

    // The time of start, stopAt and finish. It can go back inside a tick (Runtime: to the due time of a delay).
    void setTime(double now) { m_now = now; }

    bool isAnimation(const Ref& ref) const; // a reference to an animation of this asset and session
    bool playable(uint32_t animation) const { return m_info[animation].valid; }
    size_t active() const { return m_entries.size(); }

    // When a flow has to be activated: `serial` identifies it, it is void once serial() of the animation differs.
    // Both return that time; infinity = never. startTime and speed are finite, speed > 0, endTime is not NaN.
    double start(uint32_t animation, double startTime, double endTime, double speed, uint32_t doneNode, uint64_t serial);
    // nullopt: the animation does not play.
    std::optional<double> stopAt(uint32_t animation, double stopTime, uint32_t doneNode, uint64_t serial);
    void stop(uint32_t animation); // the properties keep their values
    void stopAll();
    uint64_t serial(uint32_t animation) const; // 0 = does not play
    // The end (or stop) of a playing animation: applies its last values, removes it, returns the node whose `done` runs.
    uint32_t finish(uint32_t animation);

    // Applies the playing animations at the current time in start order: all of them, or only those that start() added
    // and that no update applied yet.
    void update();
    void updateStarted();

    // Animation state pointers.
    bool playing(uint32_t animation) const { return m_info[animation].entry != 0; }
    double minTime(uint32_t animation) const { return m_info[animation].minTime; }
    double maxTime(uint32_t animation) const { return m_info[animation].maxTime; }
    double playhead(uint32_t animation) const { return m_info[animation].playhead; }
    double virtualPlayhead(uint32_t animation) const { return m_info[animation].virtualPlayhead; }

    uint64_t changes() const { return m_changes; } // grows with every write to the pose
    uint64_t work() const { return m_work; }       // sampled channels, of finish() and updateStarted() only

private:
    struct Info {
        bool valid = false; // has channels, and every one has keys
        double minTime = 0.0, maxTime = 0.0; // NaN when not valid, like the playheads
        double playhead = 0.0, virtualPlayhead = 0.0;
        uint64_t cost = 1;
        uint64_t entry = 0; // key in m_entries, 0 = does not play
    };
    struct Entry {
        uint32_t animation = 0;
        double start = 0.0, end = 0.0, speed = 1.0;
        double created = 0.0;
        double due = 0.0;    // when `target` is reached
        double target = 0.0; // the end time or the stop time
        uint32_t node = 0;   // whose `done` runs at `due`
        uint32_t endNode = 0; // the node of animation/start, while a stop is scheduled
        uint64_t serial = 0;
        bool applied = false;
    };
    double requested(const Entry& e) const;
    void apply(Entry& e);

    const asset::ModelData& m_model;
    const scene::ChannelTargets& m_targets;
    scene::Pose& m_pose;
    const uint32_t m_session;
    std::vector<Info> m_info;         // per animation
    std::map<uint64_t, Entry> m_entries; // by start order
    std::vector<uint64_t> m_started;  // entries without an update; can name removed ones
    uint64_t m_order = 0;
    double m_now = 0.0;
    uint64_t m_changes = 0, m_work = 0;
};

} // namespace eng::interactivity
