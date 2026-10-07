#include "engine/script/script.hpp"

#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <functional>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <type_traits>

namespace fps::script {
namespace {

std::string typeName(Type type) {
    switch (type) {
    case Type::Boolean:
        return "bool";
    case Type::Integer:
        return "int";
    case Type::Float:
        return "float";
    case Type::Vec3:
        return "vec3";
    case Type::String:
        return "string";
    case Type::EntityId:
        return "entity";
    case Type::Execution:
        return "exec";
    }
    throw std::runtime_error("invalid script type");
}

Type parseType(const std::string &name) {
    if (name == "bool")
        return Type::Boolean;
    if (name == "int")
        return Type::Integer;
    if (name == "float")
        return Type::Float;
    if (name == "vec3")
        return Type::Vec3;
    if (name == "string")
        return Type::String;
    if (name == "entity")
        return Type::EntityId;
    if (name == "exec")
        return Type::Execution;
    throw std::runtime_error("unknown script type '" + name + "'");
}

std::string opName(Op op) {
    switch (op) {
    case Op::Event:
        return "event";
    case Op::Constant:
        return "constant";
    case Op::SetVariable:
        return "set";
    case Op::Add:
        return "add";
    case Op::Branch:
        return "branch";
    case Op::Sequence:
        return "sequence";
    case Op::Call:
        return "call";
    case Op::EmitEvent:
        return "emit";
    case Op::Log:
        return "log";
    case Op::Delay:
        return "delay";
    }
    throw std::runtime_error("invalid script op");
}

Op parseOp(const std::string &name) {
    for (auto op : {Op::Event, Op::Constant, Op::SetVariable, Op::Add, Op::Branch, Op::Sequence,
                    Op::Call, Op::EmitEvent, Op::Log, Op::Delay})
        if (opName(op) == name)
            return op;
    throw std::runtime_error("unknown script node '" + name + "'");
}

std::string encodeValue(const Value &value) {
    std::ostringstream out;
    out << std::setprecision(17);
    std::visit(
        [&](const auto &v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, bool>)
                out << (v ? "true" : "false");
            else if constexpr (std::is_same_v<T, core::Vec3>)
                out << v.x << ' ' << v.y << ' ' << v.z;
            else if constexpr (std::is_same_v<T, std::string>)
                out << std::quoted(v);
            else
                out << v;
        },
        value);
    return out.str();
}

Value decodeValue(Type type, std::string_view input) {
    std::istringstream in{std::string(input)};
    switch (type) {
    case Type::Boolean: {
        std::string value;
        in >> value;
        if (value == "true")
            return true;
        if (value == "false")
            return false;
        break;
    }
    case Type::Integer: {
        std::int64_t value{};
        if (in >> value)
            return value;
        break;
    }
    case Type::Float: {
        double value{};
        if (in >> value && std::isfinite(value))
            return value;
        break;
    }
    case Type::Vec3: {
        core::Vec3 value;
        if (in >> value.x >> value.y >> value.z)
            return value;
        break;
    }
    case Type::String: {
        std::string value;
        if (in >> std::quoted(value))
            return value;
        break;
    }
    case Type::EntityId: {
        std::uint64_t value{};
        if (in >> value)
            return value;
        break;
    }
    case Type::Execution:
        break;
    }
    throw std::runtime_error("malformed serialized script value");
}

bool execPin(const Node &node, const std::string &name, bool output) {
    const auto found = std::find_if(node.pins.begin(), node.pins.end(), [&](const Pin &pin) {
        return pin.name == name && pin.output == output && pin.type == Type::Execution;
    });
    return found != node.pins.end();
}

} // namespace

Type typeOf(const Value &value) {
    return std::visit(
        [](const auto &item) -> Type {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, bool>)
                return Type::Boolean;
            else if constexpr (std::is_same_v<T, std::int64_t>)
                return Type::Integer;
            else if constexpr (std::is_same_v<T, double>)
                return Type::Float;
            else if constexpr (std::is_same_v<T, core::Vec3>)
                return Type::Vec3;
            else if constexpr (std::is_same_v<T, std::string>)
                return Type::String;
            else
                return Type::EntityId;
        },
        value);
}

