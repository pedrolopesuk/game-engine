#pragma once

#include "engine/core/camera.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace fps::script {

struct ArrayBox;

// A Blueprint-style array (ADR 0066): an ordered list of values that behave as values. Every
// array operation returns a new array, so copies never alias. Null means empty.
class ArrayHandle {
  public:
    ArrayHandle() = default;
    explicit ArrayHandle(std::shared_ptr<const ArrayBox> contents) : box(std::move(contents)) {}
    bool operator==(const ArrayHandle &other) const; // element-wise, defined in script.cpp
    std::shared_ptr<const ArrayBox> box;
};

using Value =
    std::variant<bool, std::int64_t, double, core::Vec3, std::string, std::uint64_t, ArrayHandle>;
struct ArrayBox {
    std::vector<Value> items;
};

// Elements of an array (empty for a null handle).
const std::vector<Value> &arrayItems(const ArrayHandle &array);
ArrayHandle makeArray(std::vector<Value> items);

// `Any` is only used by native signatures: it accepts any value of the pin's or variable's type.
enum class Type : std::uint8_t {
    Boolean,
    Integer,
    Float,
    Vec3,
    String,
    EntityId,
    Execution,
    Array,
    Any
};
enum class Op : std::uint8_t {
    Event,
    Constant,
    SetVariable,
    Add,
    Branch,
    Sequence,
    Call,
    EmitEvent,
    Log,
    Delay,
    // Runs the body (exec pin "Body") once per element of the array argument, storing the element
    // in the variable named by `result` and the index in the variable named by `name` (optional),
    // then continues with exec pin "Completed". Delay is not allowed in the body.
    ForEach
};

struct Pin {
    std::string name;
    Type type = Type::Execution;
    bool output = false;
    bool required = false;
    bool operator==(const Pin &) const = default;
};

// Where a node's input value comes from (`.fpsgraph` v2): a literal, a graph variable, or the
// payload of the event that started this execution (for example the new value of a slider).
struct Argument {
    enum class Kind : std::uint8_t { Literal, Variable, EventArg };
    Kind kind = Kind::Literal;
    Value literal = false;
    std::string variable;
    std::size_t index = 0;
};

struct Node {
    std::uint64_t id = 0;
    Op op = Op::Event;
    std::string name;
    std::vector<Pin> pins;
    Value value = false;
    // Call: the native's inputs. Branch: arguments[0] is the condition. Set: arguments[0] is the
    // value. Log: arguments[0] is the message. Empty keeps the node's literal `value`.
    std::vector<Argument> arguments;
    // Call: variable that receives the native's first result.
    std::string result;
};

struct Link {
    std::uint64_t fromNode = 0;
    std::string fromPin;
    std::uint64_t toNode = 0;
    std::string toPin;
    bool operator==(const Link &) const = default;
};

struct Variable {
    std::string name;
    Type type = Type::Boolean;
    Value initial = false;
};

struct Function {
    std::string name;
    std::vector<Type> inputs;
    std::vector<Type> outputs;
    bool operator==(const Function &) const = default;
};

struct Graph {
    std::vector<Node> nodes;
    std::vector<Link> links;
    std::vector<Variable> variables;
    std::vector<Function> functions;
};

struct Diagnostic {
    std::uint64_t nodeId = 0;
    bool warning = false;
    std::string message;
};

struct Limits {
    std::size_t instructionsPerEvent = 1024;
    std::size_t callDepth = 16;
};

using NativeFunction = std::function<std::vector<Value>(const std::vector<Value> &)>;
using NativeEvent = std::function<void(const std::vector<Value> &)>;

class Bindings {
  public:
    // Registers the built-in array functions: Array.Length, Array.Get, Array.Set, Array.Add,
    // Array.Remove and Array.Clear.
    Bindings();
    void addFunction(std::string name, Function signature, NativeFunction function);
    void addEvent(std::string name, NativeEvent event);
    // Every registered signature, in name order (for the editor node palette).
    std::vector<Function> signatureList() const;
    const Function *function(const std::string &name) const;
    const NativeFunction *implementation(const std::string &name) const;
    const NativeEvent *event(const std::string &name) const;

  private:
    std::map<std::string, Function, std::less<>> signatures;
    std::map<std::string, NativeFunction, std::less<>> functions;
    std::map<std::string, NativeEvent, std::less<>> events;
};

struct Instruction {
    Op op = Op::Event;
    std::uint64_t nodeId = 0;
    std::string name;
    std::vector<std::size_t> successors;
    Value value = false;
    std::vector<Argument> arguments;
    std::string result;
    // ForEach: the first instruction of the body and of the completed path (SIZE_MAX = none).
    std::size_t loopBody = SIZE_MAX;
    std::size_t loopDone = SIZE_MAX;
};

struct Program {
    std::vector<Instruction> instructions;
    std::vector<Variable> variables;
    std::vector<Diagnostic> diagnostics;
    bool valid() const;
};

Program compile(const Graph &graph, const Bindings &bindings = {});
std::string serialize(const Graph &graph);
Graph deserialize(std::string_view text);
void save(const std::filesystem::path &path, const Graph &graph);
Graph load(const std::filesystem::path &path);

class Instance {
  public:
    explicit Instance(Program program, Limits limits = {}, Bindings bindings = {});
    bool emit(std::string_view eventName, const std::vector<Value> &arguments = {});
    bool advance(double seconds);
    const std::map<std::string, Value, std::less<>> &variables() const;
    const std::vector<std::string> &logs() const;
    const std::string &failure() const;

  private:
    Program code;
    Limits limits;
    Bindings bindings;
    std::map<std::string, Value, std::less<>> values;
    std::vector<std::string> output;
    std::string error;
    double time = 0;
    std::vector<std::pair<double, std::size_t>> resume;
    std::vector<Value> eventArguments;
    std::size_t depth = 0;
    bool evaluate(const Argument &argument, Value &out);
    bool execute(std::size_t entry);
};

Type typeOf(const Value &value);
// Display form used by Log nodes and UI text: floats without trailing zeros, bools true/false.
std::string toString(const Value &value);
// Numeric/boolean/string coercions natives use for event payloads (int and float interchange).
double toDouble(const Value &value, double fallback = 0);
bool toBool(const Value &value, bool fallback = false);
std::int64_t toInteger(const Value &value, std::int64_t fallback = 0);

} // namespace fps::script
