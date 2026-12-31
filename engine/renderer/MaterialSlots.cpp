// Packed material slots (plan F10 Task 14). See MaterialSlots.h.
#include "MaterialSlots.h"

#include "GpuModel.h"

#include <algorithm>
#include <format>

namespace eng::renderer {

namespace {

constexpr uint32_t kSlotNormal = 2, kSlotClearcoatNormal = kBaseSlots + 2;

// The extension of each TEX_EXT_* slot.
constexpr uint32_t kSlotExtension[kExtSlots] = {
    kExtClearcoat,   kExtClearcoat,   kExtClearcoat,  kExtSheen,        kExtSheen,
    kExtSpecular,    kExtSpecular,    kExtIridescence, kExtIridescence, kExtAnisotropy,
    kExtTransmission, kExtVolume,     kExtDiffuseTransmission, kExtDiffuseTransmission, kExtRetroreflection};

} // namespace

MaterialSlots emptySlots() {
    MaterialSlots s{};
    s[kSlotNormal].flatNormalDefault = s[kSlotClearcoatNormal].flatNormalDefault = true;
    return s;
}

PackedMaterial packMaterial(std::span<const SlotTexture, kMaterialSlots> slots, uint32_t enabledSlotMask) {
    PackedMaterial out;
    std::array<std::pair<rhi::TextureHandle, rhi::SamplerHandle>, kMaterialSlots> pairs;
    for (uint32_t i = 0; i < kMaterialSlots; ++i) {
        const SlotTexture& s = slots[i];
        out.unitOfSlot[i] = s.flatNormalDefault ? kMaterialUnitFlatNormal : kMaterialUnitWhite;
        if (!s.present || (enabledSlotMask & (1u << i)) == 0) {
            continue;
        }
        const std::pair pair{s.texture, s.sampler};
        const auto end = pairs.begin() + out.distinct;
        const auto it = std::find(pairs.begin(), end, pair);
        const auto unit = static_cast<uint32_t>(it - pairs.begin());
        if (it == end) {
            pairs[out.distinct++] = pair;
        }
        if (unit < kMaterialUnits) {
            out.unitOfSlot[i] = unit;
        }
    }
    out.used = std::min(out.distinct, kMaterialUnits);
    std::copy_n(pairs.begin(), out.used, out.units.begin());
    return out;
}

uint32_t groupSlotMask(bool layer, bool trans) {
    uint32_t mask = (1u << kBaseSlots) - 1u;
    for (uint32_t e = 0; e < kExtSlots; ++e) {
        if ((kSlotExtension[e] & kExtLayerBits) != 0 ? layer : trans) {
            mask |= 1u << (kBaseSlots + e);
        }
    }
    return mask;
}

PackedFit fitGroups(std::span<const SlotTexture, kMaterialSlots> slots, bool layer, bool trans) {
    const auto distinct = [&](bool l, bool t) { return packMaterial(slots, groupSlotMask(l, t)).distinct; };
    PackedFit fit{layer, trans, {}, distinct(layer, trans)};
    if (fit.distinct <= kMaterialUnits) {
        return fit;
    }
    if (layer && distinct(false, trans) <= kMaterialUnits) {
        fit.layer = false;
    } else if (trans && distinct(layer, false) <= kMaterialUnits) {
        fit.trans = false;
    } else {
        fit.layer = fit.trans = false; // the five base slots always fit
    }
    const bool noLayer = layer && !fit.layer, noTrans = trans && !fit.trans;
    fit.reason = std::format("base PBR: {} dropped ({} distinct textures > {} units)",
                             noLayer && noTrans ? "LAYER and TRANS" : noLayer ? "LAYER" : "TRANS", fit.distinct, kMaterialUnits);
    return fit;
}

MaterialSlotsCB materialSlotsData(const PackedMaterial& p) {
    MaterialSlotsCB cb{};
    for (uint32_t i = 0; i < kMaterialSlots; ++i) {
        cb.slotUnits[i / 4][i % 4] = p.unitOfSlot[i];
    }
    return cb;
}

bool hasPackedSlots(const rhi::DeviceCaps& caps) {
    return caps.backend == rhi::Backend::WebGPU || caps.backend == rhi::Backend::GLES;
}

MaterialSlots enabledSlots(MaterialSlots slots, uint32_t extBits) {
    for (uint32_t e = 0; e < kExtSlots; ++e) {
        slots[kBaseSlots + e].present = slots[kBaseSlots + e].present && (kSlotExtension[e] & extBits) != 0;
    }
    return slots;
}

MaterialFit fitMaterial(const MaterialKeyBits& want, const MaterialSlots& slots, uint32_t extBits, const rhi::DeviceCaps& caps) {
    MaterialFit out{want, {}, 0};
    if (!hasPackedSlots(caps)) {
        out.key = fitMaterialBindings(want, caps, &out.reason);
        return out;
    }
    if (want.layer || want.transmission) { // the base keys have one register per slot
        PackedFit f = fitGroups(enabledSlots(slots, extBits), want.layer, want.transmission);
        out.key.layer = f.layer;
        out.key.transmission = f.trans;
        out.reason = std::move(f.reason);
        out.distinct = f.distinct;
    }
    return out;
}

} // namespace eng::renderer
