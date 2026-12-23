#include "interactivity/Evaluator.h"

#include <algorithm>

namespace eng::interactivity {

uint64_t Rng::next() {
    m_state += 0x9E3779B97F4A7C15ull;
    uint64_t z = m_state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

double Rng::next01() {
    return static_cast<double>(next() >> 11) * 0x1.0p-53;
}

uint32_t Rng::below(uint32_t n) {
    return static_cast<uint32_t>(((next() >> 32) * n) >> 32);
}

Evaluator::Evaluator(const Graph& graph, ValueSource& source, Rng& rng)
    : m_graph(graph), m_source(source), m_rng(rng), m_values(graph.outputs.size()), m_epochs(graph.outputs.size(), 0) {
    m_epochs.push_back(UINT64_MAX);
    m_sources.reserve(graph.inputs.size());
    for (const Graph::Input& in : graph.inputs) {
        Source& s = m_sources.emplace_back();
        if (in.node != Graph::kNoNode) {
            s.output = graph.nodes[in.node].firstOutput + in.index;
            s.value = &m_values[s.output];
        } else {
            const Constant& c = graph.constants[in.index];
            s.output = static_cast<uint32_t>(graph.outputs.size());
            s.value = c.refPointer < 0 ? &c.value : nullptr;
        }
    }
    m_random.resize(m_epochs.size());
    for (const Graph::Node& n : graph.nodes) { // the inputs come from earlier nodes
        bool random = n.op == OpCode::MathRandom;
        for (uint32_t i = 0; i < n.inputCount && (isPure(n.op) || n.op == OpCode::PointerGet); ++i) {
            random = random || m_random[m_sources[n.firstInput + i].output];
        }
        std::fill_n(m_random.begin() + n.firstOutput, n.outputCount, random ? uint8_t{1} : uint8_t{0});
    }
}

const Value& Evaluator::fetch(uint32_t input) const {
    const Value* const value = m_sources[input].value;
    return value ? *value : m_source.refLiteral(static_cast<uint32_t>(m_graph.constants[m_graph.inputs[input].index].refPointer));
}

void Evaluator::compute(uint32_t node, uint32_t output) {
    const Graph::Node& n = m_graph.nodes[node];
    m_evaluations += 1 + n.inputCount / 16;
    if (!isPure(n.op)) {
        // read() may call input(), which uses the members below; the result is stored after it returns.
        m_values[n.firstOutput + output] = m_source.read(node, output);
        m_epochs[n.firstOutput + output] = m_epoch;
        return;
    }
    if (n.op == OpCode::MathRandom) {
        Value v = defaultValue(Type::Float);
        v.f[0] = m_rng.next01();
        m_values[n.firstOutput] = v;
    } else {
        m_in.clear();
        for (uint32_t i = 0; i < n.inputCount; ++i) {
            m_in.push_back(&fetch(n.firstInput + i));
        }
        evalPure(n.op, Inputs(m_in), std::span(m_values).subspan(n.firstOutput, n.outputCount));
    }
    for (uint32_t i = 0; i < n.outputCount; ++i) {
        m_epochs[n.firstOutput + i] = m_epoch;
    }
}

const Value& Evaluator::input(uint32_t node, uint32_t socket) {
    const uint32_t wanted = m_graph.nodes[node].firstInput + socket;
    if (cached(m_sources[wanted].output)) {
        return fetch(wanted);
    }
    // Depth first: a node stays on the stack until all of its inputs are cached. `base` keeps the entries of an outer
    // call (ValueSource::read -> input) out of this loop.
    const size_t base = m_stack.size();
    m_stack.push_back({m_graph.inputs[wanted].node, m_graph.inputs[wanted].index, false});
    while (m_stack.size() > base) {
        const Pending top = m_stack.back();
        const Graph::Node& n = m_graph.nodes[top.node];
        if (cached(n.firstOutput + top.output)) { // reached twice through different consumers
            m_stack.pop_back();
            continue;
        }
        const size_t before = m_stack.size();
        if (!top.expanded && (isPure(n.op) || n.op == OpCode::PointerGet)) {
            m_stack.back().expanded = true;
            for (uint32_t i = n.firstInput + n.inputCount; i > n.firstInput; --i) { // reversed: input 0 is evaluated first
                if (!cached(m_sources[i - 1].output)) {
                    m_stack.push_back({m_graph.inputs[i - 1].node, m_graph.inputs[i - 1].index, false});
                }
            }
        }
        if (m_stack.size() == before) {
            m_stack.pop_back();
            compute(top.node, top.output);
        }
    }
    return fetch(wanted);
}

} // namespace eng::interactivity
