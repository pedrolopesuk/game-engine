#include "engine/script/script.hpp"

#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iomanip>
#include <limits>
#include <optional>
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
    case Type::Array:
        return "array";
    case Type::Any:
        return "any";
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
    if (name == "array")
        return Type::Array;
    if (name == "any")
        return Type::Any;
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
    case Op::ForEach:
        return "foreach";
    }
    throw std::runtime_error("invalid script op");
}

Op parseOp(const std::string &name) {
    for (auto op : {Op::Event, Op::Constant, Op::SetVariable, Op::Add, Op::Branch, Op::Sequence,
                    Op::Call, Op::EmitEvent, Op::Log, Op::Delay, Op::ForEach})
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
            else if constexpr (std::is_same_v<T, ArrayHandle>) {
                const auto &items = arrayItems(v);
                out << "array " << items.size();
                for (const auto &item : items)
                    out << ' ' << typeName(typeOf(item)) << ' ' << std::quoted(encodeValue(item));
            } else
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
    case Type::Array: {
        std::string word;
        std::size_t count = 0;
        if (!(in >> word >> count) || word != "array" || count > 65536)
            break;
        std::vector<Value> items;
        items.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            std::string itemType, itemText;
            if (!(in >> itemType >> std::quoted(itemText)))
                throw std::runtime_error("malformed serialized script array");
            items.push_back(decodeValue(parseType(itemType), itemText));
        }
        return makeArray(std::move(items));
    }
    case Type::Execution:
    case Type::Any:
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
            else if constexpr (std::is_same_v<T, ArrayHandle>)
                return Type::Array;
            else
                return Type::EntityId;
        },
        value);
}

std::string toString(const Value &value) {
    return std::visit(
        [](const auto &item) -> std::string {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, bool>)
                return item ? "true" : "false";
            else if constexpr (std::is_same_v<T, std::string>)
                return item;
            else if constexpr (std::is_same_v<T, ArrayHandle>) {
                std::string text = "[";
                const auto &items = arrayItems(item);
                for (std::size_t i = 0; i < items.size(); ++i)
                    text += (i ? ", " : "") + toString(items[i]);
                return text + "]";
            } else if constexpr (std::is_same_v<T, core::Vec3>) {
                std::ostringstream out;
                out << item.x << ' ' << item.y << ' ' << item.z;
                return out.str();
            } else if constexpr (std::is_same_v<T, double>) {
                char buffer[64]{};
                std::snprintf(buffer, sizeof buffer, "%.3f", item);
                std::string text = buffer;
                while (!text.empty() && text.back() == '0')
                    text.pop_back();
                if (!text.empty() && text.back() == '.')
                    text.pop_back();
                return text.empty() ? "0" : text;
            } else
                return std::to_string(item);
        },
        value);
}

double toDouble(const Value &value, double fallback) {
    if (const auto *real = std::get_if<double>(&value))
        return *real;
    if (const auto *integer = std::get_if<std::int64_t>(&value))
        return static_cast<double>(*integer);
    if (const auto *boolean = std::get_if<bool>(&value))
        return *boolean ? 1 : 0;
    if (const auto *text = std::get_if<std::string>(&value)) {
        char *end = nullptr;
        const double parsed = std::strtod(text->c_str(), &end);
        if (end != text->c_str())
            return parsed;
    }
    return fallback;
}

bool toBool(const Value &value, bool fallback) {
    if (const auto *boolean = std::get_if<bool>(&value))
        return *boolean;
    if (const auto *text = std::get_if<std::string>(&value))
        return *text == "true" || *text == "1";
    if (std::holds_alternative<double>(value) || std::holds_alternative<std::int64_t>(value))
        return toDouble(value) != 0;
    return fallback;
}

std::int64_t toInteger(const Value &value, std::int64_t fallback) {
    if (const auto *integer = std::get_if<std::int64_t>(&value))
        return *integer;
    if (std::holds_alternative<double>(value) || std::holds_alternative<bool>(value) ||
        std::holds_alternative<std::string>(value))
        return static_cast<std::int64_t>(
            std::llround(toDouble(value, static_cast<double>(fallback))));
    return fallback;
}

