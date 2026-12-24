#include "interactivity/Session.h"

#include <utility>

namespace eng::interactivity {

Result<std::unique_ptr<Session>> Session::create(const asset::ModelData& model, int sceneIndex, std::shared_ptr<const Graph> graph,
                                                 const RuntimeLimits& limits, uint32_t sessionId) {
    Result<scene::SceneInstance> instance = scene::instantiate(model, sceneIndex);
    if (!instance) {
        return std::unexpected(instance.error());
    }
    return std::unique_ptr<Session>(new Session(model, std::move(*instance), std::move(graph), limits, sessionId));
}

Session::Session(const asset::ModelData& model, scene::SceneInstance instance, std::shared_ptr<const Graph> graph,
                 const RuntimeLimits& limits, uint32_t sessionId)
    : m_model(model), m_objects(model, sessionId), m_instance(std::move(instance)), m_picker(model),
      m_runtime(std::move(graph), m_objects, limits, sessionId) {
    m_runtime.setHitTest([this](const scene::Ray& ray, HitFilter filter) { return pick(ray, filter); });
}

const scene::SceneInstance& Session::instance() {
    m_objects.animations()->updateStarted();
    // instantiate() posed the default animation set, so the first call always updates.
    if (m_posed != m_objects.poseVersion()) {
        m_posed = m_objects.poseVersion();
        scene::updatePose(m_model, m_objects.pose(), m_instance);
    }
    return m_instance;
}

std::optional<scene::Hit> Session::pick(const scene::Ray& ray, std::optional<HitFilter> filter) {
    const scene::SceneInstance& posed = instance();
    return m_picker.pick(posed, *m_posed, ray, filter ? m_objects.skipped(*filter) : std::span<const uint8_t>{});
}

} // namespace eng::interactivity
