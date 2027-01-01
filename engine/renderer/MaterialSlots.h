#pragma once
// Packed material slots (plan F10 Task 14, sections 1.3 and 1.4): WebGPU, GLES 3.2 and WebGL2 promise 16 texture units per
// fragment stage. Their LAYER1 / TRANS1 keys therefore have 8 generic (texture, sampler) units, and the cbuffer MaterialSlots
// names the unit of each of the 20 texture slots (shaders/pbr/material_slots.hlsli). This file gives the units to the textures
// of a material. The other targets, and the base keys of these, have one register per slot.
#include "Permutation.h"
#include "rhi/Rhi.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <utility>

namespace eng::renderer {

inline constexpr uint32_t kMaterialUnits = 8;
inline constexpr uint32_t kBaseSlots = 5;           // TEX_* of common/bindings.hlsli
inline constexpr uint32_t kExtSlots = 15;           // TEX_EXT_* of pbr/material_ext.hlsli
inline constexpr uint32_t kMaterialSlots = kBaseSlots + kExtSlots; // slot 5 + n = extension slot n
inline constexpr uint32_t kMaterialUnitWhite = 254; // material_slots.hlsli MATERIAL_UNIT_*
inline constexpr uint32_t kMaterialUnitFlatNormal = 255;

struct SlotTexture {
    rhi::TextureHandle texture;
    rhi::SamplerHandle sampler;
    bool present = false;
    bool flatNormalDefault = false; // without a texture the slot reads as a flat normal, not as white
};
using MaterialSlots = std::array<SlotTexture, kMaterialSlots>;
MaterialSlots emptySlots(); // no texture; the two normal maps have flatNormalDefault

struct PackedMaterial {
    std::array<uint32_t, kMaterialSlots> unitOfSlot{}; // 0..7, kMaterialUnitWhite or kMaterialUnitFlatNormal
    std::array<std::pair<rhi::TextureHandle, rhi::SamplerHandle>, kMaterialUnits> units{};
    uint32_t used = 0;
    uint32_t distinct = 0; // may be more than kMaterialUnits; the slots without a unit then read as if they had no texture
};
// One unit per distinct (texture, sampler) of the slots whose bit is set, in slot order.
PackedMaterial packMaterial(std::span<const SlotTexture, kMaterialSlots> slots, uint32_t enabledSlotMask);

// The slots that a key with these groups reads; the base slots always.
uint32_t groupSlotMask(bool layer, bool trans);

// The groups that fit into the units, and why one does not (empty = none is dropped). LAYER goes first, then TRANS, as in
// fitMaterialBindings; but a group stays when it does not help to drop it: with textures of TRANS only, TRANS goes alone.
struct PackedFit {
    bool layer = false, trans = false;
    std::string reason;    // "base PBR: TRANS dropped (9 distinct textures > 8 units)"
    uint32_t distinct = 0; // of the groups asked for
};
PackedFit fitGroups(std::span<const SlotTexture, kMaterialSlots> slots, bool layer, bool trans);

// The cbuffer of material_slots.hlsli.
struct MaterialSlotsCB {
    uint32_t slotUnits[5][4]; // unit of slot i = [i / 4][i % 4]
};
static_assert(sizeof(MaterialSlotsCB) == 80);
MaterialSlotsCB materialSlotsData(const PackedMaterial& p);

// True where shaders/pbr/permutations.json ("targetDefines") builds the LAYER1 and TRANS1 keys with the packed slots.
bool hasPackedSlots(const rhi::DeviceCaps& caps);

// The groups of `want` that a draw of this material has on this device: fitGroups for a packed target, else
// fitMaterialBindings. The draws (GpuModel.cpp) and the capability rows (CapabilityTable.cpp) both ask here. `extBits`: the
// kExt* bits that are on (GpuModel.h); a texture of another extension takes no unit.
struct MaterialFit {
    MaterialKeyBits key;
    std::string reason;
    uint32_t distinct = 0; // packed targets only
};
MaterialFit fitMaterial(const MaterialKeyBits& want, const MaterialSlots& slots, uint32_t extBits, const rhi::DeviceCaps& caps);
// `slots` without the textures of the extensions that are not in `extBits`.
MaterialSlots enabledSlots(MaterialSlots slots, uint32_t extBits);

} // namespace eng::renderer
