#pragma once
// The operation table (plan F16 Task 1): KHR_interactivity's 135 operations plus event/onSelect of
// KHR_node_selectability and event/onHoverIn / event/onHoverOut of KHR_node_hoverability.
#include "interactivity/Value.h"

#include <span>
#include <string_view>

namespace eng::interactivity {

enum class OpCode : uint8_t {
    Unsupported, // an operation of an unknown extension: the node does nothing, its outputs are type-default
    // math: constants
    MathE, MathPi, MathTau, MathInf, MathNaN,
    // math: component-wise arithmetic
    MathAbs, MathSign, MathTrunc, MathFloor, MathCeil, MathRound, MathFract, MathNeg, MathAdd, MathSub, MathMul, MathDiv,
    MathRem, MathMin, MathMax, MathClamp, MathSaturate, MathMix, MathSmoothStep,
    // math: comparison and special
    MathEq, MathLt, MathLe, MathGt, MathGe, MathIsNaN, MathIsInf, MathSelect, MathSwitch, MathRandom,
    // math: angles, trigonometry, hyperbolic, exponential
    MathRad, MathDeg, MathSin, MathCos, MathTan, MathAsin, MathAcos, MathAtan, MathAtan2, MathSinh, MathCosh, MathTanh,
    MathAsinh, MathAcosh, MathAtanh, MathExp, MathLog, MathLog2, MathLog10, MathSqrt, MathCbrt, MathPow,
    // math: vectors
    MathLength, MathNormalize, MathDot, MathCross, MathRotate2D, MathRotate3D, MathTransform, MathSlerp,
    // math: matrices
    MathTranspose, MathDeterminant, MathInverse, MathMatMul, MathMatCompose, MathMatDecompose,
    // math: quaternions
    MathQuatConjugate, MathQuatMul, MathQuatAngleBetween, MathQuatFromAxisAngle, MathQuatToAxisAngle,
    MathQuatFromDirections, MathQuatFromUpForward, MathQuatFromAngles, MathQuatSlerp,
    // math: swizzle
    MathCombine2, MathCombine3, MathCombine4, MathCombine2x2, MathCombine3x3, MathCombine4x4, MathExtract2, MathExtract3,
    MathExtract4, MathExtract2x2, MathExtract3x3, MathExtract4x4,
    // math: bits and booleans
    MathNot, MathAnd, MathOr, MathXor, MathAsr, MathLsl, MathClz, MathCtz, MathPopcnt,
    // math: colour
    MathRgbToOkLCh, MathRgbFromOkLCh,
    RefEq,
    TypeBoolToInt, TypeBoolToFloat, TypeIntToBool, TypeIntToFloat, TypeFloatToBool, TypeFloatToInt,
    FlowSequence, FlowBranch, FlowSwitch, FlowWhile, FlowFor, FlowDoN, FlowMultiGate, FlowWaitAll, FlowThrottle,
    FlowSetDelay, FlowCancelDelay,
    VariableGet, VariableSet, VariableInterpolate,
    PointerGet, PointerSet, PointerInterpolate,
    AnimationStart, AnimationStop, AnimationStopAt,
    EventOnStart, EventOnTick, EventStopPropagation, EventReceive, EventSend,
    DebugLog,
    EventOnSelect, EventOnHoverIn, EventOnHoverOut,
};

// `types` is a bit set of typeBit(). A socket with one type is fixed. All sockets of an operation with more than one type
// belong to one overload set: overload n takes the n-th type (enum order) of each of them, so math/add a, b and value
// have the same type and math/transform pairs float3 with float3x3. (An operation whose generic type comes from the
// configuration, e.g. pointer/get, has the type fixed by it.)
struct SocketDef {
    std::string_view id;
    uint16_t types;
};

// How `configuration` changes the node (Graph.cpp). Required = no default configuration: a bad one rejects the graph.
enum class ConfigRule : uint8_t {
    None,
    Cases,               // math/switch, flow/switch: int[] cases
    AngleOrder,          // math/quatFromAngles: string order
    InitialIndex,        // flow/for
    MultiGate,           // isRandom, isLoop; the output flows are the ones in the JSON
    Sequence,            // no configuration; the output flows are the ones in the JSON
    InputFlows,          // flow/waitAll
    Variable,            // variable/get (required)
    Variables,           // variable/set (required)
    VariableInterpolate, // variable, useSlerp (required)
    Pointer,             // pointer/*: pointer, type (required)
    Event,               // event/receive, event/send (required)
    Log,                 // debug/log: severity, message
    NodeIndex,           // event/onSelect, event/onHoverIn, event/onHoverOut
};

struct OpDef {
    std::string_view name;
    std::string_view extension; // empty = KHR_interactivity itself
    OpCode code = OpCode::Unsupported;
    ConfigRule config = ConfigRule::None;
    std::span<const SocketDef> inputs;  // value sockets
    std::span<const SocketDef> outputs; // value sockets
    std::span<const std::string_view> flowsIn;
    std::span<const std::string_view> flowsOut;
};

std::span<const OpDef> operationTable(); // 138 entries; entry n has code OpCode(n + 1)

// The operation of a declaration, or null. `extension` is empty for a declaration without one.
const OpDef* findOperation(std::string_view name, std::string_view extension);

// The table entry of a code; `code` must not be Unsupported.
const OpDef& operation(OpCode code);

// The number of overloads (1 when every socket is fixed), and the type of a socket in overload `n`.
uint32_t overloadCount(const OpDef& op);
Type overloadType(const SocketDef& socket, uint32_t n);

// Data-flow operations: the outputs depend only on the inputs (Evaluator, plan F16 Task 2). math/random included.
constexpr bool isPure(OpCode c) {
    return c >= OpCode::MathE && c <= OpCode::TypeFloatToInt;
}

} // namespace eng::interactivity
