#pragma once
// A validated, compiled behaviour graph (plan F16 Task 1; KHR_interactivity "JSON Syntax"). parseInteractivity checks the
// whole default graph once; everything after it works on indices and needs no further checks.
#include "interactivity/Operations.h"
#include "interactivity/Pointer.h"
#include "interactivity/Value.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace eng::interactivity {

// The defaults are the cvar defaults (Cvars.h). A graph over a limit is rejected.
struct Limits {
    uint32_t maxNodes = 65536;
    uint32_t maxDeclarations = 4096;
    uint32_t maxTypes = 1024;
    uint32_t maxVariables = 65536;
    uint32_t maxEvents = 4096;
    uint32_t maxSocketsPerNode = 1024; // of each kind: input values, output values, output flows; also values per event
    // Sockets of one kind in the whole graph (no cvar of its own: at least 16 per node of maxNodes). Without it 65536
    // event/receive nodes of an event with 1024 values (4 MB of JSON) compile to 67 million outputs.
    uint64_t maxSockets = 16u * 65536u;
};

// JSON nested deeper than this is not parsed (the glTF loader does not keep it either).
inline constexpr uint32_t kMaxJsonDepth = 128;

struct SocketType {
    Type type = Type::Float;
    int32_t custom = -1; // Type::Custom: the index in the graph's `types` (two custom types are different types)
    bool operator==(const SocketType&) const = default;
};

// A constant. A ref literal is a JSON pointer (Graph::refPointers); the runtime resolves it against the asset.
struct Constant {
    Value value;
    int32_t refPointer = -1;
};

struct Graph {
    static constexpr uint32_t kNoNode = UINT32_MAX;

    struct Input {
        uint32_t node = kNoNode; // the source: output `index` of this node, or constant `index` when kNoNode
        uint32_t index = 0;
        SocketType type;
    };
    struct Output {
        std::string id;
        SocketType type;
    };
    struct Flow {
        std::string id;
        uint32_t node = kNoNode; // kNoNode = not connected
        uint32_t socket = 0;     // the target's input flow: index in OpDef::flowsIn; flow/waitAll: 0 = reset, 1 + i = input i
    };

    // Socket order of a node:
    //   inputs   the table's sockets, then those of the configuration: variable/set one per variable, event/send one per
    //            event value, pointer/* one per template parameter, debug/log one per message parameter (first use order);
    //            math/switch a pair per case (the case as an int constant, then its value); math/quatFromAngles the
    //            order as an int constant (AngleOrder). So a pure operation needs only its inputs.
    //   outputs  the table's sockets, then for event/receive one per event value
    //   flows    the table's sockets, then for flow/switch one per case; flow/sequence, flow/multiGate: all of the JSON,
    //            sorted by UTF-16 code units
    struct Node {
        OpCode op = OpCode::Unsupported;
        uint32_t firstInput = 0, inputCount = 0;
        uint32_t firstOutput = 0, outputCount = 0;
        uint32_t firstFlow = 0, flowCount = 0;
        // Configuration.
        int32_t index = -1; // variable / event / pointer template / log message / glTF node (-1 = never activated)
        int32_t value = 0;  // flow/for initialIndex, flow/waitAll inputFlows, debug/log severity
        uint32_t firstInt = 0, intCount = 0; // `ints`: flow/switch cases, variable/set variables (no duplicates)
        bool isRandom = false, isLoop = false, useSlerp = false;
    };
    struct Variable {
        std::string name;
        SocketType type;
        Constant initial;
    };
    struct EventValue {
        std::string id;
        SocketType type;
        Constant initial;
    };
    struct Event {
        std::optional<std::string> id; // none = internal to the graph
        std::vector<EventValue> values;
    };
    // debug/log: `text` pieces and parameters alternate; parameter -1 = text only.
    struct MessagePart {
        std::string text;
        int32_t parameter = -1; // input socket of the node, printed after `text`
    };

    std::vector<Node> nodes;
    std::vector<Input> inputs;
    std::vector<Output> outputs;
    std::vector<Flow> flows;
    std::vector<int32_t> ints;
    std::vector<Constant> constants;
    std::vector<std::string> refPointers;
    std::vector<PointerTemplate> pointers;
    std::vector<std::vector<MessagePart>> messages;
    std::vector<Variable> variables;
    std::vector<Event> events;
};

// Constant input 3 of a math/quatFromAngles node.
enum class AngleOrder : int32_t { XYZ, XZY, YXZ, YZX, ZXY, ZYX };

// Socket order (KHR_interactivity "Socket Order"): UTF-16 code units, not UTF-8 bytes. Both are valid UTF-8.
bool utf16Less(std::string_view a, std::string_view b);

struct ParseResult {
    std::shared_ptr<const Graph> graph;
    std::vector<std::string> problems; // one text per rejection, "<JSON path>: <rule>"; empty for an accepted graph
};

// Validates the text of a root KHR_interactivity object and compiles its default graph. `graph` is null when the
// extension object, the default graph or a limit rejects it. Other graphs of the object are not looked at. What the
// specification accepts with a default (an invalid configuration of an operation that has a default one, an operation of
// an unknown extension) is not a problem.
ParseResult parseInteractivity(std::string_view json, const Limits& limits);

} // namespace eng::interactivity
