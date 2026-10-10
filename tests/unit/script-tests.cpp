#include "engine/script/script.hpp"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

fps::script::Node event(std::uint64_t id, std::string name) {
    using namespace fps::script;
    return {id, Op::Event, std::move(name), {{"then", Type::Execution, true, false}}, false};
}
fps::script::Node node(std::uint64_t id, fps::script::Op op, std::string name = {}) {
    using namespace fps::script;
    return {id,
            op,
            std::move(name),
            {{"in", Type::Execution, false, false}, {"then", Type::Execution, true, false}},
            false};
}
} // namespace

int main() {
    try {
        using namespace fps::script;
        Graph graph;
        graph.variables.push_back({"hits", Type::Integer, std::int64_t{0}});
        graph.nodes = {event(1, "OnHit"), node(2, Op::Add, "hits"), node(3, Op::Delay),
                       node(4, Op::Log, "hit-resumed")};
        graph.nodes[1].value = std::int64_t{1};
        graph.nodes[2].value = 0.25;
        graph.links = {{1, "then", 2, "in"}, {2, "then", 3, "in"}, {3, "then", 4, "in"}};

        const auto serialized = serialize(graph);
        const auto decoded = deserialize(serialized);
        require(decoded.nodes.size() == graph.nodes.size() && decoded.links == graph.links &&
                    decoded.variables.size() == graph.variables.size(),
                "versioned graph serialization must round-trip");
        require(serialize(decoded) == serialized, "graph serialization must be stable");

        auto program = compile(graph);
        require(program.valid(), "valid graph must compile");
        Instance first(program), second(program);
        require(first.emit("OnHit") && second.emit("OnHit"), "named event must dispatch");
        require(std::get<std::int64_t>(first.variables().at("hits")) == 1 &&
                    std::get<std::int64_t>(second.variables().at("hits")) == 1,
                "instances must keep independent variable storage");
        require(first.logs().empty(), "delay must suspend execution");
        require(first.advance(.24) && first.logs().empty(),
                "explicit delay time must be respected");
        require(first.advance(.01) && first.logs().size() == 1,
                "latent continuation must resume on explicit time advance");
        require(second.advance(.25) && second.logs() == first.logs(),
                "identical inputs must produce deterministic logs");

        Graph flow;
        auto branch = node(61, Op::Branch);
        branch.value = true;
        branch.pins.push_back({"false", Type::Execution, true, false});
        flow.nodes = {event(60, "Flow"), branch, node(62, Op::Log, "taken"),
                      node(63, Op::Log, "skipped")};
        flow.links = {{60, "then", 61, "in"}, {61, "then", 62, "in"}, {61, "false", 63, "in"}};
        Instance branchInstance(compile(flow));
        require(branchInstance.emit("Flow") &&
                    branchInstance.logs() == std::vector<std::string>{"taken"},
                "branch must follow the selected execution output only");

        Graph sequence;
        auto sequenceNode = node(71, Op::Sequence);
        sequenceNode.pins.push_back({"second", Type::Execution, true, false});
        sequence.nodes = {event(70, "Sequence"), sequenceNode, node(72, Op::Log, "first"),
                          node(73, Op::Log, "second")};
        sequence.links = {{70, "then", 71, "in"}, {71, "then", 72, "in"}, {71, "second", 73, "in"}};
        Instance sequenceInstance(compile(sequence));
        require(sequenceInstance.emit("Sequence") &&
                    sequenceInstance.logs() == std::vector<std::string>{"first", "second"},
                "sequence must execute outgoing branches in authored link order");

        Graph invalid = graph;
        invalid.links.push_back({1, "missing", 2, "in"});
        const auto badPin = compile(invalid);
        require(!badPin.valid() && badPin.diagnostics.front().nodeId == 2,
                "compiler diagnostics must identify the affected node id");

        Graph mismatch;
        auto source = node(40, Op::Constant);
        source.pins.push_back({"value", Type::Float, true, false});
        auto destination = node(41, Op::SetVariable, "missing");
        destination.pins.push_back({"value", Type::Integer, false, true});
        mismatch.nodes = {source, destination};
        mismatch.links.push_back({40, "value", 41, "value"});
        const auto mismatchProgram = compile(mismatch);
        require(!mismatchProgram.valid() &&
                    std::any_of(
                        mismatchProgram.diagnostics.begin(), mismatchProgram.diagnostics.end(),
                        [](const Diagnostic &diagnostic) {
                            return diagnostic.nodeId == 41 &&
                                   diagnostic.message.find("type mismatch") != std::string::npos;
                        }),
                "typed link mismatch must identify its destination node");

        Graph wrongVariableType;
        wrongVariableType.variables.push_back({"count", Type::Integer, std::int64_t{0}});
        wrongVariableType.nodes.push_back(node(45, Op::SetVariable, "count"));
        wrongVariableType.nodes.back().value = std::string("wrong");
        const auto wrongVariableProgram = compile(wrongVariableType);
        require(!wrongVariableProgram.valid(),
                "variable assignment types must be checked at compile time");

        Graph overflow;
        overflow.variables.push_back(
            {"count", Type::Integer, std::numeric_limits<std::int64_t>::max()});
        overflow.nodes = {event(46, "Increment"), node(47, Op::Add, "count")};
        overflow.nodes.back().value = std::int64_t{1};
        overflow.links = {{46, "then", 47, "in"}};
        Instance overflowInstance(compile(overflow));
        require(!overflowInstance.emit("Increment") &&
                    overflowInstance.failure().find("overflow") != std::string::npos,
                "integer arithmetic overflow must fail safely");

        Graph cycle;
        auto cycleEvent = event(50, "OnBegin");
        cycleEvent.pins.push_back({"in", Type::Execution, false, false});
        cycle.nodes = {cycleEvent, node(51, Op::Sequence)};
        cycle.links = {{50, "then", 51, "in"}, {51, "then", 50, "in"}};
        const auto cycleProgram = compile(cycle);
        require(!cycleProgram.valid() &&
                    std::any_of(cycleProgram.diagnostics.begin(), cycleProgram.diagnostics.end(),
                                [](const Diagnostic &diagnostic) {
                                    return diagnostic.message.find("cycle") != std::string::npos;
                                }),
                "execution cycle without a delay must be rejected");

        Graph longChain;
        longChain.nodes.push_back(event(1, "OnBegin"));
        for (std::uint64_t i = 2; i < 8; ++i)
            longChain.nodes.push_back(node(i, Op::Log, "step"));
        for (std::uint64_t i = 1; i < 7; ++i)
            longChain.links.push_back({i, "then", i + 1, "in"});
        Instance bounded(compile(longChain), {.instructionsPerEvent = 3, .callDepth = 4});
        require(!bounded.emit("OnBegin") &&
                    bounded.failure().find("instruction budget") != std::string::npos,
                "instruction budget exhaustion must fail deterministically");

        int calls = 0;
        int nativeEvents = 0;
        Graph boundGraph;
        boundGraph.nodes = {event(20, "Go"), node(21, Op::Call, "mark"),
                            node(22, Op::EmitEvent, "native")};
        boundGraph.links = {{20, "then", 21, "in"}, {21, "then", 22, "in"}};
        Bindings liveBindings;
        liveBindings.addFunction("mark", {"mark", {}, {}}, [&](const auto &) {
            ++calls;
            return std::vector<Value>{};
        });
        liveBindings.addEvent("native", [&](const auto &) { ++nativeEvents; });
        Instance bound(compile(boundGraph, liveBindings), {}, liveBindings);
        require(bound.emit("Go") && calls == 1 && nativeEvents == 1,
                "graphs must invoke registered native functions and events");
        Graph unknown;
        unknown.nodes.push_back(node(12, Op::Call, "missing"));
        const auto unknownProgram = compile(unknown, liveBindings);
        require(!unknownProgram.valid() && unknownProgram.diagnostics.front().nodeId == 12,
                "unknown functions must be rejected with a node id");

        Graph recursive;
        recursive.nodes = {event(30, "Loop"), node(31, Op::Call, "reenter")};
        recursive.links = {{30, "then", 31, "in"}};
        Instance *recursiveInstance = nullptr;
        Bindings recursiveBindings;
        recursiveBindings.addFunction("reenter", {"reenter", {}, {}}, [&](const auto &) {
            if (recursiveInstance)
                (void)recursiveInstance->emit("Loop");
            return std::vector<Value>{};
        });
        Instance limitedDepth(compile(recursive, recursiveBindings),
                              {.instructionsPerEvent = 128, .callDepth = 3}, recursiveBindings);
        recursiveInstance = &limitedDepth;
        require(!limitedDepth.emit("Loop") &&
                    limitedDepth.failure().find("call-depth") != std::string::npos,
                "recursive native re-entry must be stopped by the call-depth budget");

        // ---- Graph v2: arguments, result variables, event payloads, v1 migration ----
        {
            const std::string v1 = R"(fps-graph 1
node 1 event "OnBegin" bool "false" 1 "then" exec 1 0
)";
            const auto migrated = deserialize(v1);
            require(migrated.nodes.size() == 1 && migrated.nodes[0].arguments.empty() &&
                        migrated.nodes[0].result.empty(),
                    "a version 1 graph migrates to version 2 without arguments");
            require(serialize(migrated).rfind("fps-graph 2", 0) == 0, "migrated graphs save as v2");

            Graph g;
            g.variables = {{"Open", Type::Boolean, false},
                           {"Name", Type::String, std::string("none")},
                           {"Total", Type::Float, 0.0}};
            Node begin = event(1, "Go");
            Node query = node(2, Op::Call, "Query");
            query.result = "Open";
            Argument fromName;
            fromName.kind = Argument::Kind::Variable;
            fromName.variable = "Name";
            query.arguments = {fromName};
            Node branchNode;
            branchNode.id = 3;
            branchNode.op = Op::Branch;
            branchNode.pins = {{"in", Type::Execution, false, false},
                               {"true", Type::Execution, true, false},
                               {"false", Type::Execution, true, false}};
            Argument condition;
            condition.kind = Argument::Kind::Variable;
            condition.variable = "Open";
            branchNode.arguments = {condition};
            Node yes = node(4, Op::SetVariable, "Name");
            Argument payload;
            payload.kind = Argument::Kind::EventArg;
            payload.index = 0;
            yes.arguments = {payload};
            Node no = node(5, Op::Log, "closed");
            g.nodes = {begin, query, branchNode, yes, no};
            g.links = {{1, "then", 2, "in"},
                       {2, "then", 3, "in"},
                       {3, "true", 4, "in"},
                       {3, "false", 5, "in"}};
            const auto text = serialize(g);
            const auto roundTrip = deserialize(text);
            require(roundTrip.nodes[1].result == "Open" &&
                        roundTrip.nodes[1].arguments.size() == 1 &&
                        roundTrip.nodes[1].arguments[0].variable == "Name" &&
                        roundTrip.nodes[3].arguments[0].kind == Argument::Kind::EventArg &&
                        serialize(roundTrip) == text,
                    "arguments and result variables round-trip");
            Bindings natives;
            natives.addFunction("Query", {"Query", {Type::String}, {Type::Boolean}},
                                [](const std::vector<Value> &a) {
                                    return std::vector<Value>{std::get<std::string>(a.at(0)) ==
                                                              "none"};
                                });
            const auto v2Program = compile(g, natives);
            require(v2Program.valid(), "a graph using arguments compiles");
            Instance v2Instance(v2Program, {}, natives);
            require(v2Instance.emit("Go", {std::string("renamed")}), "event with a payload runs");
            require(std::get<bool>(v2Instance.variables().at("Open")) &&
                        std::get<std::string>(v2Instance.variables().at("Name")) == "renamed",
                    "call result feeds a branchNode and the event payload sets a variable");
            Instance other(v2Program, {}, natives);
            require(other.emit("Go", {std::string("later")}),
                    "the same program runs again with its own variables");

            auto badArity = g;
            badArity.nodes[1].arguments.clear();
            require(!compile(badArity, natives).valid(), "wrong argument count is a compile error");
            auto badResult = g;
            badResult.nodes[1].result = "Total";
            require(!compile(badResult, natives).valid(),
                    "result type mismatch is a compile error");
            auto badVariable = g;
            badVariable.nodes[1].arguments[0].variable = "Missing";
            require(!compile(badVariable, natives).valid(),
                    "unknown argument variable is a compile error");
            auto badBranch = g;
            badBranch.nodes[2].arguments[0].variable = "Name";
            require(!compile(badBranch, natives).valid(),
                    "a non-bool branchNode condition is a compile error");
            require(toString(0.5) == "0.5" && toString(std::int64_t{7}) == "7" &&
                        toDouble(std::int64_t{3}) == 3 && toBool(std::int64_t{2}) &&
                        toInteger(2.6) == 3,
                    "value coercions");
        }

        const auto future = std::string("fps-graph 3") + serialized.substr(serialized.find('\n'));
        bool rejected = false;
        try {
            (void)deserialize(future);
        } catch (const std::exception &) {
            rejected = true;
        }
        require(rejected, "unsupported graph versions must fail instead of silently loading");
        std::cout
            << "Script graph serialization, compilation, execution, latency and limits passed\n";
        return 0;
    } catch (const std::exception &exception) {
        std::cerr << "Script tests failed: " << exception.what() << '\n';
        return 1;
    }
}