void Bindings::addFunction(std::string name, Function signature, NativeFunction function) {
    if (name.empty() || !function || signatures.contains(name))
        throw std::invalid_argument("invalid or duplicate native script function");
    signatures.emplace(name, std::move(signature));
    functions.emplace(std::move(name), std::move(function));
}
void Bindings::addEvent(std::string name, NativeEvent event) {
    if (name.empty() || !event || events.contains(name))
        throw std::invalid_argument("invalid or duplicate native script event");
    events.emplace(std::move(name), std::move(event));
}
const Function *Bindings::function(const std::string &name) const {
    const auto it = signatures.find(name);
    return it == signatures.end() ? nullptr : &it->second;
}
const NativeFunction *Bindings::implementation(const std::string &name) const {
    const auto it = functions.find(name);
    return it == functions.end() ? nullptr : &it->second;
}
const NativeEvent *Bindings::event(const std::string &name) const {
    const auto it = events.find(name);
    return it == events.end() ? nullptr : &it->second;
}

bool Program::valid() const {
    return std::none_of(diagnostics.begin(), diagnostics.end(),
                        [](const Diagnostic &d) { return !d.warning; });
}

Program compile(const Graph &graph, const Bindings &bindings) {
    Program result;
    if (graph.nodes.size() > 2048 || graph.links.size() > 8192 || graph.variables.size() > 256 ||
        graph.functions.size() > 256) {
        result.diagnostics.push_back(
            {0, false, "graph exceeds compiler node/link/declaration limits"});
        return result;
    }
    result.variables = graph.variables;
    std::map<std::uint64_t, std::size_t> indices;
    std::map<std::uint64_t, const Node *> nodes;
    for (const auto &node : graph.nodes) {
        if (node.id == 0 || nodes.contains(node.id)) {
            result.diagnostics.push_back({node.id, false, "duplicate or zero node id"});
            continue;
        }
        nodes.emplace(node.id, &node);
        indices[node.id] = result.instructions.size();
        result.instructions.push_back({node.op, node.id, node.name, {}, node.value});
    }
    std::map<std::string, Type, std::less<>> variableTypes;
    for (const auto &variable : graph.variables) {
        if (variable.name.empty() || variable.type == Type::Execution ||
            typeOf(variable.initial) != variable.type || variableTypes.contains(variable.name))
            result.diagnostics.push_back(
                {0, false, "invalid or duplicate variable '" + variable.name + "'"});
        else
            variableTypes.emplace(variable.name, variable.type);
    }
    std::map<std::uint64_t, std::vector<std::size_t>> adjacency;
    for (const auto &link : graph.links) {
        const auto source = nodes.find(link.fromNode), target = nodes.find(link.toNode);
        if (source == nodes.end() || target == nodes.end()) {
            result.diagnostics.push_back({link.toNode, false, "link references unknown node id"});
            continue;
        }
        const auto outPin =
            std::find_if(source->second->pins.begin(), source->second->pins.end(),
                         [&](const Pin &pin) { return pin.name == link.fromPin && pin.output; });
        const auto inPin =
            std::find_if(target->second->pins.begin(), target->second->pins.end(),
                         [&](const Pin &pin) { return pin.name == link.toPin && !pin.output; });
        if (outPin == source->second->pins.end() || inPin == target->second->pins.end()) {
            result.diagnostics.push_back({link.toNode, false, "link references unknown pin"});
            continue;
        }
        if (outPin->type != inPin->type) {
            result.diagnostics.push_back(
                {link.toNode, false,
                 "pin type mismatch from node " + std::to_string(link.fromNode)});
            continue;
        }
        if (outPin->type == Type::Execution) {
            result.instructions[indices.at(link.fromNode)].successors.push_back(
                indices.at(link.toNode));
            if (source->second->op != Op::Delay)
                adjacency[link.fromNode].push_back(link.toNode);
        }
    }
    for (const auto &[id, node] : nodes) {
        if ((node->op == Op::Call || node->op == Op::EmitEvent) && node->name.empty())
            result.diagnostics.push_back({id, false, "node requires a function/event name"});
        if (node->op == Op::Call && !bindings.function(node->name))
            result.diagnostics.push_back(
                {id, false, "unknown native function '" + node->name + "'"});
        if (node->op == Op::EmitEvent && !bindings.event(node->name))
            result.diagnostics.push_back({id, false, "unknown native event '" + node->name + "'"});
        if ((node->op == Op::SetVariable || node->op == Op::Add) &&
            !variableTypes.contains(node->name))
            result.diagnostics.push_back({id, false, "unknown variable '" + node->name + "'"});
        else if (node->op == Op::SetVariable && typeOf(node->value) != variableTypes.at(node->name))
            result.diagnostics.push_back(
                {id, false, "set value type does not match variable '" + node->name + "'"});
        else if (node->op == Op::Add &&
                 (typeOf(node->value) != variableTypes.at(node->name) ||
                  (typeOf(node->value) != Type::Integer && typeOf(node->value) != Type::Float)))
            result.diagnostics.push_back(
                {id, false, "add requires a matching integer/float variable '" + node->name + "'"});
        if (node->op == Op::Branch && !std::holds_alternative<bool>(node->value))
            result.diagnostics.push_back({id, false, "branch condition must be bool"});
        if (node->op == Op::Delay &&
            (!std::holds_alternative<double>(node->value) ||
             !std::isfinite(std::get<double>(node->value)) || std::get<double>(node->value) < 0))
            result.diagnostics.push_back(
                {id, false, "delay duration must be a finite non-negative float"});
        for (const auto &pin : node->pins) {
            if (!pin.required || pin.output)
                continue;
            const bool connected =
                std::any_of(graph.links.begin(), graph.links.end(), [&](const Link &link) {
                    return link.toNode == id && link.toPin == pin.name;
                });
            if (!connected)
                result.diagnostics.push_back(
                    {id, false, "required pin '" + pin.name + "' is unconnected"});
        }
    }
    std::map<std::uint64_t, int> color;
    std::function<void(std::uint64_t)> visit = [&](std::uint64_t id) {
        color[id] = 1;
        for (const auto next : adjacency[id]) {
            if (color[next] == 1)
                result.diagnostics.push_back({next, false, "execution cycle without latent node"});
            else if (color[next] == 0)
                visit(next);
        }
        color[id] = 2;
    };
    for (const auto &[id, node] : nodes) {
        (void)node;
        if (color[id] == 0)
            visit(id);
    }
    std::set<std::uint64_t> reachable;
    std::function<void(std::uint64_t)> mark = [&](std::uint64_t id) {
        if (!reachable.insert(id).second)
            return;
        for (auto next : adjacency[id])
            mark(next);
        const auto it = std::find_if(graph.links.begin(), graph.links.end(), [&](const Link &link) {
            return link.fromNode == id && execPin(*nodes.at(id), link.fromPin, true) &&
                   nodes.contains(link.toNode) && nodes.at(link.toNode)->op == Op::Delay;
        });
        if (it != graph.links.end())
            mark(it->toNode);
    };
    for (const auto &[id, node] : nodes)
        if (node->op == Op::Event)
            mark(id);
    for (const auto &[id, node] : nodes)
        if (!reachable.contains(id))
            result.diagnostics.push_back({id, true, "unreachable node"});
    return result;
}

