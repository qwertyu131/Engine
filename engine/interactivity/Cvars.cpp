#include "interactivity/Cvars.h"

#include "core/CVar.h"

#include <algorithm>

namespace eng::interactivity {

bool enabledFromCVars() {
    CVarRegistry& reg = CVarRegistry::get();
    const CVar* v = reg.find("r.Interactivity.Enable");
    if (!v) {
        v = reg.registerBool("r.Interactivity.Enable", true, "Behaviour graphs of KHR_interactivity; 0 = graphs are not parsed");
    }
    return v->getBool();
}

Limits limitsFromCVars() {
    CVarRegistry& reg = CVarRegistry::get();
    const auto cap = [&](const char* name, uint32_t def, const char* help) {
        const CVar* v = reg.find(name);
        if (!v) {
            v = reg.registerInt(name, static_cast<int32_t>(def), help, CVarFlags::None, 1, INT32_MAX);
        }
        return static_cast<uint32_t>(v->getInt());
    };
    const Limits def;
    Limits l;
    l.maxNodes = cap("r.Interactivity.MaxNodes", def.maxNodes,
                     "Most nodes of a behaviour graph; an asset with more loads without interactivity");
    l.maxDeclarations = cap("r.Interactivity.MaxDeclarations", def.maxDeclarations,
                            "Most operation declarations of a behaviour graph; an asset with more loads without interactivity");
    l.maxTypes = cap("r.Interactivity.MaxTypes", def.maxTypes,
                     "Most types of a behaviour graph; an asset with more loads without interactivity");
    l.maxVariables = cap("r.Interactivity.MaxVariables", def.maxVariables,
                         "Most custom variables of a behaviour graph; an asset with more loads without interactivity");
    l.maxEvents = cap("r.Interactivity.MaxEvents", def.maxEvents,
                      "Most custom events of a behaviour graph; an asset with more loads without interactivity");
    l.maxSocketsPerNode = cap("r.Interactivity.MaxSocketsPerNode", def.maxSocketsPerNode,
                              "Most sockets of one kind on a behaviour graph node, and most values of a custom event; an asset "
                              "with more loads without interactivity");
    l.maxSockets = std::clamp<uint64_t>(uint64_t{16} * l.maxNodes, def.maxSockets, INT32_MAX); // indices are 32-bit
    return l;
}

ParseResult parseInteractivityWithCVars(std::string_view json) {
    const bool enabled = enabledFromCVars();
    const Limits limits = limitsFromCVars(); // registered also when disabled
    return enabled && !json.empty() ? parseInteractivity(json, limits) : ParseResult{};
}

} // namespace eng::interactivity
