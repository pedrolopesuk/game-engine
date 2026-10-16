#include "gameplay/fps/world-markers.hpp"

namespace fps::gameplay {
namespace {

constexpr std::uint64_t kMarkerIdBase = 0xF000'0000'0000'0000ull;

scene::Entity marker(std::uint64_t &nextId, core::Vec3 position, float size,
                     std::array<float, 4> tint) {
    scene::Entity entity;
    entity.id = nextId++;
    entity.name = "gameplay marker";
    entity.transform.position = position;
    entity.transform.scale = {size, size, size};
    entity.meshAsset = "builtin:cube";
    entity.tint = tint;
    entity.collider.shape = scene::ColliderShape::None;
    return entity;
}

} // namespace

std::vector<scene::Entity> worldMarkers(const PlayerFrame &frame) {
    std::vector<scene::Entity> markers;
    std::uint64_t nextId = kMarkerIdBase;
    for (const auto &round : frame.projectilePositions)
        markers.push_back(marker(nextId, round, .08f, {1.0f, .85f, .2f, 1}));
    for (std::size_t index = 1; index < frame.throwArc.size(); ++index)
        markers.push_back(marker(nextId, frame.throwArc[index], .04f, {.4f, .9f, 1.0f, 1}));
    for (const auto &pickup : frame.pickups)
        markers.push_back(marker(nextId, pickup.position, .3f, {.3f, 1.0f, .4f, 1}));
    return markers;
}

} // namespace fps::gameplay