bool ArrayHandle::operator==(const ArrayHandle &other) const {
    return arrayItems(*this) == arrayItems(other);
}

const std::vector<Value> &arrayItems(const ArrayHandle &array) {
    static const std::vector<Value> empty;
    return array.box ? array.box->items : empty;
}

ArrayHandle makeArray(std::vector<Value> items) {
    return ArrayHandle(std::make_shared<const ArrayBox>(ArrayBox{std::move(items)}));
}

namespace {

const ArrayHandle &arrayArgument(const Value &value) {
    const auto *array = std::get_if<ArrayHandle>(&value);
    if (!array)
        throw std::invalid_argument("expected an array");
    return *array;
}

// A checked element index of an array with `size` elements.
std::size_t indexArgument(const Value &value, std::size_t size) {
    const auto index = toInteger(value, -1);
    if (index < 0 || static_cast<std::uint64_t>(index) >= size)
        throw std::out_of_range("array index " + std::to_string(index) + " is outside 0.." +
                                std::to_string(size));
    return static_cast<std::size_t>(index);
}

// Arrays keep one element type, so a Set or Add of another type is refused.
void requireSameType(const std::vector<Value> &items, const Value &value) {
    if (!items.empty() && typeOf(value) != typeOf(items.front()))
        throw std::invalid_argument("array elements must share one type");
}

} // namespace