std::string serialize(const Graph &graph) {
    std::ostringstream out;
    for (const auto &variable : graph.variables)
        out << "variable " << std::quoted(variable.name) << ' ' << typeName(variable.type) << ' '
            << std::quoted(encodeValue(variable.initial)) << '\n';
    for (const auto &function : graph.functions) {
        out << "function " << std::quoted(function.name) << ' ' << function.inputs.size();
        for (auto type : function.inputs)
            out << ' ' << typeName(type);
        out << ' ' << function.outputs.size();
        for (auto type : function.outputs)
            out << ' ' << typeName(type);
        out << '\n';
    }
    for (const auto &node : graph.nodes) {
        out << "node " << node.id << ' ' << opName(node.op) << ' ' << std::quoted(node.name) << ' '
            << typeName(typeOf(node.value)) << ' ' << std::quoted(encodeValue(node.value)) << ' '
            << node.pins.size();
        for (const auto &pin : node.pins)
            out << ' ' << std::quoted(pin.name) << ' ' << typeName(pin.type) << ' ' << pin.output
                << ' ' << pin.required;
        out << '\n';
    }
    for (const auto &link : graph.links)
        out << "link " << link.fromNode << ' ' << std::quoted(link.fromPin) << ' ' << link.toNode
            << ' ' << std::quoted(link.toPin) << '\n';
    return "fps-graph 1\n" + out.str();
}

