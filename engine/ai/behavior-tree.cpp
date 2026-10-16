#include "engine/ai/behavior-tree.hpp"

#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <functional>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace fps::ai {
namespace {

[[noreturn]] void fail(const std::string &message) {
    throw std::runtime_error(message);
}

std::string_view trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos)
        return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

void writeQuoted(std::ostringstream &out, const std::string &value) {
    out << std::quoted(value);
}

} // namespace

const char *nodeTypeName(NodeType type) noexcept {
    switch (type) {
    case NodeType::Selector:
        return "Selector";
    case NodeType::Sequence:
        return "Sequence";
    case NodeType::SimpleParallel:
        return "SimpleParallel";
    case NodeType::BlackboardCondition:
        return "BlackboardCondition";
    case NodeType::Cooldown:
        return "Cooldown";
    case NodeType::Loop:
        return "Loop";
    case NodeType::TimeLimit:
        return "TimeLimit";
    case NodeType::IsAtLocation:
        return "IsAtLocation";
    case NodeType::ForceSuccess:
        return "ForceSuccess";
    case NodeType::Inverter:
        return "Inverter";
    case NodeType::UpdateTarget:
        return "UpdateTarget";
    case NodeType::DefaultFocus:
        return "DefaultFocus";
    case NodeType::MoveTo:
        return "MoveTo";
    case NodeType::Wait:
        return "Wait";
    case NodeType::WaitBlackboardTime:
        return "WaitBlackboardTime";
    case NodeType::RotateToFace:
        return "RotateToFace";
    case NodeType::SetBlackboardValue:
        return "SetBlackboardValue";
    case NodeType::RunGraph:
        return "RunGraph";
    case NodeType::PlayAnimation:
        return "PlayAnimation";
    case NodeType::FireWeapon:
        return "FireWeapon";
    case NodeType::FinishWithResult:
        return "FinishWithResult";
    case NodeType::FindRandomLocation:
        return "FindRandomLocation";
    case NodeType::FindCoverLocation:
        return "FindCoverLocation";
    case NodeType::FindStrafeLocation:
        return "FindStrafeLocation";
    case NodeType::ReloadWeapon:
        return "ReloadWeapon";
    }
    return "unknown";
}

std::optional<NodeType> nodeTypeFromName(std::string_view name) {
    for (int value = 0; value <= static_cast<int>(NodeType::ReloadWeapon); ++value) {
        const auto type = static_cast<NodeType>(value);
        if (name == nodeTypeName(type))
            return type;
    }
    return std::nullopt;
}

bool isComposite(NodeType type) noexcept {
    return type == NodeType::Selector || type == NodeType::Sequence ||
           type == NodeType::SimpleParallel;
}
bool isDecorator(NodeType type) noexcept {
    return type == NodeType::BlackboardCondition || type == NodeType::Cooldown ||
           type == NodeType::Loop || type == NodeType::TimeLimit ||
           type == NodeType::IsAtLocation || type == NodeType::ForceSuccess ||
           type == NodeType::Inverter;
}
bool isService(NodeType type) noexcept {
    return type == NodeType::UpdateTarget || type == NodeType::DefaultFocus;
}
bool isTask(NodeType type) noexcept {
    return !isComposite(type) && !isDecorator(type) && !isService(type);
}

const char *abortModeName(AbortMode mode) noexcept {
    switch (mode) {
    case AbortMode::None:
        return "none";
    case AbortMode::Self:
        return "self";
    case AbortMode::LowerPriority:
        return "lower-priority";
    case AbortMode::Both:
        return "both";
    }
    return "none";
}
std::optional<AbortMode> abortModeFromName(std::string_view name) {
    if (name == "none")
        return AbortMode::None;
    if (name == "self")
        return AbortMode::Self;
    if (name == "lower-priority")
        return AbortMode::LowerPriority;
    if (name == "both")
        return AbortMode::Both;
    return std::nullopt;
}

