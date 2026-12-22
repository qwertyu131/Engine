#include "interactivity/Evaluator.h"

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
    : m_graph(graph), m_source(source), m_rng(rng), m_values(graph.outputs.size()), m_epochs(graph.outputs.size(), 0) {}

bool Evaluator::cached(uint32_t node, uint32_t output) const {
    return m_epochs[m_graph.nodes[node].firstOutput + output] == m_epoch;
}

Value Evaluator::fetch(const Graph::Input& in) const {
    if (in.node != Graph::kNoNode) {
        return m_values[m_graph.nodes[in.node].firstOutput + in.index];
    }
    const Constant& c = m_graph.constants[in.index];
    return c.refPointer < 0 ? c.value : m_source.refLiteral(static_cast<uint32_t>(c.refPointer));
}

void Evaluator::compute(uint32_t node, uint32_t output) {
    const Graph::Node& n = m_graph.nodes[node];
    m_evaluations += 1 + n.inputCount / 16;
    if (!isPure(n.op)) {
        // read() may call input(), which uses the members below; the result is stored after it returns.
        Value v = m_source.read(node, output);
        m_values[n.firstOutput + output] = v;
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
            m_in.push_back(fetch(m_graph.inputs[n.firstInput + i]));
        }
        evalPure(n.op, m_in, std::span(m_values).subspan(n.firstOutput, n.outputCount));
    }
    for (uint32_t i = 0; i < n.outputCount; ++i) {
        m_epochs[n.firstOutput + i] = m_epoch;
    }
}

Value Evaluator::input(uint32_t node, uint32_t socket) {
    const Graph::Input& in = m_graph.inputs[m_graph.nodes[node].firstInput + socket];
    if (in.node == Graph::kNoNode || cached(in.node, in.index)) {
        return fetch(in);
    }
    // Depth first: a node stays on the stack until all of its inputs are cached. `base` keeps the entries of an outer
    // call (ValueSource::read -> input) out of this loop.
    const size_t base = m_stack.size();
    m_stack.push_back({in.node, in.index});
    while (m_stack.size() > base) {
        const Pending top = m_stack.back();
        if (cached(top.node, top.output)) { // reached twice through different consumers
            m_stack.pop_back();
            continue;
        }
        const Graph::Node& n = m_graph.nodes[top.node];
        const size_t before = m_stack.size();
        if (isPure(n.op) || n.op == OpCode::PointerGet) {
            for (uint32_t i = n.inputCount; i > 0; --i) { // reversed: input 0 is evaluated first
                const Graph::Input& source = m_graph.inputs[n.firstInput + i - 1];
                if (source.node != Graph::kNoNode && !cached(source.node, source.index)) {
                    m_stack.push_back({source.node, source.index});
                }
            }
        }
        if (m_stack.size() == before) {
            m_stack.pop_back();
            compute(top.node, top.output);
        }
    }
    return fetch(in);
}

} // namespace eng::interactivity