Graph deserialize(std::string_view text) {
    if (text.size() > 4 * 1024 * 1024)
        throw std::runtime_error("graph exceeds 4 MiB limit");
    const auto migrated = scene::migrateVersionedDocument(text, "fps-graph", 1, {});
    const auto newline = migrated.find('\n');
    std::istringstream in(migrated.substr(newline + 1));
    Graph graph;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty())
            continue;
        std::istringstream row(line);
        std::string kind;
        row >> kind;
        if (kind == "variable") {
            Variable item;
            std::string type, value;
            if (!(row >> std::quoted(item.name) >> type >> std::quoted(value)))
                throw std::runtime_error("malformed graph variable");
            item.type = parseType(type);
            item.initial = decodeValue(item.type, value);
            graph.variables.push_back(std::move(item));
        } else if (kind == "function") {
            Function item;
            std::size_t count{};
            std::string type;
            if (!(row >> std::quoted(item.name) >> count) || count > 64)
                throw std::runtime_error("malformed graph function");
            for (std::size_t i = 0; i < count; ++i) {
                if (!(row >> type))
                    throw std::runtime_error("malformed function input");
                item.inputs.push_back(parseType(type));
            }
            if (!(row >> count) || count > 64)
                throw std::runtime_error("malformed graph function outputs");
            for (std::size_t i = 0; i < count; ++i) {
                if (!(row >> type))
                    throw std::runtime_error("malformed function output");
                item.outputs.push_back(parseType(type));
            }
            graph.functions.push_back(std::move(item));
        } else if (kind == "node") {
            Node item;
            std::string op, name, valueType, value;
            std::size_t count{};
            if (!(row >> item.id >> op >> std::quoted(item.name) >> valueType >>
                  std::quoted(value) >> count) ||
                count > 128)
                throw std::runtime_error("malformed graph node");
            item.op = parseOp(op);
            item.value = decodeValue(parseType(valueType), value);
            for (std::size_t i = 0; i < count; ++i) {
                Pin pin;
                std::string type;
                if (!(row >> std::quoted(pin.name) >> type >> pin.output >> pin.required))
                    throw std::runtime_error("malformed node pin");
                pin.type = parseType(type);
                item.pins.push_back(std::move(pin));
            }
            graph.nodes.push_back(std::move(item));
        } else if (kind == "link") {
            Link item;
            if (!(row >> item.fromNode >> std::quoted(item.fromPin) >> item.toNode >>
                  std::quoted(item.toPin)))
                throw std::runtime_error("malformed graph link");
            graph.links.push_back(std::move(item));
        } else
            throw std::runtime_error("unknown graph record '" + kind + "'");
        std::string trailing;
        if (row >> trailing)
            throw std::runtime_error("trailing graph record data");
    }
    return graph;
}

void save(const std::filesystem::path &path, const Graph &graph) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        throw std::runtime_error("cannot open graph for writing: " + path.string());
    const auto text = serialize(graph);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out)
        throw std::runtime_error("cannot write graph: " + path.string());
}
Graph load(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("cannot open graph: " + path.string());
    std::string text((std::istreambuf_iterator<char>(in)), {});
    if (text.size() > 4 * 1024 * 1024)
        throw std::runtime_error("graph exceeds 4 MiB limit");
    return deserialize(text);
}

Instance::Instance(Program program, Limits limitsValue, Bindings bindingsValue)
    : code(std::move(program)), limits(limitsValue), bindings(std::move(bindingsValue)) {
    if (!code.valid())
        throw std::invalid_argument("cannot instantiate invalid script graph");
    for (const auto &variable : code.variables)
        values.emplace(variable.name, variable.initial);
}

bool Instance::emit(std::string_view eventName, const std::vector<Value> &arguments) {
    if (!error.empty())
        return false;
    if (const auto *native = bindings.event(std::string(eventName))) {
        try {
            (*native)(arguments);
        } catch (const std::exception &exception) {
            error = "native event failed: " + std::string(exception.what());
            return false;
        }
    }
    bool found = false;
    for (std::size_t i = 0; i < code.instructions.size(); ++i)
        if (code.instructions[i].op == Op::Event && code.instructions[i].name == eventName) {
            found = true;
            if (!execute(i))
                return false;
        }
    return found;
}
bool Instance::advance(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0 || !error.empty())
        return false;
    time += seconds;
    if (!std::isfinite(time)) {
        error = "script clock overflow";
        return false;
    }
    if (resume.empty())
        return true;
    std::vector<std::pair<double, std::size_t>> ready;
    std::erase_if(resume, [&](const auto &pending) {
        if (pending.first <= time) {
            ready.push_back(pending);
            return true;
        }
        return false;
    });
    for (const auto &[wake, entry] : ready) {
        (void)wake;
        if (!execute(entry))
            return false;
    }
    return true;
}
const std::map<std::string, Value, std::less<>> &Instance::variables() const {
    return values;
}
const std::vector<std::string> &Instance::logs() const {
    return output;
}
const std::string &Instance::failure() const {
    return error;
}

