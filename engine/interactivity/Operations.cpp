#include "interactivity/Operations.h"

#include <algorithm>
#include <array>
#include <bit>
#include <unordered_map>

namespace eng::interactivity {

namespace {

constexpr uint16_t B = typeBit(Type::Bool);
constexpr uint16_t I = typeBit(Type::Int);
constexpr uint16_t F1 = typeBit(Type::Float);
constexpr uint16_t F2 = typeBit(Type::Float2);
constexpr uint16_t F3 = typeBit(Type::Float3);
constexpr uint16_t F4 = typeBit(Type::Float4);
constexpr uint16_t M2 = typeBit(Type::Float2x2);
constexpr uint16_t M3 = typeBit(Type::Float3x3);
constexpr uint16_t M4 = typeBit(Type::Float4x4);
constexpr uint16_t R = typeBit(Type::Ref);
constexpr uint16_t FN = F1 | F2 | F3 | F4;         // floatN
constexpr uint16_t MN = M2 | M3 | M4;              // floatNxN
constexpr uint16_t FM = FN | MN;                   // floatN or floatNxN
constexpr uint16_t NUM = FM | I;                   // every numeric type
constexpr uint16_t ANY = (1u << kTypeCount) - 1u;  // T

using Sockets = std::span<const SocketDef>;
using Flows = std::span<const std::string_view>;

#define ENG_SOCKETS(name, ...) constexpr SocketDef name[] = {__VA_ARGS__}

ENG_SOCKETS(kValueF1, {"value", F1});
ENG_SOCKETS(kValueF2, {"value", F2});
ENG_SOCKETS(kValueF3, {"value", F3});
ENG_SOCKETS(kValueF4, {"value", F4});
ENG_SOCKETS(kValueM2, {"value", M2});
ENG_SOCKETS(kValueM3, {"value", M3});
ENG_SOCKETS(kValueM4, {"value", M4});
ENG_SOCKETS(kValueB, {"value", B});
ENG_SOCKETS(kValueI, {"value", I});
ENG_SOCKETS(kValueNum, {"value", NUM});
ENG_SOCKETS(kValueFM, {"value", FM});
ENG_SOCKETS(kValueFN, {"value", FN});
ENG_SOCKETS(kValueMN, {"value", MN});
ENG_SOCKETS(kValueBI, {"value", B | I});
ENG_SOCKETS(kValueAny, {"value", ANY});
ENG_SOCKETS(kValueVec, {"value", F2 | F3 | F4});
ENG_SOCKETS(kValueF23, {"value", F2 | F3});
ENG_SOCKETS(kValueFNValid, {"value", FN}, {"isValid", B});
ENG_SOCKETS(kValueMNValid, {"value", MN}, {"isValid", B});
ENG_SOCKETS(kValueAnyValid, {"value", ANY}, {"isValid", B});

ENG_SOCKETS(kANum, {"a", NUM});
ENG_SOCKETS(kABNum, {"a", NUM}, {"b", NUM});
ENG_SOCKETS(kABCNum, {"a", NUM}, {"b", NUM}, {"c", NUM});
ENG_SOCKETS(kAFM, {"a", FM});
ENG_SOCKETS(kABCFM, {"a", FM}, {"b", FM}, {"c", FM});
ENG_SOCKETS(kAFN, {"a", FN});
ENG_SOCKETS(kABFN, {"a", FN}, {"b", FN});
ENG_SOCKETS(kABCFN, {"a", FN}, {"b", FN}, {"c", FN});
ENG_SOCKETS(kAMN, {"a", MN});
ENG_SOCKETS(kABMN, {"a", MN}, {"b", MN});
ENG_SOCKETS(kABEq, {"a", NUM | B}, {"b", NUM | B});
ENG_SOCKETS(kABOrder, {"a", F1 | I}, {"b", F1 | I});
ENG_SOCKETS(kABI, {"a", B | I});
ENG_SOCKETS(kABBI, {"a", B | I}, {"b", B | I});
ENG_SOCKETS(kAB, {"a", B});
ENG_SOCKETS(kAI, {"a", I});
ENG_SOCKETS(kABInt, {"a", I}, {"b", I});
ENG_SOCKETS(kAF1, {"a", F1});
ENG_SOCKETS(kAF2, {"a", F2});
ENG_SOCKETS(kAF3, {"a", F3});
ENG_SOCKETS(kAF4, {"a", F4});
ENG_SOCKETS(kAM2, {"a", M2});
ENG_SOCKETS(kAM3, {"a", M3});
ENG_SOCKETS(kAM4, {"a", M4});
ENG_SOCKETS(kABF3, {"a", F3}, {"b", F3});
ENG_SOCKETS(kABF4, {"a", F4}, {"b", F4});
ENG_SOCKETS(kABRef, {"a", R}, {"b", R});
ENG_SOCKETS(kSelect, {"condition", B}, {"a", ANY}, {"b", ANY});
ENG_SOCKETS(kMathSwitch, {"selection", I}, {"default", ANY}); // + one socket per case
ENG_SOCKETS(kRotate2D, {"a", F2}, {"angle", F1});
ENG_SOCKETS(kRotate3D, {"a", F3}, {"rotation", F4});
ENG_SOCKETS(kTransform, {"a", F2 | F3 | F4}, {"b", M2 | M3 | M4});
ENG_SOCKETS(kSlerp, {"a", F2 | F3}, {"b", F2 | F3}, {"c", F1});
ENG_SOCKETS(kTrs, {"translation", F3}, {"rotation", F4}, {"scale", F3});
ENG_SOCKETS(kAxisAngle, {"axis", F3}, {"angle", F1});
ENG_SOCKETS(kUpForward, {"up", F3}, {"forward", F3});
ENG_SOCKETS(kXYZ, {"x", F1}, {"y", F1}, {"z", F1});
ENG_SOCKETS(kQuatSlerp, {"a", F4}, {"b", F4}, {"c", F1});
ENG_SOCKETS(kCombine, {"a", F1}, {"b", F1}, {"c", F1}, {"d", F1}, {"e", F1}, {"f", F1}, {"g", F1}, {"h", F1}, {"i", F1},
            {"j", F1}, {"k", F1}, {"l", F1}, {"m", F1}, {"n", F1}, {"o", F1}, {"p", F1});
ENG_SOCKETS(kExtract, {"0", F1}, {"1", F1}, {"2", F1}, {"3", F1}, {"4", F1}, {"5", F1}, {"6", F1}, {"7", F1}, {"8", F1},
            {"9", F1}, {"10", F1}, {"11", F1}, {"12", F1}, {"13", F1}, {"14", F1}, {"15", F1});
ENG_SOCKETS(kRgb, {"r", F1}, {"g", F1}, {"b", F1});
ENG_SOCKETS(kLch, {"l", F1}, {"c", F1}, {"h", F1});

ENG_SOCKETS(kConditionIn, {"condition", B});
ENG_SOCKETS(kSelectionIn, {"selection", I});
ENG_SOCKETS(kForIn, {"startIndex", I}, {"endIndex", I});
ENG_SOCKETS(kIndexOut, {"index", I});
ENG_SOCKETS(kNIn, {"n", I});
ENG_SOCKETS(kCurrentCountOut, {"currentCount", I});
ENG_SOCKETS(kLastIndexOut, {"lastIndex", I});
ENG_SOCKETS(kRemainingInputsOut, {"remainingInputs", I});
ENG_SOCKETS(kDurationIn, {"duration", F1});
ENG_SOCKETS(kLastRemainingTimeOut, {"lastRemainingTime", F1});
ENG_SOCKETS(kLastDelayOut, {"lastDelay", R});
ENG_SOCKETS(kDelayIn, {"delay", R});
ENG_SOCKETS(kInterpolateIn, {"value", ANY}, {"duration", F1}, {"p1", F2}, {"p2", F2});
ENG_SOCKETS(kAnimationStartIn, {"animation", R}, {"startTime", F1}, {"endTime", F1}, {"speed", F1});
ENG_SOCKETS(kAnimationIn, {"animation", R});
ENG_SOCKETS(kAnimationStopAtIn, {"animation", R}, {"stopTime", F1});
ENG_SOCKETS(kEventOut, {"event", R});
ENG_SOCKETS(kOnTickOut, {"timeSinceStart", F1}, {"timeSinceLastTick", F1}, {"event", R});
ENG_SOCKETS(kStopPropagationIn, {"stopImmediate", B}, {"event", R});
ENG_SOCKETS(kOnSelectOut, {"selectedNode", R}, {"controllerIndex", I}, {"selectionPoint", F3}, {"selectionRayOrigin", F3},
            {"event", R});
ENG_SOCKETS(kOnHoverOut, {"hoveredNode", R}, {"controllerIndex", I}, {"event", R});

#undef ENG_SOCKETS

constexpr std::string_view kIn[] = {"in"};
constexpr std::string_view kReset[] = {"reset"}; // flow/waitAll adds "0" .. "inputFlows - 1"
constexpr std::string_view kInReset[] = {"in", "reset"};
constexpr std::string_view kInCancel[] = {"in", "cancel"};
constexpr std::string_view kOut[] = {"out"};
constexpr std::string_view kOutErr[] = {"out", "err"};
constexpr std::string_view kOutErrDone[] = {"out", "err", "done"};
constexpr std::string_view kTrueFalse[] = {"true", "false"};
constexpr std::string_view kDefault[] = {"default"}; // flow/switch adds one flow per case
constexpr std::string_view kLoop[] = {"loopBody", "completed"};
constexpr std::string_view kOutCompleted[] = {"out", "completed"};

constexpr OpDef pure(std::string_view name, OpCode code, Sockets in, Sockets out, ConfigRule rule = ConfigRule::None) {
    return OpDef{name, {}, code, rule, in, out, {}, {}};
}

constexpr OpDef flow(std::string_view name, OpCode code, Sockets in, Sockets out, Flows flowsIn, Flows flowsOut,
                     ConfigRule rule = ConfigRule::None, std::string_view extension = {}) {
    return OpDef{name, extension, code, rule, in, out, flowsIn, flowsOut};
}

constexpr Sockets kNone{};
constexpr Flows kNoFlows{};

constexpr Sockets combine(size_t n) {
    return Sockets(kCombine).first(n);
}
constexpr Sockets extract(size_t n) {
    return Sockets(kExtract).first(n);
}

using enum OpCode;

constexpr OpDef kTable[] = {
    pure("math/E", MathE, kNone, kValueF1),
    pure("math/Pi", MathPi, kNone, kValueF1),
    pure("math/Tau", MathTau, kNone, kValueF1),
    pure("math/Inf", MathInf, kNone, kValueF1),
    pure("math/NaN", MathNaN, kNone, kValueF1),
    pure("math/abs", MathAbs, kANum, kValueNum),
    pure("math/sign", MathSign, kANum, kValueNum),
    pure("math/trunc", MathTrunc, kAFM, kValueFM),
    pure("math/floor", MathFloor, kAFM, kValueFM),
    pure("math/ceil", MathCeil, kAFM, kValueFM),
    pure("math/round", MathRound, kAFM, kValueFM),
    pure("math/fract", MathFract, kAFM, kValueFM),
    pure("math/neg", MathNeg, kANum, kValueNum),
    pure("math/add", MathAdd, kABNum, kValueNum),
    pure("math/sub", MathSub, kABNum, kValueNum),
    pure("math/mul", MathMul, kABNum, kValueNum),
    pure("math/div", MathDiv, kABNum, kValueNum),
    pure("math/rem", MathRem, kABNum, kValueNum),
    pure("math/min", MathMin, kABNum, kValueNum),
    pure("math/max", MathMax, kABNum, kValueNum),
    pure("math/clamp", MathClamp, kABCNum, kValueNum),
    pure("math/saturate", MathSaturate, kAFM, kValueFM),
    pure("math/mix", MathMix, kABCFM, kValueFM),
    pure("math/smoothStep", MathSmoothStep, kABCFN, kValueFN),
    pure("math/eq", MathEq, kABEq, kValueB),
    pure("math/lt", MathLt, kABOrder, kValueB),
    pure("math/le", MathLe, kABOrder, kValueB),
    pure("math/gt", MathGt, kABOrder, kValueB),
    pure("math/ge", MathGe, kABOrder, kValueB),
    pure("math/isNaN", MathIsNaN, kAF1, kValueB),
    pure("math/isInf", MathIsInf, kAF1, kValueB),
    pure("math/select", MathSelect, kSelect, kValueAny),
    pure("math/switch", MathSwitch, kMathSwitch, kValueAny, ConfigRule::Cases),
    pure("math/random", MathRandom, kNone, kValueF1),
    pure("math/rad", MathRad, kAFN, kValueFN),
    pure("math/deg", MathDeg, kAFN, kValueFN),
    pure("math/sin", MathSin, kAFN, kValueFN),
    pure("math/cos", MathCos, kAFN, kValueFN),
    pure("math/tan", MathTan, kAFN, kValueFN),
    pure("math/asin", MathAsin, kAFN, kValueFN),
    pure("math/acos", MathAcos, kAFN, kValueFN),
    pure("math/atan", MathAtan, kAFN, kValueFN),
    pure("math/atan2", MathAtan2, kABFN, kValueFN),
    pure("math/sinh", MathSinh, kAFN, kValueFN),
    pure("math/cosh", MathCosh, kAFN, kValueFN),
    pure("math/tanh", MathTanh, kAFN, kValueFN),
    pure("math/asinh", MathAsinh, kAFN, kValueFN),
    pure("math/acosh", MathAcosh, kAFN, kValueFN),
    pure("math/atanh", MathAtanh, kAFN, kValueFN),
    pure("math/exp", MathExp, kAFN, kValueFN),
    pure("math/log", MathLog, kAFN, kValueFN),
    pure("math/log2", MathLog2, kAFN, kValueFN),
    pure("math/log10", MathLog10, kAFN, kValueFN),
    pure("math/sqrt", MathSqrt, kAFN, kValueFN),
    pure("math/cbrt", MathCbrt, kAFN, kValueFN),
    pure("math/pow", MathPow, kABFN, kValueFN),
    pure("math/length", MathLength, kAFN, kValueF1),
    pure("math/normalize", MathNormalize, kAFN, kValueFNValid),
    pure("math/dot", MathDot, kABFN, kValueF1),
    pure("math/cross", MathCross, kABF3, kValueF3),
    pure("math/rotate2D", MathRotate2D, kRotate2D, kValueF2),
    pure("math/rotate3D", MathRotate3D, kRotate3D, kValueF3),
    pure("math/transform", MathTransform, kTransform, kValueVec),
    pure("math/slerp", MathSlerp, kSlerp, kValueF23),
    pure("math/transpose", MathTranspose, kAMN, kValueMN),
    pure("math/determinant", MathDeterminant, kAMN, kValueF1),
    pure("math/inverse", MathInverse, kAMN, kValueMNValid),
    pure("math/matMul", MathMatMul, kABMN, kValueMN),
    pure("math/matCompose", MathMatCompose, kTrs, kValueM4),
    pure("math/matDecompose", MathMatDecompose, kAM4, kTrs),
    pure("math/quatConjugate", MathQuatConjugate, kAF4, kValueF4),
    pure("math/quatMul", MathQuatMul, kABF4, kValueF4),
    pure("math/quatAngleBetween", MathQuatAngleBetween, kABF4, kValueF1),
    pure("math/quatFromAxisAngle", MathQuatFromAxisAngle, kAxisAngle, kValueF4),
    pure("math/quatToAxisAngle", MathQuatToAxisAngle, kAF4, kAxisAngle),
    pure("math/quatFromDirections", MathQuatFromDirections, kABF3, kValueF4),
    pure("math/quatFromUpForward", MathQuatFromUpForward, kUpForward, kValueF4),
    pure("math/quatFromAngles", MathQuatFromAngles, kXYZ, kValueF4, ConfigRule::AngleOrder),
    pure("math/quatSlerp", MathQuatSlerp, kQuatSlerp, kValueF4),
    pure("math/combine2", MathCombine2, combine(2), kValueF2),
    pure("math/combine3", MathCombine3, combine(3), kValueF3),
    pure("math/combine4", MathCombine4, combine(4), kValueF4),
    pure("math/combine2x2", MathCombine2x2, combine(4), kValueM2),
    pure("math/combine3x3", MathCombine3x3, combine(9), kValueM3),
    pure("math/combine4x4", MathCombine4x4, combine(16), kValueM4),
    pure("math/extract2", MathExtract2, kAF2, extract(2)),
    pure("math/extract3", MathExtract3, kAF3, extract(3)),
    pure("math/extract4", MathExtract4, kAF4, extract(4)),
    pure("math/extract2x2", MathExtract2x2, kAM2, extract(4)),
    pure("math/extract3x3", MathExtract3x3, kAM3, extract(9)),
    pure("math/extract4x4", MathExtract4x4, kAM4, extract(16)),
    pure("math/not", MathNot, kABI, kValueBI),
    pure("math/and", MathAnd, kABBI, kValueBI),
    pure("math/or", MathOr, kABBI, kValueBI),
    pure("math/xor", MathXor, kABBI, kValueBI),
    pure("math/asr", MathAsr, kABInt, kValueI),
    pure("math/lsl", MathLsl, kABInt, kValueI),
    pure("math/clz", MathClz, kAI, kValueI),
    pure("math/ctz", MathCtz, kAI, kValueI),
    pure("math/popcnt", MathPopcnt, kAI, kValueI),
    pure("math/rgbToOkLCh", MathRgbToOkLCh, kRgb, kLch),
    pure("math/rgbFromOkLCh", MathRgbFromOkLCh, kLch, kRgb),
    pure("ref/eq", RefEq, kABRef, kValueB),
    pure("type/boolToInt", TypeBoolToInt, kAB, kValueI),
    pure("type/boolToFloat", TypeBoolToFloat, kAB, kValueF1),
    pure("type/intToBool", TypeIntToBool, kAI, kValueB),
    pure("type/intToFloat", TypeIntToFloat, kAI, kValueF1),
    pure("type/floatToBool", TypeFloatToBool, kAF1, kValueB),
    pure("type/floatToInt", TypeFloatToInt, kAF1, kValueI),
    flow("flow/sequence", FlowSequence, kNone, kNone, kIn, kNoFlows, ConfigRule::Sequence),
    flow("flow/branch", FlowBranch, kConditionIn, kNone, kIn, kTrueFalse),
    flow("flow/switch", FlowSwitch, kSelectionIn, kNone, kIn, kDefault, ConfigRule::Cases),
    flow("flow/while", FlowWhile, kConditionIn, kNone, kIn, kLoop),
    flow("flow/for", FlowFor, kForIn, kIndexOut, kIn, kLoop, ConfigRule::InitialIndex),
    flow("flow/doN", FlowDoN, kNIn, kCurrentCountOut, kInReset, kOut),
    flow("flow/multiGate", FlowMultiGate, kNone, kLastIndexOut, kInReset, kNoFlows, ConfigRule::MultiGate),
    flow("flow/waitAll", FlowWaitAll, kNone, kRemainingInputsOut, kReset, kOutCompleted, ConfigRule::InputFlows),
    flow("flow/throttle", FlowThrottle, kDurationIn, kLastRemainingTimeOut, kInReset, kOutErr),
    flow("flow/setDelay", FlowSetDelay, kDurationIn, kLastDelayOut, kInCancel, kOutErrDone),
    flow("flow/cancelDelay", FlowCancelDelay, kDelayIn, kNone, kIn, kOut),
    flow("variable/get", VariableGet, kNone, kValueAny, kNoFlows, kNoFlows, ConfigRule::Variable),
    flow("variable/set", VariableSet, kNone, kNone, kIn, kOut, ConfigRule::Variables), // + one socket per variable
    flow("variable/interpolate", VariableInterpolate, kInterpolateIn, kNone, kIn, kOutErrDone,
         ConfigRule::VariableInterpolate),
    flow("pointer/get", PointerGet, kNone, kValueAnyValid, kNoFlows, kNoFlows, ConfigRule::Pointer), // + parameters
    flow("pointer/set", PointerSet, kValueAny, kNone, kIn, kOutErr, ConfigRule::Pointer),
    flow("pointer/interpolate", PointerInterpolate, kInterpolateIn, kNone, kIn, kOutErrDone, ConfigRule::Pointer),
    flow("animation/start", AnimationStart, kAnimationStartIn, kNone, kIn, kOutErrDone),
    flow("animation/stop", AnimationStop, kAnimationIn, kNone, kIn, kOutErr),
    flow("animation/stopAt", AnimationStopAt, kAnimationStopAtIn, kNone, kIn, kOutErrDone),
    flow("event/onStart", EventOnStart, kNone, kEventOut, kNoFlows, kOut),
    flow("event/onTick", EventOnTick, kNone, kOnTickOut, kNoFlows, kOut),
    flow("event/stopPropagation", EventStopPropagation, kStopPropagationIn, kNone, kIn, kOut),
    flow("event/receive", EventReceive, kNone, kEventOut, kNoFlows, kOut, ConfigRule::Event), // + the event's values
    flow("event/send", EventSend, kNone, kNone, kIn, kOut, ConfigRule::Event),                // + the event's values
    flow("debug/log", DebugLog, kNone, kNone, kIn, kOut, ConfigRule::Log),                    // + message parameters
    flow("event/onSelect", EventOnSelect, kNone, kOnSelectOut, kNoFlows, kOut, ConfigRule::NodeIndex,
         "KHR_node_selectability"),
    flow("event/onHoverIn", EventOnHoverIn, kNone, kOnHoverOut, kNoFlows, kOut, ConfigRule::NodeIndex,
         "KHR_node_hoverability"),
    flow("event/onHoverOut", EventOnHoverOut, kNone, kOnHoverOut, kNoFlows, kOut, ConfigRule::NodeIndex,
         "KHR_node_hoverability"),
};

constexpr bool codesInOrder() {
    for (size_t i = 0; i < std::size(kTable); ++i) {
        if (static_cast<size_t>(kTable[i].code) != i + 1) {
            return false;
        }
    }
    return true;
}
static_assert(codesInOrder(), "the table order must be the OpCode order: operation() indexes by code");

} // namespace

std::span<const OpDef> operationTable() {
    return kTable;
}

const OpDef* findOperation(std::string_view name, std::string_view extension) {
    static const std::unordered_map<std::string_view, const OpDef*> byName = [] {
        std::unordered_map<std::string_view, const OpDef*> m;
        for (const OpDef& op : kTable) {
            m.emplace(op.name, &op);
        }
        return m;
    }();
    const auto it = byName.find(name);
    return it != byName.end() && it->second->extension == extension ? it->second : nullptr;
}

const OpDef& operation(OpCode code) {
    return kTable[static_cast<size_t>(code) - 1];
}

uint32_t overloadCount(const OpDef& op) {
    uint32_t n = 1;
    for (const Sockets sockets : {op.inputs, op.outputs}) {
        for (const SocketDef& s : sockets) {
            n = std::max(n, static_cast<uint32_t>(std::popcount(s.types)));
        }
    }
    return n;
}

Type overloadType(const SocketDef& socket, uint32_t n) {
    uint32_t bits = socket.types;
    if (std::popcount(bits) > 1) {
        for (; n > 0; --n) {
            bits &= bits - 1; // drop the lowest type
        }
    }
    return static_cast<Type>(std::countr_zero(bits));
}

} // namespace eng::interactivity
