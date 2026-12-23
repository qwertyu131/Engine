#pragma once
// One running scene (plan F16 Task 5): the behaviour graph, its Object Model and picking on its current pose. The renderer
// and the conformance runner both use it.
//
// It has a SceneInstance of its own: the renderer updates its instance while it records a frame, after the tick, so a hit
// test on that one would be a frame late.
#include "interactivity/Hover.h"
#include "interactivity/ObjectModel.h"
#include "interactivity/Runtime.h"
#include "core/Result.h"
#include "scene/Picking.h"
#include "scene/Scene.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace eng::interactivity {

class Session {
public:
    // `model` must outlive the session. sceneIndex: as scene::instantiate, with its error.
    static Result<std::unique_ptr<Session>> create(const asset::ModelData& model, int sceneIndex, std::shared_ptr<const Graph> graph,
                                                   const RuntimeLimits& limits, uint32_t sessionId);
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    const asset::ModelData& asset() const { return m_model; }
    Runtime& runtime() { return m_runtime; }
    const Runtime& runtime() const { return m_runtime; }
    ObjectModel& model() { return m_objects; }
    const ObjectModel& model() const { return m_objects; }

    // The nearest hit at the current pose. nullopt filter: no node is skipped.
    std::optional<scene::Hit> pick(const scene::Ray& ray, std::optional<HitFilter> filter);
    const scene::SceneInstance& instance(); // at the current pose

private:
    Session(const asset::ModelData& model, scene::SceneInstance instance, std::shared_ptr<const Graph> graph, const RuntimeLimits& limits,
            uint32_t sessionId);

    const asset::ModelData& m_model;
    ObjectModel m_objects;
    scene::SceneInstance m_instance;
    std::optional<uint64_t> m_posed; // ObjectModel::poseVersion of m_instance
    scene::Picker m_picker;
    Runtime m_runtime; // last: it uses the Object Model and, through the hit test, everything else
};

} // namespace eng::interactivity
