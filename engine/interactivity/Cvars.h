#pragma once
// r.Interactivity.* (plan F16): the static limits of a behaviour graph and the master switch.
#include "interactivity/Graph.h"

namespace eng::interactivity {

// Register on first use, like asset::loadOptionsFromCVars.
bool enabledFromCVars();    // r.Interactivity.Enable, default 1
Limits limitsFromCVars();   // r.Interactivity.MaxNodes, MaxDeclarations, MaxTypes, MaxVariables, MaxEvents, MaxSocketsPerNode

// parseInteractivity with the cvar limits. r.Interactivity.Enable 0 or an empty text: a null graph and no problem.
ParseResult parseInteractivityWithCVars(std::string_view json);

} // namespace eng::interactivity
