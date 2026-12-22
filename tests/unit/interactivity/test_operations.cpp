// The operation table (plan F16 Task 1).
#include "interactivity/Operations.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <ostream>
#include <set>
#include <string>
#include <vector>

using namespace eng::interactivity;

TEST_SUITE("interactivity.operations") {

TEST_CASE("operations.table: 138 unique names, the counts of the specification per group") {
    std::set<std::string_view> names;
    std::map<std::string, int> core;
    std::map<std::string, std::vector<std::string>> extensions;
    for (const OpDef& op : operationTable()) {
        CAPTURE(op.name);
        CHECK(names.insert(op.name).second);
        if (op.extension.empty()) {
            ++core[std::string(op.name.substr(0, op.name.find('/')))];
        } else {
            extensions[std::string(op.extension)].emplace_back(op.name);
        }
        CHECK(&operation(op.code) == &op);
        CHECK(findOperation(op.name, op.extension) == &op);
    }
    CHECK(operationTable().size() == 138);
    CHECK(names.size() == 138);
    CHECK(core == std::map<std::string, int>{{"math", 102}, {"flow", 11}, {"type", 6}, {"event", 5}, {"variable", 3},
                                             {"pointer", 3}, {"animation", 3}, {"ref", 1}, {"debug", 1}});
    CHECK(extensions == std::map<std::string, std::vector<std::string>>{
                            {"KHR_node_selectability", {"event/onSelect"}},
                            {"KHR_node_hoverability", {"event/onHoverIn", "event/onHoverOut"}}});
}

TEST_CASE("operations: names are case-sensitive and belong to one extension") {
    CHECK(findOperation("math/Add", {}) == nullptr);
    CHECK(findOperation("math/add", "KHR_node_selectability") == nullptr);
    CHECK(findOperation("event/onSelect", {}) == nullptr);
    CHECK(findOperation("event/onSelect", "KHR_node_hoverability") == nullptr);
}

TEST_CASE("operations: overloads") {
    const auto overloads = [](const char* name) { // one "in,in>out" text per overload
        const OpDef* op = findOperation(name, {});
        REQUIRE(op != nullptr);
        std::vector<std::string> list;
        for (uint32_t n = 0; n < overloadCount(*op); ++n) {
            std::string s;
            for (const SocketDef& i : op->inputs) {
                s += std::string(s.empty() ? "" : ",") + std::string(typeName(overloadType(i, n)));
            }
            for (const SocketDef& o : op->outputs) {
                s += ">" + std::string(typeName(overloadType(o, n)));
            }
            list.push_back(s);
        }
        std::sort(list.begin(), list.end());
        return list;
    };
    CHECK(overloads("math/add") ==
          std::vector<std::string>{"float,float>float", "float2,float2>float2", "float2x2,float2x2>float2x2",
                                   "float3,float3>float3", "float3x3,float3x3>float3x3", "float4,float4>float4",
                                   "float4x4,float4x4>float4x4", "int,int>int"});
    CHECK(overloads("math/transform") ==
          std::vector<std::string>{"float2,float2x2>float2", "float3,float3x3>float3", "float4,float4x4>float4"});
    CHECK(overloads("math/slerp") ==
          std::vector<std::string>{"float2,float2,float>float2", "float3,float3,float>float3"});
    CHECK(overloads("math/normalize") == std::vector<std::string>{"float2>float2>bool", "float3>float3>bool",
                                                                  "float4>float4>bool", "float>float>bool"});
    CHECK(overloads("math/lt") == std::vector<std::string>{"float,float>bool", "int,int>bool"});
    CHECK(overloads("math/not") == std::vector<std::string>{"bool>bool", "int>int"});
    CHECK(overloads("math/eq").size() == 9);     // bool, int, 4 vectors, 3 matrices
    CHECK(overloads("math/select").size() == 11); // every type, ref and custom included
    CHECK(overloads("math/cross") == std::vector<std::string>{"float3,float3>float3"});
}

} // TEST_SUITE