const char *comparisonName(Comparison comparison) noexcept {
    switch (comparison) {
    case Comparison::Equal:
        return "equals";
    case Comparison::NotEqual:
        return "not-equals";
    case Comparison::Less:
        return "less";
    case Comparison::LessEqual:
        return "less-equal";
    case Comparison::Greater:
        return "greater";
    case Comparison::GreaterEqual:
        return "greater-equal";
    case Comparison::Contains:
        return "contains";
    }
    return "equals";
}
std::optional<Comparison> comparisonFromName(std::string_view name) {
    if (name == "equals")
        return Comparison::Equal;
    if (name == "not-equals")
        return Comparison::NotEqual;
    if (name == "less")
        return Comparison::Less;
    if (name == "less-equal")
        return Comparison::LessEqual;
    if (name == "greater")
        return Comparison::Greater;
    if (name == "greater-equal")
        return Comparison::GreaterEqual;
    if (name == "contains")
        return Comparison::Contains;
    return std::nullopt;
}

const char *finishModeName(FinishMode mode) noexcept {
    return mode == FinishMode::Immediate ? "immediate" : "delayed";
}
std::optional<FinishMode> finishModeFromName(std::string_view name) {
    if (name == "immediate")
        return FinishMode::Immediate;
    if (name == "delayed")
        return FinishMode::Delayed;
    return std::nullopt;
}

const char *taskResultName(TaskResult result) noexcept {
    return result == TaskResult::Success ? "success" : "failure";
}
std::optional<TaskResult> taskResultFromName(std::string_view name) {
    if (name == "success")
        return TaskResult::Success;
    if (name == "failure")
        return TaskResult::Failure;
    return std::nullopt;
}

namespace {

// Reads one `<Type> "<name>"` tail from a node/decorator/service line.
void readNodeHeader(std::istringstream &record, std::size_t line, BehaviorTreeNode &node) {
    std::string typeName;
    if (!(record >> typeName))
        fail("fps-behavior-tree line " + std::to_string(line) + ": expected a node type");
    const auto type = nodeTypeFromName(typeName);
    if (!type)
        fail("fps-behavior-tree line " + std::to_string(line) + ": unknown node type '" + typeName +
             "'");
    node.type = *type;
    if (!(record >> std::quoted(node.name)) || !(record >> std::ws).eof())
        fail("fps-behavior-tree line " + std::to_string(line) +
             ": expected a quoted node name after the type");
}

void applyProperty(BehaviorTreeNode &node, const std::string &key, std::istringstream &rest,
                   std::size_t line) {
    const auto bad = [&](const char *what) {
        fail("fps-behavior-tree line " + std::to_string(line) + ": malformed '" + key + "' (" +
             what + ")");
    };
    if (key == "key") {
        if (!(rest >> std::quoted(node.key)) || !(rest >> std::ws).eof())
            bad("expected a quoted key name");
    } else if (key == "source-key") {
        if (!(rest >> std::quoted(node.sourceKey)) || !(rest >> std::ws).eof())
            bad("expected a quoted key name");
    } else if (key == "result-key") {
        if (!(rest >> std::quoted(node.resultKey)) || !(rest >> std::ws).eof())
            bad("expected a quoted key name");
    } else if (key == "comparison") {
        std::string name;
        if (!(rest >> name) || !(rest >> std::ws).eof())
            bad("expected a comparison name");
        const auto comparison = comparisonFromName(name);
        if (!comparison)
            bad("unknown comparison");
        node.comparison = *comparison;
    } else if (key == "bool-value") {
        int number = 0;
        if (!(rest >> number) || (number != 0 && number != 1) || !(rest >> std::ws).eof())
            bad("expected 0 or 1");
        node.value = number == 1;
    } else if (key == "int-value") {
        std::int64_t number = 0;
        if (!(rest >> number) || !(rest >> std::ws).eof())
            bad("expected an integer");
        node.value = number;
    } else if (key == "float-value") {
        float number = 0;
        if (!(rest >> number) || !(rest >> std::ws).eof())
            bad("expected a number");
        node.value = number;
    } else if (key == "vector-value") {
        core::Vec3 vector;
        if (!(rest >> vector.x >> vector.y >> vector.z) || !(rest >> std::ws).eof())
            bad("expected three numbers");
        node.value = vector;
    } else if (key == "name-value") {
        std::string value;
        if (!(rest >> std::quoted(value)) || !(rest >> std::ws).eof())
            bad("expected a quoted string");
        node.value = std::move(value);
    } else if (key == "entity-value") {
        std::uint64_t value = 0;
        if (!(rest >> value) || !(rest >> std::ws).eof())
            bad("expected an entity id");
        node.value = value;
    } else if (key == "cooldown" || key == "time-limit" || key == "tick-interval" ||
               key == "acceptance-radius" || key == "wait-seconds") {
        float number = 0;
        if (!(rest >> number) || !(rest >> std::ws).eof())
            bad("expected a number");
        node.numberA = number;
    } else if (key == "min-distance" || key == "search-radius" || key == "strafe-step") {
        float number = 0;
        if (!(rest >> number) || !(rest >> std::ws).eof())
            bad("expected a number");
        node.numberA = number;
    } else if (key == "max-distance" || key == "keep-distance" || key == "repath-distance") {
        float number = 0;
        if (!(rest >> number) || !(rest >> std::ws).eof())
            bad("expected a number");
        node.numberB = number;
    } else if (key == "memory") {
        int number = 0;
        if (!(rest >> number) || (number != 0 && number != 1) || !(rest >> std::ws).eof())
            bad("expected 0 or 1");
        node.memory = number == 1;
    } else if (key == "loop-count") {
        int number = 0;
        if (!(rest >> number) || !(rest >> std::ws).eof())
            bad("expected an integer");
        node.integerA = number;
    } else if (key == "abort") {
        std::string name;
        if (!(rest >> name) || !(rest >> std::ws).eof())
            bad("expected an abort mode");
        const auto mode = abortModeFromName(name);
        if (!mode)
            bad("unknown abort mode");
        node.abort = *mode;
    } else if (key == "finish-mode") {
        std::string name;
        if (!(rest >> name) || !(rest >> std::ws).eof())
            bad("expected a finish mode");
        const auto mode = finishModeFromName(name);
        if (!mode)
            bad("unknown finish mode");
        node.finishMode = *mode;
    } else if (key == "result") {
        std::string name;
        if (!(rest >> name) || !(rest >> std::ws).eof())
            bad("expected a result");
        const auto result = taskResultFromName(name);
        if (!result)
            bad("unknown result");
        node.result = *result;
    } else if (key == "graph") {
        if (!(rest >> std::quoted(node.asset)) || !(rest >> std::ws).eof())
            bad("expected a quoted graph path");
    } else if (key == "animation") {
        if (!(rest >> std::quoted(node.asset)) || !(rest >> std::ws).eof())
            bad("expected a quoted clip name");
    } else {
        fail("fps-behavior-tree line " + std::to_string(line) + ": unknown property '" + key + "'");
    }
}

struct Parser {
    std::istringstream &in;
    std::size_t line = 0;

