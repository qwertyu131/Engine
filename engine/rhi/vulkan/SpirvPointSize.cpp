#include "SpirvPointSize.h"

#include <cstddef>
#include <initializer_list>

namespace eng::rhi::vk {

namespace {

// SPIR-V 1.6, 2.3 (layout of a module: header, ..., entry points, ..., debug, annotations, types and globals, functions) and 3.
constexpr uint32_t kMagic = 0x07230203;
constexpr size_t kHeader = 5;
constexpr uint32_t kOpEntryPoint = 15, kOpTypeFloat = 22, kOpTypePointer = 32, kOpConstant = 43, kOpFunction = 54, kOpVariable = 59,
                   kOpStore = 62, kOpDecorate = 71, kOpMemberDecorate = 72, kOpLabel = 248, kOpFunctionEnd = 56;
constexpr uint32_t kVertex = 0, kOutput = 3, kDecorationBuiltIn = 11, kBuiltInPointSize = 1, kOne = 0x3F800000;

struct Insertion {
    size_t at = 0;
    std::vector<uint32_t> words;
};

// The words of a literal string (3.: UTF-8, zero-terminated, padded to a word) that starts at `words[0]`; 0: not `text`.
size_t literalWords(std::span<const uint32_t> words, std::string_view text) {
    const size_t n = text.size() / 4 + 1;
    if (words.size() < n) {
        return 0;
    }
    for (size_t i = 0; i < n * 4; ++i) {
        const auto c = static_cast<char>((words[i / 4] >> (8 * (i % 4))) & 0xFF);
        if (c != (i < text.size() ? text[i] : '\0')) {
            return 0;
        }
    }
    return n;
}

void add(std::vector<uint32_t>& out, uint32_t op, std::initializer_list<uint32_t> operands) {
    out.push_back(static_cast<uint32_t>(operands.size() + 1) << 16 | op);
    out.insert(out.end(), operands);
}

} // namespace

std::vector<uint32_t> withPointSize(std::span<const uint32_t> words, std::string_view entry) {
    if (words.size() < kHeader || words[0] != kMagic) {
        return {};
    }
    size_t entryPoint = 0;
    size_t annotations = 0;
    size_t functions = 0;
    size_t firstStatement = 0; // after the variables of the first block, which have to stay in front
    uint32_t function = 0;
    uint32_t floatType = 0;
    bool inEntry = false;
    bool inFirstBlock = false;
    for (size_t at = kHeader; at < words.size();) {
        const uint32_t op = words[at] & 0xFFFF;
        const size_t count = words[at] >> 16;
        if (count == 0 || count > words.size() - at) {
            return {};
        }
        const std::span<const uint32_t> in = words.subspan(at, count);
        const size_t next = at + count;
        if (op == kOpEntryPoint && count > 3 && in[1] == kVertex && literalWords(in.subspan(3), entry) != 0) {
            entryPoint = at;
            function = in[2];
        } else if (op == kOpDecorate || op == kOpMemberDecorate) {
            annotations = annotations == 0 ? at : annotations;
            const size_t decoration = op == kOpDecorate ? 2 : 3;
            if (count > decoration + 1 && in[decoration] == kDecorationBuiltIn && in[decoration + 1] == kBuiltInPointSize) {
                return {words.begin(), words.end()};
            }
        } else if (op == kOpTypeFloat && count == 3 && in[2] == 32) {
            floatType = in[1];
        } else if (op == kOpFunction && count == 5) {
            functions = functions == 0 ? at : functions;
            inEntry = function != 0 && in[2] == function;
        } else if (op == kOpLabel && inEntry) {
            inFirstBlock = firstStatement == 0;
            firstStatement = inFirstBlock ? next : firstStatement;
        } else if (op == kOpVariable && inEntry && inFirstBlock) {
            firstStatement = next;
        } else if (op == kOpFunctionEnd) {
            inEntry = false;
        }
        at = next;
    }
    if (entryPoint == 0 || annotations == 0 || functions == 0 || firstStatement == 0 || floatType == 0) {
        return {};
    }

    const uint32_t pointer = words[3]; // the ids of a module are below its bound
    const uint32_t one = pointer + 1;
    const uint32_t variable = pointer + 2;
    Insertion insertions[4];
    insertions[0].at = entryPoint + (words[entryPoint] >> 16);
    insertions[0].words = {variable}; // one more interface variable
    insertions[1].at = annotations;
    add(insertions[1].words, kOpDecorate, {variable, kDecorationBuiltIn, kBuiltInPointSize});
    insertions[2].at = functions;
    add(insertions[2].words, kOpTypePointer, {pointer, kOutput, floatType});
    add(insertions[2].words, kOpConstant, {floatType, one, kOne});
    add(insertions[2].words, kOpVariable, {pointer, variable, kOutput});
    insertions[3].at = firstStatement;
    add(insertions[3].words, kOpStore, {variable, one});

    std::vector<uint32_t> out;
    out.reserve(words.size() + 24);
    size_t from = 0;
    for (const Insertion& i : insertions) {
        out.insert(out.end(), words.begin() + static_cast<std::ptrdiff_t>(from), words.begin() + static_cast<std::ptrdiff_t>(i.at));
        out.insert(out.end(), i.words.begin(), i.words.end());
        from = i.at;
    }
    out.insert(out.end(), words.begin() + static_cast<std::ptrdiff_t>(from), words.end());
    out[entryPoint] += 1u << 16;
    out[3] = variable + 1;
    return out;
}

} // namespace eng::rhi::vk
