#pragma once
// Value evaluation (plan F16 Task 2): the math, type and ref operations as pure functions, and the evaluator that
// resolves the value sockets of a graph.
#include "interactivity/Graph.h"

#include <cstdint>
#include <span>
#include <vector>

namespace eng::interactivity {

// Evaluates a pure operation (isPure, except math/random, which needs an Rng). `in` has one entry per compiled input
// (Graph.h: math/switch and math/quatFromAngles carry their configuration as int inputs), `out` one per output value
// socket in table order; `out` is overwritten. The input types select the overload.
void evalPure(OpCode op, std::span<const Value> in, std::span<Value> out);

// Deterministic random numbers (SplitMix64); the same seed gives the same sequence on every platform.
class Rng {
public:
    explicit Rng(uint64_t seed) : m_state(seed) {}
    double next01();            // [0, 1), 53 random bits
    uint32_t below(uint32_t n); // [0, n), n > 0
private:
    uint64_t next();
    uint64_t m_state;
};

// The values the evaluator cannot compute: outputs of stateful nodes (events, loops, variables, pointer/get, ...) and
// ref literals.
struct ValueSource {
    virtual ~ValueSource() = default;
    // For a pointer/get node its inputs are evaluated before this call, so Evaluator::input() of them does not recurse.
    virtual Value read(uint32_t node, uint32_t output) = 0;
    // Graph::refPointers[index] resolved against the asset.
    virtual Value refLiteral([[maybe_unused]] uint32_t index) { return defaultValue(Type::Ref); }
};

class Evaluator {
public:
    Evaluator(const Graph& graph, ValueSource& source, Rng& rng);

    // The value of input socket `socket` of `node` (compiled order, Graph.h). Every output is computed at most once until
    // invalidate(): a chain of math/add whose inputs share a node stays linear, and math/random keeps its value.
    Value input(uint32_t node, uint32_t socket);

    // Called at every flow activation, and whenever the state behind the ValueSource changes.
    void invalidate() { ++m_epoch; }

    // Nodes evaluated (or read) so far, one more per 16 inputs of a node; counted against the tick budget.
    uint64_t evaluations() const { return m_evaluations; }

private:
    struct Pending {
        uint32_t node;
        uint32_t output;
    };
    bool cached(uint32_t node, uint32_t output) const;
    Value fetch(const Graph::Input& in) const; // a constant or a cached output
    void compute(uint32_t node, uint32_t output);

    const Graph& m_graph;
    ValueSource& m_source;
    Rng& m_rng;
    uint64_t m_epoch = 1;
    uint64_t m_evaluations = 0;
    std::vector<Value> m_values;    // per graph output
    std::vector<uint64_t> m_epochs; // per graph output: the epoch of m_values
    std::vector<Pending> m_stack;   // explicit, so a chain of 60000 nodes does not use the C++ stack
    std::vector<Value> m_in, m_out;
};

} // namespace eng::interactivity