    // Returns false when an `endnode` closed this node; true when EOF ended it (only valid for
    // the root).
    bool parseBlock(BehaviorTreeNode &node, bool isRoot) {
        std::string raw;
        while (std::getline(in, raw)) {
            ++line;
            const auto content = trim(raw);
            if (content.empty() || content.front() == '#')
                continue;
            std::istringstream record{std::string(content)};
            record.imbue(std::locale::classic());
            std::string key;
            record >> key;
            if (key == "endnode") {
                if (!(record >> std::ws).eof())
                    fail("fps-behavior-tree line " + std::to_string(line) +
                         ": unexpected trailing data after 'endnode'");
                return false;
            }
            if (key == "node" || key == "decorator" || key == "service") {
                BehaviorTreeNode child;
                readNodeHeader(record, line, child);
                parseBlock(child, false);
                if (key == "decorator")
                    node.decorators.push_back(std::move(child));
                else if (key == "service")
                    node.services.push_back(std::move(child));
                else
                    node.children.push_back(std::move(child));
                continue;
            }
            if (!isRoot && key == "name")
                fail("fps-behavior-tree line " + std::to_string(line) +
                     ": 'name' is only valid at the document top level");
            applyProperty(node, key, record, line);
        }
        if (in.bad())
            fail("fps-behavior-tree document read failed");
        if (!isRoot)
            fail("fps-behavior-tree: unterminated node (missing endnode)");
        return true;
    }
};

} // namespace