bool Instance::execute(std::size_t entry) {
    if (depth >= limits.callDepth) {
        error = "script call-depth budget exceeded";
        return false;
    }
    ++depth;
    std::vector<std::size_t> work{entry};
    std::size_t executed = 0;
    while (!work.empty()) {
        if (++executed > limits.instructionsPerEvent) {
            error = "script instruction budget exceeded";
            --depth;
            return false;
        }
        const auto index = work.back();
        work.pop_back();
        if (index >= code.instructions.size()) {
            error = "invalid script instruction";
            --depth;
            return false;
        }
        const auto &instruction = code.instructions[index];
        bool follow = true;
        switch (instruction.op) {
        case Op::Event:
        case Op::Constant:
            break;
        case Op::SetVariable:
            values[instruction.name] = instruction.value;
            break;
        case Op::Add: {
            auto &slot = values[instruction.name];
            if (auto *integer = std::get_if<std::int64_t>(&slot)) {
                const auto amount = std::get<std::int64_t>(instruction.value);
                if ((amount > 0 && *integer > std::numeric_limits<std::int64_t>::max() - amount) ||
                    (amount < 0 && *integer < std::numeric_limits<std::int64_t>::min() - amount)) {
                    error = "script integer addition overflow";
                    --depth;
                    return false;
                }
                *integer += amount;
            } else if (auto *real = std::get_if<double>(&slot)) {
                *real += std::get<double>(instruction.value);
                if (!std::isfinite(*real)) {
                    error = "script float addition overflow";
                    --depth;
                    return false;
                }
            } else {
                error = "add requires numeric variable";
                --depth;
                return false;
            }
            break;
        }
        case Op::Branch:
            if (instruction.successors.size() > 1) {
                const auto branch = std::holds_alternative<bool>(instruction.value) &&
                                    std::get<bool>(instruction.value);
                work.push_back(instruction.successors[branch ? 0 : 1]);
                follow = false;
            }
            break;
        case Op::Sequence:
            for (auto it = instruction.successors.rbegin(); it != instruction.successors.rend();
                 ++it)
                work.push_back(*it);
            follow = false;
            break;
        case Op::Call: {
            const auto *function = bindings.implementation(instruction.name);
            if (!function) {
                error = "missing native function '" + instruction.name + "'";
                --depth;
                return false;
            }
            try {
                (void)(*function)({});
            } catch (const std::exception &exception) {
                error = "native function failed: " + std::string(exception.what());
                --depth;
                return false;
            }
            if (!error.empty()) {
                --depth;
                return false;
            }
            break;
        }
        case Op::EmitEvent: {
            const auto *event = bindings.event(instruction.name);
            if (!event) {
                error = "missing native event '" + instruction.name + "'";
                --depth;
                return false;
            }
            try {
                (*event)({});
            } catch (const std::exception &exception) {
                error = "native event failed: " + std::string(exception.what());
                --depth;
                return false;
            }
            break;
        }
        case Op::Log:
            output.push_back(instruction.name);
            break;
        case Op::Delay:
            if (!std::holds_alternative<double>(instruction.value) ||
                !std::isfinite(std::get<double>(instruction.value)) ||
                std::get<double>(instruction.value) < 0) {
                error = "delay duration must be a finite non-negative float";
                --depth;
                return false;
            }
            const auto wakeTime = time + std::get<double>(instruction.value);
            if (!std::isfinite(wakeTime)) {
                error = "script delay clock overflow";
                --depth;
                return false;
            }
            for (auto next : instruction.successors)
                resume.emplace_back(wakeTime, next);
            follow = false;
            break;
        }
        if (follow && !instruction.successors.empty())
            work.push_back(instruction.successors.front());
    }
    --depth;
    return true;
}

} // namespace fps::script
