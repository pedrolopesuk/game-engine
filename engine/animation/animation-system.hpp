#pragma once

#include "engine/resources/mesh.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fps::animation {

struct JointPose {
    core::Vec3 translation{};
    std::array<float, 4> rotation{0, 0, 0, 1};
    core::Vec3 scale{1, 1, 1};
};
using Pose = std::vector<JointPose>;

enum class GraphNodeKind : std::uint8_t { Clip, Blend1D, Layer };
enum class LayerMode : std::uint8_t { Masked, Additive };
struct BlendPoint {
    float value = 0;
    std::string node;
};
struct GraphNode {
    std::string name;
    GraphNodeKind kind = GraphNodeKind::Clip;
    std::string clip;
    bool extractRootMotion = false;
    std::string parameter;
    std::vector<BlendPoint> points;
    std::string base;
    std::string overlay;
    LayerMode layerMode = LayerMode::Masked;
    float layerWeight = 1;
    std::vector<std::uint16_t> jointMask;
};
enum class ParameterKind : std::uint8_t { Float, Boolean };
struct GraphParameter {
    std::string name;
    ParameterKind kind = ParameterKind::Float;
    float floatDefault = 0;
    bool boolDefault = false;
};
enum class ConditionOperator : std::uint8_t {
    Greater,
    GreaterEqual,
    Less,
    LessEqual,
    Equal,
    NotEqual
};
struct TransitionCondition {
    std::string parameter;
    ConditionOperator operation = ConditionOperator::Greater;
    float value = 0;
    bool boolValue = false;
};
struct GraphEvent {
    std::string clip;
    std::string name;
    float clipTime = 0;
};
struct GraphState {
    std::string name;
    std::string node;
};
struct GraphTransition {
    std::string from;
    std::string to;
    float crossfadeSeconds = 0;
    TransitionCondition condition;
};
struct AnimationGraph {
    std::string entryState;
    std::vector<GraphNode> nodes;
    std::vector<GraphParameter> parameters;
    std::vector<GraphState> states;
    std::vector<GraphTransition> transitions;
    std::vector<GraphEvent> notifies;
};
struct GraphDiagnostic {
    std::string code;
    std::string message;
};
struct RootMotionSettings {
    bool enabled = false;
    std::uint16_t joint = 0;
};
struct EvaluationResult {
    Pose pose;
    core::Vec3 rootMotion{};
    std::vector<std::string> notifies;
};

std::vector<GraphDiagnostic> validateGraph(const AnimationGraph &graph, const resources::Mesh &mesh,
                                           const std::vector<GraphEvent> &notifies = {},
                                           RootMotionSettings rootMotion = {});
void saveGraph(const std::filesystem::path &path, const AnimationGraph &graph);
AnimationGraph loadGraph(const std::filesystem::path &path);
Pose samplePose(const resources::Mesh &mesh, const resources::AnimationClip &clip, float time);
Pose blendPoses(const Pose &a, const Pose &b, float weight);
// Joint transforms in skinned-mesh space (the space deformPose vertices are in) for attaching
// props such as a weapon to a hand. Same parent-order validation as poseSkinMatrices.
std::vector<core::Mat4> poseJointMatrices(const resources::Mesh &mesh, const Pose &pose);
std::vector<core::Mat4> poseSkinMatrices(const resources::Mesh &mesh, const Pose &pose);
std::vector<resources::MeshVertex> deformPose(const resources::Mesh &mesh, const Pose &pose);

// Deterministic graph player. Parameters are typed and validated against graph declarations.
class GraphPlayer {
  public:
    GraphPlayer(std::shared_ptr<const resources::Mesh> mesh, AnimationGraph graph,
                std::vector<GraphEvent> notifies = {}, RootMotionSettings rootMotion = {});
    void setFloat(std::string_view name, float value);
    void setBool(std::string_view name, bool value);
    EvaluationResult advance(float deltaSeconds);
    std::string_view state() const {
        return currentState;
    }

  private:
    std::shared_ptr<const resources::Mesh> mesh;
    AnimationGraph graph;
    std::vector<GraphEvent> events;
    RootMotionSettings rootMotion;
    std::unordered_map<std::string, float> floats;
    std::unordered_map<std::string, bool> bools;
    std::unordered_map<std::string, float> nodeTimes;
    std::string currentState;
    std::string fadingFrom;
    float fadeElapsed = 0;
    float fadeDuration = 0;
    float graphTime = 0;
    EvaluationResult lastResult;
};

struct PlaybackSettings {
    std::string clip;
    float speed = 1;
    bool loop = true;
};

struct GraphPlaybackSettings {
    AnimationGraph graph;
};

struct PlaybackState {
    float time = 0;
    float speed = 1;
    bool loop = true;
    bool paused = false;
    bool stopped = false;
};

// Runtime playback is transient and keyed by stable scene entity ID. Mesh snapshots are retained
// while active; no renderer or graphics API type crosses this boundary.
class AnimationSystem {
  public:
    void play(std::uint64_t entity, std::shared_ptr<const resources::Mesh> mesh,
              const PlaybackSettings &settings);
    void playGraph(std::uint64_t entity, std::shared_ptr<const resources::Mesh> mesh,
                   AnimationGraph graph);
    bool setGraphFloat(std::uint64_t entity, std::string_view name, float value);
    bool setGraphBool(std::uint64_t entity, std::string_view name, bool value);
    std::optional<std::string> graphState(std::uint64_t entity) const;
    bool pause(std::uint64_t entity, bool paused);
    bool stop(std::uint64_t entity);
    void remove(std::uint64_t entity);
    void advance(double deltaSeconds);
    std::optional<PlaybackState> state(std::uint64_t entity) const;
    std::vector<resources::MeshVertex> deform(std::uint64_t entity) const;
    // The pose `deform` skins with (mesh joint order), for attaching props to a joint; nullopt
    // when the entity is not playing. Same pose the vertices were deformed from this frame.
    std::optional<Pose> pose(std::uint64_t entity) const;

  private:
    struct ActivePlayback {
        std::shared_ptr<const resources::Mesh> mesh;
        std::size_t clip = 0;
        PlaybackState state;
        std::unique_ptr<GraphPlayer> graph;
        EvaluationResult graphResult;
    };
    std::unordered_map<std::uint64_t, ActivePlayback> active;
};

std::vector<core::Mat4> skinMatrices(const resources::Mesh &mesh,
                                     const resources::AnimationClip &clip, float time);
std::vector<resources::MeshVertex> deformMesh(const resources::Mesh &mesh,
                                              const resources::AnimationClip &clip, float time);

} // namespace fps::animation