BehaviorTreeAsset parseBehaviorTree(std::string_view text) {
    if (text.size() > 4 * 1024 * 1024)
        fail("behavior tree exceeds 4 MiB limit");
    // v2 adds Sequence memory and the navigation tasks; a v1 body is valid unchanged.
    static const std::vector<scene::DocumentMigration> migrations{
        {1, [](std::string_view body) { return std::string(body); }}};
    const auto migrated = scene::migrateVersionedDocument(text, "fps-behavior-tree",
                                                          behaviorTreeFormatVersion, migrations);
    std::istringstream input(migrated);
    input.imbue(std::locale::classic());

    std::string line;
    if (!std::getline(input, line))
        fail("fps-behavior-tree document is empty");
    {
        std::istringstream header(line);
        std::string signature;
        std::uint32_t version = 0;
        if (!(header >> signature >> version) || signature != "fps-behavior-tree" ||
            version != behaviorTreeFormatVersion)
            fail("expected 'fps-behavior-tree " + std::to_string(behaviorTreeFormatVersion) +
                 "' header");
    }

    Parser parser{input};
    BehaviorTreeAsset asset;
    while (std::getline(input, line)) {
        ++parser.line;
        const auto content = trim(line);
        if (content.empty() || content.front() == '#')
            continue;
        std::istringstream record{std::string(content)};
        record.imbue(std::locale::classic());
        std::string key;
        record >> key;
        if (key == "name") {
            if (!(record >> std::quoted(asset.name)) || !(record >> std::ws).eof())
                fail("fps-behavior-tree line " + std::to_string(parser.line) +
                     ": malformed 'name' value; expected a quoted string");
            continue;
        }
        if (key != "node")
            fail("fps-behavior-tree line " + std::to_string(parser.line) +
                 ": expected a root 'node' declaration");
        readNodeHeader(record, parser.line, asset.root);
        parser.parseBlock(asset.root, true);
        break;
    }
    if (asset.root.type == static_cast<NodeType>(0) && asset.root.children.empty() &&
        asset.root.decorators.empty() && asset.root.services.empty() && asset.root.name.empty())
        fail("fps-behavior-tree: missing root node");
    const auto errors = validateBehaviorTree(asset);
    if (!errors.empty())
        fail("fps-behavior-tree invalid: " + errors.front());
    return asset;
}

namespace {

void serializeNode(std::ostringstream &out, const BehaviorTreeNode &node, int indent,
                   const char *keyword) {
    const std::string pad(static_cast<std::size_t>(indent) * 2, ' ');
    out << pad << keyword << ' ' << nodeTypeName(node.type) << ' ';
    writeQuoted(out, node.name);
    out << '\n';

    const auto writeKey = [&](const char *label, const std::string &value) {
        out << pad << "  " << label << ' ';
        writeQuoted(out, value);
        out << '\n';
    };

    if (!node.key.empty())
        writeKey("key", node.key);
    if (!node.sourceKey.empty())
        writeKey("source-key", node.sourceKey);
    if (!node.resultKey.empty())
        writeKey("result-key", node.resultKey);
    if (node.comparison != Comparison::Equal)
        out << pad << "  comparison " << comparisonName(node.comparison) << '\n';
    if (node.value) {
        if (std::holds_alternative<bool>(*node.value))
            out << pad << "  bool-value " << (std::get<bool>(*node.value) ? 1 : 0) << '\n';
        else if (std::holds_alternative<std::int64_t>(*node.value))
            out << pad << "  int-value " << std::get<std::int64_t>(*node.value) << '\n';
        else if (std::holds_alternative<float>(*node.value))
            out << pad << "  float-value " << std::get<float>(*node.value) << '\n';
        else if (std::holds_alternative<core::Vec3>(*node.value)) {
            const auto v = std::get<core::Vec3>(*node.value);
            out << pad << "  vector-value " << v.x << ' ' << v.y << ' ' << v.z << '\n';
        } else if (std::holds_alternative<std::uint64_t>(*node.value))
            out << pad << "  entity-value " << std::get<std::uint64_t>(*node.value) << '\n';
        else if (std::holds_alternative<std::string>(*node.value))
            writeKey("name-value", std::get<std::string>(*node.value));
    }
    if (node.numberA != 0) {
        const char *label = nullptr;
        switch (node.type) {
        case NodeType::Cooldown:
            label = "cooldown";
            break;
        case NodeType::TimeLimit:
            label = "time-limit";
            break;
        case NodeType::UpdateTarget:
        case NodeType::DefaultFocus:
            label = "tick-interval";
            break;
        case NodeType::MoveTo:
        case NodeType::IsAtLocation:
            label = "acceptance-radius";
            break;
        case NodeType::Wait:
            label = "wait-seconds";
            break;
        case NodeType::FindRandomLocation:
            label = "min-distance";
            break;
        case NodeType::FindCoverLocation:
            label = "search-radius";
            break;
        case NodeType::FindStrafeLocation:
            label = "strafe-step";
            break;
        default:
            break;
        }
        if (label)
            out << pad << "  " << label << ' ' << node.numberA << '\n';
    }
    if (node.numberB != 0) {
        const char *label = nullptr;
        switch (node.type) {
        case NodeType::MoveTo:
            label = "repath-distance";
            break;
        case NodeType::FindRandomLocation:
            label = "max-distance";
            break;
        case NodeType::FindStrafeLocation:
            label = "keep-distance";
            break;
        default:
            break;
        }
        if (label)
            out << pad << "  " << label << ' ' << node.numberB << '\n';
    }
    if (node.memory && node.type == NodeType::Sequence)
        out << pad << "  memory 1\n";
    if (node.integerA != 1 && node.type == NodeType::Loop)
        out << pad << "  loop-count " << node.integerA << '\n';
    if (node.abort != AbortMode::None)
        out << pad << "  abort " << abortModeName(node.abort) << '\n';
    if (node.type == NodeType::SimpleParallel && node.finishMode != FinishMode::Immediate)
        out << pad << "  finish-mode " << finishModeName(node.finishMode) << '\n';
    if (node.type == NodeType::FinishWithResult && node.result != TaskResult::Success)
        out << pad << "  result " << taskResultName(node.result) << '\n';
    if (!node.asset.empty()) {
        if (node.type == NodeType::RunGraph)
            writeKey("graph", node.asset);
        else if (node.type == NodeType::PlayAnimation)
            writeKey("animation", node.asset);
    }

    for (const auto &decorator : node.decorators)
        serializeNode(out, decorator, indent + 1, "decorator");
    for (const auto &service : node.services)
        serializeNode(out, service, indent + 1, "service");
    for (const auto &child : node.children)
        serializeNode(out, child, indent + 1, "node");
    out << pad << "endnode\n";
}

} // namespace