Bindings::Bindings() {
    addFunction(
        "Array.Length", {"Array.Length", {Type::Array}, {Type::Integer}},
        [](const std::vector<Value> &arguments) -> std::vector<Value> {
            return {static_cast<std::int64_t>(arrayItems(arrayArgument(arguments.at(0))).size())};
        });
    addFunction("Array.Get", {"Array.Get", {Type::Array, Type::Integer}, {Type::Any}},
                [](const std::vector<Value> &arguments) -> std::vector<Value> {
                    const auto &items = arrayItems(arrayArgument(arguments.at(0)));
                    return {items[indexArgument(arguments.at(1), items.size())]};
                });
    addFunction("Array.Set", {"Array.Set", {Type::Array, Type::Integer, Type::Any}, {Type::Array}},
                [](const std::vector<Value> &arguments) -> std::vector<Value> {
                    auto items = arrayItems(arrayArgument(arguments.at(0)));
                    const auto index = indexArgument(arguments.at(1), items.size());
                    requireSameType(items, arguments.at(2));
                    items[index] = arguments.at(2);
                    return {makeArray(std::move(items))};
                });
    addFunction("Array.Add", {"Array.Add", {Type::Array, Type::Any}, {Type::Array}},
                [](const std::vector<Value> &arguments) -> std::vector<Value> {
                    auto items = arrayItems(arrayArgument(arguments.at(0)));
                    requireSameType(items, arguments.at(1));
                    items.push_back(arguments.at(1));
                    return {makeArray(std::move(items))};
                });
    addFunction("Array.Remove", {"Array.Remove", {Type::Array, Type::Integer}, {Type::Array}},
                [](const std::vector<Value> &arguments) -> std::vector<Value> {
                    auto items = arrayItems(arrayArgument(arguments.at(0)));
                    items.erase(items.begin() + static_cast<std::ptrdiff_t>(
                                                    indexArgument(arguments.at(1), items.size())));
                    return {makeArray(std::move(items))};
                });
    addFunction("Array.Clear", {"Array.Clear", {Type::Array}, {Type::Array}},
                [](const std::vector<Value> &) -> std::vector<Value> { return {makeArray({})}; });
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
std::vector<Function> Bindings::signatureList() const {
    std::vector<Function> result;
    result.reserve(signatures.size());
    for (const auto &[name, signature] : signatures)
        result.push_back(signature);
    return result;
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
        result.instructions.push_back(
            {node.op, node.id, node.name, {}, node.value, node.arguments, node.result});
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
            auto &from = result.instructions[indices.at(link.fromNode)];
            if (source->second->op == Op::ForEach) {
                if (link.fromPin == "Body")
                    from.loopBody = indices.at(link.toNode);
                else if (link.fromPin == "Completed")
                    from.loopDone = indices.at(link.toNode);
            } else
                from.successors.push_back(indices.at(link.toNode));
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
        // Statically known type of an argument; nullopt for event payloads (checked at run time).
        const auto argumentType = [&](const Argument &argument) -> std::optional<Type> {
            if (argument.kind == Argument::Kind::Literal)
                return typeOf(argument.literal);
            if (argument.kind == Argument::Kind::Variable) {
                const auto found = variableTypes.find(argument.variable);
                if (found == variableTypes.end())
                    return std::nullopt;
                return found->second;
            }
            return std::nullopt;
        };
        for (const auto &argument : node->arguments)
            if (argument.kind == Argument::Kind::Variable &&
                !variableTypes.contains(argument.variable))
                result.diagnostics.push_back(
                    {id, false,
                     "argument references unknown variable '" + argument.variable + "'"});
        if ((node->op == Op::SetVariable || node->op == Op::Add) &&
            !variableTypes.contains(node->name))
            result.diagnostics.push_back({id, false, "unknown variable '" + node->name + "'"});
        else if (node->op == Op::SetVariable) {
            const auto given = node->arguments.empty() ? std::optional<Type>(typeOf(node->value))
                                                       : argumentType(node->arguments.front());
            if (given && *given != variableTypes.at(node->name))
                result.diagnostics.push_back(
                    {id, false, "set value type does not match variable '" + node->name + "'"});
        } else if (node->op == Op::Add &&
                   (typeOf(node->value) != variableTypes.at(node->name) ||
                    (typeOf(node->value) != Type::Integer && typeOf(node->value) != Type::Float)))
            result.diagnostics.push_back(
                {id, false, "add requires a matching integer/float variable '" + node->name + "'"});
        if (node->op == Op::ForEach) {
            if (node->arguments.size() != 1)
                result.diagnostics.push_back({id, false, "ForEach needs one array argument"});
            else if (const auto given = argumentType(node->arguments.front());
                     given && *given != Type::Array)
                result.diagnostics.push_back({id, false, "ForEach needs an array argument"});
            if (!node->result.empty() && !variableTypes.contains(node->result))
                result.diagnostics.push_back(
                    {id, false, "unknown element variable '" + node->result + "'"});
            if (!node->name.empty() && (!variableTypes.contains(node->name) ||
                                        variableTypes.at(node->name) != Type::Integer))
                result.diagnostics.push_back(
                    {id, false, "index variable '" + node->name + "' must be an int variable"});
        }
        if (node->op == Op::Branch) {
            const auto given = node->arguments.empty() ? std::optional<Type>(typeOf(node->value))
                                                       : argumentType(node->arguments.front());
            if (given && *given != Type::Boolean)
                result.diagnostics.push_back({id, false, "branch condition must be bool"});
        }
        if (node->op == Op::Call) {
            if (const auto *signature = bindings.function(node->name)) {
                if (node->arguments.size() != signature->inputs.size())
                    result.diagnostics.push_back({id, false,
                                                  "'" + node->name + "' takes " +
                                                      std::to_string(signature->inputs.size()) +
                                                      " arguments, the node supplies " +
                                                      std::to_string(node->arguments.size())});
                else
                    for (std::size_t i = 0; i < node->arguments.size(); ++i) {
                        const auto given = argumentType(node->arguments[i]);
                        if (given && signature->inputs[i] != Type::Any &&
                            *given != signature->inputs[i])
                            result.diagnostics.push_back({id, false,
                                                          "argument " + std::to_string(i) +
                                                              " of '" + node->name +
                                                              "' has the wrong type"});
                    }
                if (!node->result.empty()) {
                    if (signature->outputs.empty())
                        result.diagnostics.push_back(
                            {id, false, "'" + node->name + "' returns nothing to store"});
                    else if (!variableTypes.contains(node->result))
                        result.diagnostics.push_back(
                            {id, false, "unknown result variable '" + node->result + "'"});
                    else if (signature->outputs.front() != Type::Any &&
                             variableTypes.at(node->result) != signature->outputs.front())
                        result.diagnostics.push_back(
                            {id, false,
                             "result variable '" + node->result + "' has the wrong type"});
                }
            }
        }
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
        out << ' ' << node.arguments.size();
        for (const auto &argument : node.arguments) {
            if (argument.kind == Argument::Kind::Literal)
                out << " lit " << typeName(typeOf(argument.literal)) << ' '
                    << std::quoted(encodeValue(argument.literal));
            else if (argument.kind == Argument::Kind::Variable)
                out << " var " << std::quoted(argument.variable);
            else
                out << " event " << argument.index;
        }
        out << ' ' << std::quoted(node.result) << '\n';
    }
    for (const auto &link : graph.links)
        out << "link " << link.fromNode << ' ' << std::quoted(link.fromPin) << ' ' << link.toNode
            << ' ' << std::quoted(link.toPin) << '\n';
    return "fps-graph 3\n" + out.str();
}

