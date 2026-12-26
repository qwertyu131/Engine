#pragma once
// Draw lists (plan F3 Task 4): one item per node-primitive of the scene (plan F6 Task 3: per EXT_mesh_gpu_instancing
// instance; draws hidden by KHR_node_visibility are left out, so neither the lit pass nor the shadow casters see them),
// sorted as glTF-Sample-Renderer v1.1.0 renderer.js drawScene does: opaque + mask front-to-back, then (after the
// skybox) blend back-to-front by the distance from the camera to the node's world-space primitive centre
// (Sample-Renderer sorts transparent primitives by the view-space depth of the node's centre; the bounds centre of each
// primitive is used here, one level finer).
#include "GpuModel.h"
#include "scene/Scene.h"

#include <vector>

namespace eng::renderer {

struct DrawItem {
    uint32_t draw = 0;      // index into SceneInstance::draws
    uint32_t primitive = 0; // index into the mesh's primitives
    const GpuPrimitive* prim = nullptr;
    const GpuMaterial* material = nullptr;
    bool skinned = false;   // the node has a skin and the primitive JOINTS_0 / WEIGHTS_0
    bool morph = false;     // the primitive has morph targets
    uint8_t groups = 0;     // plan F6 Task 3: the draw's pbr FeatureGroup bits (ModelRenderer sets them from its key)
    bool flipWinding = false; // negative-determinant world transform
    rhi::BufferHandle vertices; // stream 0: the primitive's, or its CPU-deformed copy (plan F4 Task 4)
    float distance = 0.0f;  // camera -> world bounds centre
    // Plan F8 Task 7: above 1 = the first of a batch, with FG_INSTANCED in `groups` and its slot in InstanceBuffers::draw().
    uint32_t instances = 1;
    uint32_t instanceDraw = 0;
};

struct DrawLists {
    std::vector<DrawItem> opaque; // OPAQUE + MASK, front to back
    std::vector<DrawItem> blend;  // BLEND, back to front
};

DrawLists buildDrawLists(const scene::SceneInstance& scene, const asset::ModelData& model, const GpuModel& gpu,
                         const scene::Vec3& cameraPosition);

} // namespace eng::renderer
