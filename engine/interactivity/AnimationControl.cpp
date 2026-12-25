#include "interactivity/AnimationControl.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace eng::interactivity {

double effectiveTime(double r, double duration) {
    if (!(duration > 0.0)) {
        return 0.0;
    }
    const double s = r > 0.0 ? std::ceil((r - duration) / duration) : std::floor(r / duration);
    const double t = r - s * duration;
    // Rounding; NaN for an iteration number that overflows.
    return std::isnan(t) ? 0.0 : std::clamp(t, 0.0, duration);
}

AnimationControl::AnimationControl(const asset::ModelData& model, const scene::ChannelTargets& targets, scene::Pose& pose,
                                   uint32_t sessionId)
    : m_model(model), m_targets(targets), m_pose(pose), m_session(sessionId), m_info(model.animations.size()) {
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    for (size_t a = 0; a < m_info.size(); ++a) {
        const asset::Animation& animation = model.animations[a];
        Info& info = m_info[a];
        info.valid = !animation.channels.empty();
        double first = std::numeric_limits<double>::infinity();
        for (const asset::AnimationChannel& c : animation.channels) {
            const bool keys = c.sampler >= 0 && static_cast<size_t>(c.sampler) < animation.samplers.size() &&
                              !animation.samplers[static_cast<size_t>(c.sampler)].input.empty();
            if (!keys) {
                info.valid = false;
                break;
            }
            const std::vector<float>& input = animation.samplers[static_cast<size_t>(c.sampler)].input;
            first = std::min(first, static_cast<double>(input.front()));
            info.cost += 1 + input.size() / 64; // sampling searches the keys
        }
        const double last = scene::animationDuration(animation);
        info.valid = info.valid && std::isfinite(first) && std::isfinite(last);
        info.minTime = info.valid ? first : nan;
        info.maxTime = info.valid ? last : nan;
        info.playhead = info.virtualPlayhead = info.valid ? 0.0 : nan;
    }
}

bool AnimationControl::isAnimation(const Ref& ref) const {
    return ref.kind == Ref::Kind::Animation && ref.session == m_session && ref.index < m_info.size();
}

double AnimationControl::start(uint32_t animation, double startTime, double endTime, double speed, uint32_t doneNode,
                               uint64_t serial) {
    stop(animation);
    Entry e;
    e.animation = animation;
    e.start = startTime;
    e.end = e.target = endTime;
    e.speed = speed;
    e.created = m_now;
    e.due = m_now + std::abs(endTime - startTime) / speed;
    e.node = doneNode;
    e.serial = serial;
    const double due = e.due;
    m_entries.emplace(++m_order, e);
    m_info[animation].entry = m_order;
    // The list also names animations that were stopped before an update; drop them before it grows past the live ones.
    if (m_started.size() > 2 * m_entries.size() + 64) {
        std::erase_if(m_started, [&](uint64_t entry) { return !m_entries.contains(entry); });
    }
    m_started.push_back(m_order);
    return due;
}

std::optional<double> AnimationControl::stopAt(uint32_t animation, double stopTime, uint32_t doneNode, uint64_t serial) {
    if (!playing(animation)) {
        return std::nullopt;
    }
    Entry& e = m_entries.at(m_info[animation].entry);
    const bool between = e.start < e.end ? stopTime >= e.start && stopTime < e.end
                                         : e.start > e.end && stopTime <= e.start && stopTime > e.end;
    // Outside the played range the stop is never reached: the animation ends, with the `done` of animation/start.
    if (between && e.target == e.end) {
        e.endNode = e.node;
    }
    if (between) {
        e.target = stopTime;
        e.node = doneNode;
    } else if (e.target != e.end) {
        e.target = e.end;
        e.node = e.endNode;
    }
    e.serial = serial;
    // A stop time in the past: the next update goes back to it.
    e.due = std::max(m_now, e.created + std::abs(e.target - e.start) / e.speed);
    return e.due;
}

void AnimationControl::stop(uint32_t animation) {
    if (playing(animation)) {
        m_entries.erase(std::exchange(m_info[animation].entry, 0));
    }
}

void AnimationControl::stopAll() {
    for (uint32_t a = 0; a < m_info.size(); ++a) {
        stop(a);
    }
    m_started.clear();
}

uint64_t AnimationControl::serial(uint32_t animation) const {
    return playing(animation) ? m_entries.at(m_info[animation].entry).serial : 0;
}

uint32_t AnimationControl::finish(uint32_t animation) {
    Entry& e = m_entries.at(m_info[animation].entry);
    const uint32_t node = e.node;
    // The update of this tick has already applied the last values, unless the animation started or stopped after it. A
    // graph can have set one of the properties since then, so they are not applied again.
    if (!e.applied || m_info[animation].virtualPlayhead != e.target) {
        e.due = -std::numeric_limits<double>::infinity();
        apply(e);
        m_work += m_info[animation].cost;
    }
    stop(animation);
    return node;
}

void AnimationControl::update() {
    for (auto& [order, e] : m_entries) {
        apply(e);
    }
    m_started.clear();
}

void AnimationControl::updateStarted() {
    for (const uint64_t entry : m_started) {
        const auto it = m_entries.find(entry);
        if (it != m_entries.end() && !it->second.applied) {
            apply(it->second);
            m_work += m_info[it->second.animation].cost;
        }
    }
    m_started.clear();
}

double AnimationControl::requested(const Entry& e) const {
    if (m_now >= e.due) {
        return e.target;
    }
    const double scaled = std::max(m_now - e.created, 0.0) * e.speed;
    return e.start < e.end ? std::min(e.start + scaled, e.target) : std::max(e.start - scaled, e.target);
}

void AnimationControl::apply(Entry& e) {
    Info& info = m_info[e.animation];
    info.virtualPlayhead = requested(e);
    info.playhead = effectiveTime(info.virtualPlayhead, info.maxTime);
    scene::applyAnimationAt(m_model, m_targets, e.animation, info.playhead, m_pose);
    e.applied = true;
    ++m_changes;
}

} // namespace eng::interactivity