Graph deserialize(std::string_view text) {
    if (text.size() > 4 * 1024 * 1024)
        throw std::runtime_error("graph exceeds 4 MiB limit");
    // v1 nodes carry no arguments and no result variable: append `0 ""` to every node line.
    const std::vector<scene::DocumentMigration> migrations{{1, [](std::string_view document) {
                                                                std::istringstream in{
                                                                    std::string(document)};
                                                                std::string line, result;
                                                                while (std::getline(in, line)) {
                                                                    if (line.rfind("node ", 0) == 0)
                                                                        line += " 0 \"\"";
                                                                    result += line + '\n';
                                                                }
                                                                return result;
                                                            }}};
    // v2 -> v3 added the array type and the ForEach node; old graphs contain neither.
    const auto migrated = scene::migrateVersionedDocument(text, "fps-graph", 3, [&] {
        auto list = migrations;
        list.push_back({2, [](std::string_view document) { return std::string(document); }});
        return list;
    }());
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
            std::size_t argumentCount{};
            if (!(row >> argumentCount) || argumentCount > 32)
                throw std::runtime_error("malformed node arguments");
            for (std::size_t i = 0; i < argumentCount; ++i) {
                Argument argument;
                std::string argumentKind;
                if (!(row >> argumentKind))
                    throw std::runtime_error("malformed node argument");
                if (argumentKind == "lit") {
                    std::string literalType, literal;
                    if (!(row >> literalType >> std::quoted(literal)))
                        throw std::runtime_error("malformed literal argument");
                    argument.kind = Argument::Kind::Literal;
                    argument.literal = decodeValue(parseType(literalType), literal);
                } else if (argumentKind == "var") {
                    argument.kind = Argument::Kind::Variable;
                    if (!(row >> std::quoted(argument.variable)))
                        throw std::runtime_error("malformed variable argument");
                } else if (argumentKind == "event") {
                    argument.kind = Argument::Kind::EventArg;
                    if (!(row >> argument.index) || argument.index > 16)
                        throw std::runtime_error("malformed event argument");
                } else
                    throw std::runtime_error("unknown argument kind '" + argumentKind + "'");
                item.arguments.push_back(std::move(argument));
            }
            if (!(row >> std::quoted(item.result)))
                throw std::runtime_error("malformed node result variable");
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
    const auto outer = std::move(eventArguments);
    eventArguments = arguments;
    for (std::size_t i = 0; i < code.instructions.size(); ++i)
        if (code.instructions[i].op == Op::Event && code.instructions[i].name == eventName) {
            found = true;
            if (!execute(i)) {
                eventArguments = outer;
                return false;
            }
        }
    eventArguments = outer;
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
    const auto outer = std::move(eventArguments);
    eventArguments.clear();
    for (const auto &[wake, entry] : ready) {
        (void)wake;
        if (!execute(entry)) {
            eventArguments = outer;
            return false;
        }
    }
    eventArguments = outer;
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

bool Instance::evaluate(const Argument &argument, Value &out) {
    switch (argument.kind) {
    case Argument::Kind::Literal:
        out = argument.literal;
        return true;
    case Argument::Kind::Variable: {
        const auto found = values.find(argument.variable);
        if (found == values.end()) {
            error = "unknown variable '" + argument.variable + "'";
            return false;
        }
        out = found->second;
        return true;
    }
    case Argument::Kind::EventArg:
        if (argument.index >= eventArguments.size()) {
            error = "event payload has no argument " + std::to_string(argument.index);
            return false;
        }
        out = eventArguments[argument.index];
        return true;
    }
    return false;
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
        case Op::SetVariable: {
            Value assigned = instruction.value;
            if (!instruction.arguments.empty() &&
                !evaluate(instruction.arguments.front(), assigned)) {
                --depth;
                return false;
            }
            const auto wanted = typeOf(values[instruction.name]);
            if (typeOf(assigned) != wanted) {
                // Event payloads arrive as the closest type; coerce between the scalar types.
                if (wanted == Type::Float && (std::holds_alternative<std::int64_t>(assigned) ||
                                              std::holds_alternative<bool>(assigned)))
                    assigned = toDouble(assigned);
                else if (wanted == Type::Integer && std::holds_alternative<double>(assigned))
                    assigned = toInteger(assigned);
                else if (wanted == Type::Boolean && std::holds_alternative<double>(assigned))
                    assigned = toBool(assigned);
                else if (wanted == Type::String)
                    assigned = toString(assigned);
                else {
                    error = "set value type does not match variable '" + instruction.name + "'";
                    --depth;
                    return false;
                }
            }
            values[instruction.name] = std::move(assigned);
            break;
        }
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
                Value condition = instruction.value;
                if (!instruction.arguments.empty() &&
                    !evaluate(instruction.arguments.front(), condition)) {
                    --depth;
                    return false;
                }
                const auto branch = toBool(condition);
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
            std::vector<Value> callArguments;
            callArguments.reserve(instruction.arguments.size());
            for (const auto &argument : instruction.arguments) {
                Value value;
                if (!evaluate(argument, value)) {
                    --depth;
                    return false;
                }
                callArguments.push_back(std::move(value));
            }
            std::vector<Value> returned;
            try {
                returned = (*function)(callArguments);
            } catch (const std::exception &exception) {
                error = "native function failed: " + std::string(exception.what());
                --depth;
                return false;
            }
            if (!error.empty()) {
                --depth;
                return false;
            }
            if (!instruction.result.empty()) {
                if (returned.empty()) {
                    error = "native function '" + instruction.name + "' returned no value";
                    --depth;
                    return false;
                }
                auto &slot = values[instruction.result];
                if (typeOf(returned.front()) != typeOf(slot)) {
                    error = "result of '" + instruction.name + "' does not match variable '" +
                            instruction.result + "'";
                    --depth;
                    return false;
                }
                slot = std::move(returned.front());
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
        case Op::Log: {
            if (!instruction.arguments.empty()) {
                Value message;
                if (!evaluate(instruction.arguments.front(), message)) {
                    --depth;
                    return false;
                }
                output.push_back(instruction.name + toString(message));
            } else
                output.push_back(instruction.name);
            break;
        }
        case Op::ForEach: {
            Value arrayValue;
            if (instruction.arguments.empty() ||
                !evaluate(instruction.arguments.front(), arrayValue)) {
                if (error.empty())
                    error = "ForEach needs an array";
                --depth;
                return false;
            }
            const auto *handle = std::get_if<ArrayHandle>(&arrayValue);
            if (!handle) {
                error = "ForEach needs an array";
                --depth;
                return false;
            }
            // A copy: the body may not change the list being walked.
            const auto items = arrayItems(*handle);
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (!instruction.result.empty()) {
                    auto &slot = values[instruction.result];
                    if (typeOf(items[i]) != typeOf(slot)) {
                        error =
                            "array element does not match variable '" + instruction.result + "'";
                        --depth;
                        return false;
                    }
                    slot = items[i];
                }
                if (!instruction.name.empty())
                    values[instruction.name] = static_cast<std::int64_t>(i);
                if (instruction.loopBody != SIZE_MAX && !execute(instruction.loopBody)) {
                    --depth;
                    return false;
                }
            }
            if (instruction.loopDone != SIZE_MAX)
                work.push_back(instruction.loopDone);
            follow = false;
            break;
        }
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
