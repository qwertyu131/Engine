#pragma once
// Conversions between the facade's graph types (include/engine/Interactivity.h) and those of engine/interactivity
// (plan F16 Task 6).
#include "core/Result.h"
#include "interactivity/Graph.h"
#include "interactivity/ObjectModel.h"
#include "interactivity/Runtime.h"
#include "interactivity/Value.h"

#include <engine/Camera.h>
#include <engine/Interactivity.h>

namespace eng::renderer {

GraphValue toFacade(const interactivity::Value& v);
interactivity::Value fromFacade(const GraphValue& v); // an enumerator out of range: a null ref
GraphEvent toFacade(const interactivity::CustomEvent& e);

// The event as `graph` declares it. Error{2}: no event has the id, or it has no value with the id of an argument, or of
// another type.
Result<interactivity::CustomEvent> eventFor(const interactivity::Graph& graph, const GraphEvent& e);

// `targetAspect`: width / height of the render target, used when the camera has no aspect ratio.
interactivity::ActiveCamera activeCamera(const Camera& camera, double targetAspect);

} // namespace eng::renderer