std::string serializeBehaviorTree(const BehaviorTreeAsset &asset) {
    const auto errors = validateBehaviorTree(asset);
    if (!errors.empty())
        throw std::invalid_argument("cannot save fps-behavior-tree: " + errors.front());
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << "fps-behavior-tree " << behaviorTreeFormatVersion << '\n';
    text << "name ";
    writeQuoted(text, asset.name);
    text << '\n';
    // The root keyword is always `node`; its own block indents children.
    {
        std::ostringstream body;
        body.imbue(std::locale::classic());
        serializeNode(body, asset.root, 0, "node");
        text << body.str();
    }
    return text.str();
}

namespace {

enum class ValidationRole : std::uint8_t { Root, Child, Decorator, Service };

void validateNode(const BehaviorTreeNode &node, ValidationRole role, std::string_view path,
                  std::vector<std::string> &errors, std::size_t depth) {
    const std::string where = std::string(path) + " (" + nodeTypeName(node.type) + ")";
    if (depth > 64)
        errors.push_back(where + ": exceeds the maximum nesting depth of 64");

    if (role == ValidationRole::Root || role == ValidationRole::Child) {
        if (isDecorator(node.type) || isService(node.type))
            errors.push_back(where + ": decorators and services must be attached to a node");
        else if (isComposite(node.type) && node.children.empty())
            errors.push_back(where + ": composites must have at least one child node");
        else if (isTask(node.type) && !node.children.empty())
            errors.push_back(where + ": tasks cannot have child nodes");
    } else if (role == ValidationRole::Decorator) {
        if (!isDecorator(node.type))
            errors.push_back(where + ": attached decorators must use a decorator node type");
        if (!node.children.empty() || !node.decorators.empty() || !node.services.empty())
            errors.push_back(where + ": attached decorators cannot have their own children");
    } else if (role == ValidationRole::Service) {
        if (!isService(node.type))
            errors.push_back(where + ": attached services must use a service node type");
        if (!node.children.empty() || !node.decorators.empty() || !node.services.empty())
            errors.push_back(where + ": attached services cannot have their own children");
    }

    // Required key checks.
    const bool needsKey =
        node.type == NodeType::BlackboardCondition || node.type == NodeType::IsAtLocation ||
        node.type == NodeType::UpdateTarget || node.type == NodeType::DefaultFocus ||
        node.type == NodeType::RotateToFace || node.type == NodeType::WaitBlackboardTime ||
        node.type == NodeType::MoveTo || node.type == NodeType::SetBlackboardValue ||
        node.type == NodeType::FindRandomLocation || node.type == NodeType::FindCoverLocation ||
        node.type == NodeType::FindStrafeLocation;
    if (needsKey && node.key.empty())
        errors.push_back(where + ": requires a blackboard 'key'");
    if (node.type == NodeType::SetBlackboardValue && node.sourceKey.empty() && !node.value)
        errors.push_back(where + ": requires 'source-key' or a literal value to write");
    if (node.type == NodeType::FindCoverLocation && node.sourceKey.empty())
        errors.push_back(where + ": requires a 'source-key' holding the threat location");
    if (node.type == NodeType::FindStrafeLocation && node.resultKey.empty())
        errors.push_back(where + ": requires a 'result-key' for the strafe destination");
    if (node.memory && node.type != NodeType::Sequence)
        errors.push_back(where + ": only a Sequence can use memory");
    if (node.type == NodeType::BlackboardCondition && node.comparison != Comparison::Contains &&
        !node.value)
        errors.push_back(where + ": requires a comparison value");

    // Range checks.
    if (node.type == NodeType::Cooldown && node.numberA < 0)
        errors.push_back(where + ": cooldown must not be negative");
    if (node.type == NodeType::TimeLimit && node.numberA <= 0)
        errors.push_back(where + ": time-limit must be positive");
    if ((node.type == NodeType::UpdateTarget || node.type == NodeType::DefaultFocus) &&
        (node.numberA <= 0 || node.numberA > 60))
        errors.push_back(where + ": tick-interval must be within (0, 60]");
    if ((node.type == NodeType::MoveTo || node.type == NodeType::IsAtLocation) &&
        (node.numberA < 0 || node.numberA > 1000))
        errors.push_back(where + ": acceptance-radius must be within [0, 1000]");
    if (node.type == NodeType::FindRandomLocation &&
        (node.numberA < 0 || node.numberB < 0 || (node.numberB > 0 && node.numberB < node.numberA)))
        errors.push_back(where + ": distances must satisfy 0 <= min-distance <= max-distance");
    if (node.type == NodeType::FindCoverLocation && (node.numberA <= 0 || node.numberA > 200))
        errors.push_back(where + ": search-radius must be within (0, 200]");
    if (node.type == NodeType::FindStrafeLocation &&
        (node.numberA <= 0 || node.numberA > 50 || node.numberB < 0))
        errors.push_back(where + ": strafe-step must be within (0, 50] and keep-distance >= 0");
    if (node.type == NodeType::MoveTo && node.numberB < 0)
        errors.push_back(where + ": repath-distance must not be negative");
    if (node.type == NodeType::Wait && node.numberA < 0)
        errors.push_back(where + ": wait-seconds must not be negative");
    if (node.type == NodeType::Loop && node.integerA < -1)
        errors.push_back(where + ": loop-count must be -1 (infinite) or >= 0");
    if (!node.asset.empty() && node.asset.find_first_of("\"\r\n") != std::string::npos)
        errors.push_back(where + ": asset reference must not contain quotes or newlines");

    for (const auto &decorator : node.decorators)
        validateNode(decorator, ValidationRole::Decorator, where + " decorator", errors, depth + 1);
    for (const auto &service : node.services)
        validateNode(service, ValidationRole::Service, where + " service", errors, depth + 1);
    for (const auto &child : node.children)
        validateNode(child, ValidationRole::Child, where + " child", errors, depth + 1);
}

} // namespace

std::vector<std::string> validateBehaviorTree(const BehaviorTreeAsset &asset) {
    std::vector<std::string> errors;
    if (asset.name.empty())
        errors.push_back("name: must not be empty");
    if (!isComposite(asset.root.type))
        errors.push_back("root: the root node must be a composite");
    validateNode(asset.root, ValidationRole::Root, "root", errors, 0);
    return errors;
}

std::vector<std::pair<std::string, std::string>>
behaviorTreeReferences(const BehaviorTreeAsset &asset) {
    std::vector<std::pair<std::string, std::string>> references;
    std::function<void(const BehaviorTreeNode &)> visit = [&](const BehaviorTreeNode &node) {
        if (node.type == NodeType::RunGraph && !node.asset.empty())
            references.emplace_back(node.asset, ".fpsgraph");
        for (const auto &decorator : node.decorators)
            visit(decorator);
        for (const auto &service : node.services)
            visit(service);
        for (const auto &child : node.children)
            visit(child);
    };
    visit(asset.root);
    return references;
}

} // namespace fps::ai
