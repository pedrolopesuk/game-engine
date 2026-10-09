#include "gameplay/fps/destruction.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <stdexcept>
#include <string>

namespace fps::gameplay {
namespace {

using scene::DamageType;
using scene::DestructionMode;

core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
core::Vec3 sub(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
core::Vec3 scaled(core::Vec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}
float length(core::Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}
core::Vec3 normalized(core::Vec3 v, core::Vec3 fallback) {
    const float l = length(v);
    return l > 1e-6f && std::isfinite(l) ? scaled(v, 1 / l) : fallback;
}
bool finite(core::Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
float component(core::Vec3 v, int axis) {
    return axis == 0 ? v.x : axis == 1 ? v.y : v.z;
}
void setComponent(core::Vec3 &v, int axis, float value) {
    (axis == 0 ? v.x : axis == 1 ? v.y : v.z) = value;
}
core::Vec3 absolute(core::Vec3 v) {
    return {std::abs(v.x), std::abs(v.y), std::abs(v.z)};
}

// Scene Euler rotation (X then Y then Z) as a 3x3 row-major array.
std::array<float, 9> rotationMatrix(core::Vec3 rotation) {
    const auto m = core::modelMatrix({}, {1, 1, 1}, rotation);
    return {m.at(0, 0), m.at(0, 1), m.at(0, 2), m.at(1, 0), m.at(1, 1),
            m.at(1, 2), m.at(2, 0), m.at(2, 1), m.at(2, 2)};
}
core::Vec3 rotate(core::Vec3 rotation, core::Vec3 v) {
    const auto m = rotationMatrix(rotation);
    return {m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z,
            m[6] * v.x + m[7] * v.y + m[8] * v.z};
}
core::Vec3 unrotate(core::Vec3 rotation, core::Vec3 v) {
    const auto m = rotationMatrix(rotation);
    return {m[0] * v.x + m[3] * v.y + m[6] * v.z, m[1] * v.x + m[4] * v.y + m[7] * v.z,
            m[2] * v.x + m[5] * v.y + m[8] * v.z};
}

std::uint32_t xorshift(std::uint32_t &state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

float unit(std::uint32_t &state) {
    return static_cast<float>(xorshift(state) >> 8) / static_cast<float>(1u << 24);
}

// Distance from `point` to an axis-aligned box centred at `center` with full extents `size`.
float boxDistance(core::Vec3 point, core::Vec3 center, core::Vec3 size) {
    const auto d = sub(point, center);
    const core::Vec3 outside{std::max(0.f, std::abs(d.x) - size.x * .5f),
                             std::max(0.f, std::abs(d.y) - size.y * .5f),
                             std::max(0.f, std::abs(d.z) - size.z * .5f)};
    return length(outside);
}

// World AABB of a rotated box (half extents rotated into world axes).
void worldBounds(const scene::Entity &entity, core::Vec3 &min, core::Vec3 &max) {
    const auto m = rotationMatrix(entity.transform.rotation);
    const auto half = scaled(absolute(entity.transform.scale), .5f);
    const core::Vec3 extent{
        std::abs(m[0]) * half.x + std::abs(m[1]) * half.y + std::abs(m[2]) * half.z,
        std::abs(m[3]) * half.x + std::abs(m[4]) * half.y + std::abs(m[5]) * half.z,
        std::abs(m[6]) * half.x + std::abs(m[7]) * half.y + std::abs(m[8]) * half.z};
    min = sub(entity.transform.position, extent);
    max = add(entity.transform.position, extent);
}

bool overlapXZ(core::Vec3 aMin, core::Vec3 aMax, core::Vec3 bMin, core::Vec3 bMax) {
    constexpr float margin = .01f;
    return aMin.x < bMax.x - margin && bMin.x < aMax.x - margin && aMin.z < bMax.z - margin &&
           bMin.z < aMax.z - margin;
}

float effectiveSplinter(const scene::DestructionPresetAsset &preset) {
    switch (preset.shape) {
    case scene::FragmentShape::Chunks:
        return 0;
    case scene::FragmentShape::Planks:
        return std::max(.8f, preset.splinter);
    case scene::FragmentShape::Shards:
        return preset.splinter;
    }
    return preset.splinter;
}

constexpr float supportContact = .06f; // metres between a bottom face and a supporting top face

} // namespace

std::vector<FragmentBox> fractureBox(core::Vec3 size, int count, float splinter,
                                     std::uint32_t seed) {
    count = std::clamp(count, 2, 64);
    splinter = std::isfinite(splinter) ? std::clamp(splinter, 0.f, 1.f) : 0.f;
    size = absolute(size);
    if (!finite(size) || size.x <= 0 || size.y <= 0 || size.z <= 0)
        throw std::invalid_argument("fracture box size must be finite and positive");
    std::uint32_t state = seed ? seed : 0x9E37'79B9u;
    for (int warm = 0; warm < 4; ++warm)
        (void)xorshift(state);
    std::vector<FragmentBox> pieces;
    pieces.reserve(static_cast<std::size_t>(count));
    pieces.push_back({{}, size});
    // The source's longest axis is the grain: splinters run along it.
    int grain = 0;
    for (int axis = 1; axis < 3; ++axis)
        if (component(size, axis) > component(size, grain))
            grain = axis;
    while (static_cast<int>(pieces.size()) < count) {
        std::size_t largest = 0;
        float largestVolume = -1;
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const auto s = pieces[i].size;
            const float volume = s.x * s.y * s.z;
            if (volume > largestVolume) {
                largestVolume = volume;
                largest = i;
            }
        }
        const auto box = pieces[largest];
        // Cut across big dimensions (size^2 weights avoid slicing thin panes into wafers). The
        // grain axis is down-weighted by splinter unless a piece is already a very long stick.
        std::array<float, 3> weights{};
        float maxOther = 0;
        for (int axis = 0; axis < 3; ++axis)
            if (axis != grain)
                maxOther = std::max(maxOther, component(box.size, axis));
        const bool overlong = component(box.size, grain) > 10 * std::max(maxOther, 1e-4f);
        float total = 0;
        for (int axis = 0; axis < 3; ++axis) {
            const float extent = component(box.size, axis);
            float weight = extent * extent;
            if (axis == grain && !overlong)
                weight *= (1 - splinter) * (1 - splinter) + .01f;
            weights[static_cast<std::size_t>(axis)] = weight;
            total += weight;
        }
        float pick = unit(state) * total;
        int axis = 2;
        for (int candidate = 0; candidate < 3; ++candidate) {
            pick -= weights[static_cast<std::size_t>(candidate)];
            if (pick <= 0) {
                axis = candidate;
                break;
            }
        }
        const float t = .3f + .4f * unit(state);
        const float extent = component(box.size, axis);
        const float low = component(box.center, axis) - extent * .5f;
        FragmentBox first = box, second = box;
        setComponent(first.size, axis, extent * t);
        setComponent(second.size, axis, extent * (1 - t));
        setComponent(first.center, axis, low + extent * t * .5f);
        setComponent(second.center, axis, low + extent * t + extent * (1 - t) * .5f);
        pieces[largest] = first;
        pieces.push_back(second);
    }
    return pieces;
}

Destruction::Destruction(std::span<const scene::Entity> entities,
                         std::shared_ptr<const GameplayContent> library, std::uint32_t seed)
    : content(library ? std::move(library) : std::make_shared<const GameplayContent>()),
      state(seed ? seed : 1u) {
    budget = static_cast<std::size_t>(content->settings().debrisBudget);
    for (const auto &entity : entities) {
        if (entity.id == 0)
            continue;
        const bool solidStatic = entity.collider.shape != scene::ColliderShape::None &&
                                 entity.collider.collisionEnabled &&
                                 entity.collider.motion == scene::ColliderMotion::Static;
        if (solidStatic) {
            StaticBox box;
            box.entity = entity.id;
            worldBounds(entity, box.min, box.max);
            statics.push_back(box);
        }
        if (!entity.destructible || !entity.destructible->enabled ||
            scene::destructibleError(*entity.destructible))
            continue;
        const auto presetHandle = content->presetHandle(entity.destructible->preset);
        const auto *preset = content->preset(presetHandle);
        if (!preset || entity.collider.shape == scene::ColliderShape::None)
            continue; // missing presets were reported by the content loader
        Source source;
        source.entity = entity;
        source.preset = preset;
        source.links = content->presetLinks(presetHandle);
        const auto material = content->materialFor(entity.collider);
        source.material = content->material(material);
        source.breakSound = source.links.breakSound ? source.links.breakSound
                                                    : content->materialLinks(material).breakSound;
        const auto &settings = *entity.destructible;
        source.maxHealth = preset->health * settings.healthScale;
        source.health = source.maxHealth;
        source.anchored = settings.anchor == scene::DestructibleAnchor::Preset
                              ? preset->anchored
                              : settings.anchor == scene::DestructibleAnchor::Anchored;
        // Cell grids are for static structures; moving bodies fracture whole.
        source.cells = preset->mode == DestructionMode::Cells &&
                       entity.collider.motion == scene::ColliderMotion::Static;
        if (source.cells) {
            const auto size = absolute(entity.transform.scale);
            float cell = settings.cellSize > 0 ? settings.cellSize : preset->cellSize;
            for (;;) {
                for (int axis = 0; axis < 3; ++axis)
                    source.grid[static_cast<std::size_t>(axis)] = std::clamp(
                        static_cast<int>(std::lround(component(size, axis) / cell)), 1, 64);
                if (source.grid[0] * source.grid[1] * source.grid[2] <= preset->maxCells)
                    break;
                cell *= 1.15f; // coarsen until the grid fits the preset's cell budget
            }
            source.cellSize = {size.x / static_cast<float>(source.grid[0]),
                               size.y / static_cast<float>(source.grid[1]),
                               size.z / static_cast<float>(source.grid[2])};
            const auto count =
                static_cast<std::size_t>(source.grid[0] * source.grid[1] * source.grid[2]);
            source.cellMaxHealth = preset->cellHealth * settings.healthScale;
            source.cellHealth.assign(count, source.cellMaxHealth);
            source.cellAlive.assign(count, 1);
            source.collapseTimer.assign(count, -1);
            source.maxHealth = source.cellMaxHealth * static_cast<float>(count);
            source.health = source.maxHealth;
        }
        if (entity.explosive && entity.explosive->enabled &&
            !scene::explosiveError(*entity.explosive))
            source.explosive = *entity.explosive;
        index[entity.id] = sources.size();
        sources.push_back(std::move(source));
    }
    fragments.reserve(budget);
    output.reserve(budget + sources.size() * 4);
}

void Destruction::attach(physics::World &world) {
    for (const auto &source : sources)
        if (!source.cells && source.preset->mode == DestructionMode::Fracture &&
            source.preset->impulseThreshold > 0)
            (void)world.setImpactReporting(source.entity.id, true);
}

bool Destruction::empty() const {
    return sources.empty();
}

float Destruction::random01() {
    return unit(state);
}

float Destruction::random(float low, float high) {
    return low + (high - low) * random01();
}

Destruction::Source *Destruction::find(std::uint64_t entity) {
    if (const auto found = index.find(entity); found != index.end())
        return &sources[found->second];
    if (const auto owner = cellOwner.find(entity); owner != cellOwner.end())
        return &sources[owner->second];
    return nullptr;
}

const Destruction::Source *Destruction::find(std::uint64_t entity) const {
    if (const auto found = index.find(entity); found != index.end())
        return &sources[found->second];
    if (const auto owner = cellOwner.find(entity); owner != cellOwner.end())
        return &sources[owner->second];
    return nullptr;
}

float Destruction::multiplier(const Source &source, DamageType type) const {
    return source.material ? source.material->multiplier(type) : 1.f;
}

core::Vec3 Destruction::toLocal(const Source &source, core::Vec3 world) const {
    return unrotate(source.entity.transform.rotation, sub(world, source.entity.transform.position));
}

core::Vec3 Destruction::toWorld(const Source &source, core::Vec3 local) const {
    return add(source.entity.transform.position, rotate(source.entity.transform.rotation, local));
}

core::Vec3 Destruction::cellCenter(const Source &source, std::size_t cell) const {
    const auto nx = static_cast<std::size_t>(source.grid[0]);
    const auto ny = static_cast<std::size_t>(source.grid[1]);
    const auto x = cell % nx, y = (cell / nx) % ny, z = cell / (nx * ny);
    const auto size = absolute(source.entity.transform.scale);
    return {-size.x * .5f + (static_cast<float>(x) + .5f) * source.cellSize.x,
            -size.y * .5f + (static_cast<float>(y) + .5f) * source.cellSize.y,
            -size.z * .5f + (static_cast<float>(z) + .5f) * source.cellSize.z};
}

void Destruction::playBreak(const Source &source, core::Vec3 position) {
    if (source.breakSound)
        sounds.push_back({source.breakSound, position, 1, 1});
}

void Destruction::enterDamaged(Source &source, core::Vec3 point) {
    if (source.stage != DestructionStage::Intact)
        return;
    source.stage = DestructionStage::Damaged;
    if (!source.hidden) {
        source.hidden = true;
        hiddenIds.push_back(source.entity.id);
    }
    if (source.links.damagedEffect) {
        EffectSpawn spawn;
        spawn.effect = source.links.damagedEffect;
        spawn.position = finite(point) ? point : source.entity.transform.position;
        spawn.normal = normalized(scaled(source.hitDirection, -1), {0, 1, 0});
        spawn.volume = absolute(source.entity.transform.scale);
        spawn.extent = std::max({spawn.volume.x, spawn.volume.y, spawn.volume.z});
        spawn.decals = false;
        effects.push_back(spawn);
    }
    events.push_back({source.entity.id, DestructionEvent::Kind::Damaged, point, 0, 0});
}

void Destruction::destroy(Source &source) {
    source.stage = DestructionStage::Destroyed;
    source.health = 0;
    brokenIds.push_back(source.entity.id);
    if (!source.hidden) {
        source.hidden = true;
        hiddenIds.push_back(source.entity.id);
    }
    if (source.explosive && !source.exploded && source.explodeTimer < 0)
        source.explodeTimer = source.explosive->delay;
    pendingSupport.push_back(static_cast<std::size_t>(&source - sources.data()));
}

bool Destruction::applyDamage(std::uint64_t entity, float amount, DamageType type, core::Vec3 point,
                              core::Vec3 direction) {
    auto *found = find(entity);
    if (!found || !std::isfinite(amount) || amount <= 0)
        return false;
    auto &source = *found;
    if (source.stage == DestructionStage::Destroyed || source.pending || source.collapsed)
        return false;
    const float damage = amount * multiplier(source, type);
    if (damage <= 0)
        return false; // immune to this damage type
    if (finite(point)) {
        source.hitPoint = point;
        source.hitDirection = finite(direction) ? direction : core::Vec3{};
        source.hasHit = true;
    }
    if (source.cells) {
        auto local = finite(point) ? toLocal(source, point) : core::Vec3{};
        // Nudge the surface point into the hit cell along the ray.
        if (finite(point) && finite(direction))
            local = add(
                local, scaled(unrotate(source.entity.transform.rotation, normalized(direction, {})),
                              .01f));
        (void)damageCells(source, local, source.preset->damageRadius, damage, false, 1);
        return true;
    }
    source.health -= damage;
    if (source.preset->damagedThreshold > 0 &&
        source.health <= source.maxHealth * source.preset->damagedThreshold && source.health > 0)
        enterDamaged(source, point);
    if (source.health <= 0) {
        if (source.preset->mode == DestructionMode::Dent)
            dent(source);
        else {
            source.pending = true;
            if (source.stage == DestructionStage::Intact)
                enterDamaged(source, point);
        }
    }
    return true;
}

int Destruction::damageCells(Source &source, core::Vec3 localPoint, float radius, float amount,
                             bool radial, float falloff) {
    // Bullets: the cell under the hit takes full damage, neighbours within `radius` fall off.
    // Explosions: every cell within `radius` of the centre takes falloff-scaled damage.
    std::size_t nearest = source.cellAlive.size();
    float nearestDistance = std::numeric_limits<float>::max();
    int removed = 0;
    std::vector<std::pair<std::size_t, float>> hits;
    for (std::size_t cell = 0; cell < source.cellAlive.size(); ++cell) {
        if (!source.cellAlive[cell])
            continue;
        const float distance = boxDistance(localPoint, cellCenter(source, cell), source.cellSize);
        if (distance < nearestDistance) {
            nearestDistance = distance;
            nearest = cell;
        }
        if (distance <= radius)
            hits.emplace_back(cell, distance);
    }
    if (!radial && nearest < source.cellAlive.size() &&
        std::none_of(
            hits.begin(), hits.end(), [&](const auto &hit) { return hit.first == nearest; }))
        hits.emplace_back(nearest, 0.f);
    for (const auto &[cell, distance] : hits) {
        float scale = 1;
        if (radius > 0 && !(cell == nearest && !radial))
            scale = std::pow(std::clamp(1 - distance / radius, 0.f, 1.f), falloff);
        const float damage = amount * scale;
        if (damage <= 0)
            continue;
        source.cellHealth[cell] -= damage;
        source.health -= std::min(damage, source.cellHealth[cell] + damage);
        if (source.cellHealth[cell] <= 0) {
            removeCell(source, cell, false);
            ++removed;
        }
    }
    source.health = std::max(0.f, source.health);
    if (removed > 0) {
        const auto position = toWorld(source, localPoint);
        if (source.stage == DestructionStage::Intact)
            enterDamaged(source, position);
        events.push_back(
            {source.entity.id, DestructionEvent::Kind::CellsRemoved, position, 0, removed});
        playBreak(source, position);
        updateStructure(source);
        if (std::none_of(source.cellAlive.begin(), source.cellAlive.end(),
                         [](std::uint8_t alive) { return alive != 0; })) {
            destroy(source);
            events.push_back({source.entity.id, DestructionEvent::Kind::Destroyed,
                              source.entity.transform.position, 0, 0});
        }
    }
    return removed;
}

void Destruction::removeCell(Source &source, std::size_t cell, bool collapse) {
    if (!source.cellAlive[cell])
        return;
    source.cellAlive[cell] = 0;
    source.cellHealth[cell] = 0;
    source.collapseTimer[cell] = -1;
    source.cellsDirty = true;
    pieceQueue.push_back({static_cast<std::size_t>(&source - sources.data()), cell, collapse});
}

void Destruction::updateStructure(Source &source) {
    // 0-1 BFS from anchored cells: vertical neighbours cost 0 (columns carry load), horizontal
    // neighbours cost 1. A cell farther than the preset's support distance from any anchored
    // column - or not connected at all - is unsupported and collapses after the delay.
    const int nx = source.grid[0], ny = source.grid[1], nz = source.grid[2];
    const auto at = [&](int x, int y, int z) {
        return static_cast<std::size_t>(x + nx * (y + ny * z));
    };
    constexpr int unreachable = std::numeric_limits<int>::max();
    std::vector<int> distance(source.cellAlive.size(), unreachable);
    std::deque<std::size_t> queue;
    if (source.anchored) {
        for (int z = 0; z < nz; ++z)
            for (int x = 0; x < nx; ++x)
                if (source.cellAlive[at(x, 0, z)]) {
                    distance[at(x, 0, z)] = 0;
                    queue.push_back(at(x, 0, z));
                }
    } else {
        // Free-standing: the largest connected island keeps standing; the rest falls.
        std::vector<int> island(source.cellAlive.size(), -1);
        int best = -1;
        std::size_t bestSize = 0;
        int islands = 0;
        for (std::size_t start = 0; start < source.cellAlive.size(); ++start) {
            if (!source.cellAlive[start] || island[start] >= 0)
                continue;
            std::vector<std::size_t> stack{start};
            island[start] = islands;
            std::size_t size = 0;
            while (!stack.empty()) {
                const auto cell = stack.back();
                stack.pop_back();
                ++size;
                const int x = static_cast<int>(cell % static_cast<std::size_t>(nx));
                const int y = static_cast<int>((cell / static_cast<std::size_t>(nx)) %
                                               static_cast<std::size_t>(ny));
                const int z = static_cast<int>(cell / static_cast<std::size_t>(nx * ny));
                const int offsets[6][3]{{1, 0, 0},  {-1, 0, 0}, {0, 1, 0},
                                        {0, -1, 0}, {0, 0, 1},  {0, 0, -1}};
                for (const auto &o : offsets) {
                    const int px = x + o[0], py = y + o[1], pz = z + o[2];
                    if (px < 0 || py < 0 || pz < 0 || px >= nx || py >= ny || pz >= nz)
                        continue;
                    const auto next = at(px, py, pz);
                    if (source.cellAlive[next] && island[next] < 0) {
                        island[next] = islands;
                        stack.push_back(next);
                    }
                }
            }
            if (size > bestSize) {
                bestSize = size;
                best = islands;
            }
            ++islands;
        }
        for (std::size_t cell = 0; cell < island.size(); ++cell)
            if (island[cell] == best && best >= 0) {
                distance[cell] = 0;
                queue.push_back(cell);
            }
    }
    while (!queue.empty()) {
        const auto cell = queue.front();
        queue.pop_front();
        const int x = static_cast<int>(cell % static_cast<std::size_t>(nx));
        const int y =
            static_cast<int>((cell / static_cast<std::size_t>(nx)) % static_cast<std::size_t>(ny));
        const int z = static_cast<int>(cell / static_cast<std::size_t>(nx * ny));
        const int offsets[6][4]{{0, 1, 0, 0},  {0, -1, 0, 0}, {1, 0, 0, 1},
                                {-1, 0, 0, 1}, {0, 0, 1, 1},  {0, 0, -1, 1}};
        for (const auto &o : offsets) {
            const int px = x + o[0], py = y + o[1], pz = z + o[2];
            if (px < 0 || py < 0 || pz < 0 || px >= nx || py >= ny || pz >= nz)
                continue;
            const auto next = at(px, py, pz);
            if (!source.cellAlive[next])
                continue;
            const int candidate = distance[cell] + o[3];
            if (candidate < distance[next]) {
                distance[next] = candidate;
                if (o[3] == 0)
                    queue.push_front(next);
                else
                    queue.push_back(next);
            }
        }
    }
    const int limit = source.preset->supportDistance;
    for (std::size_t cell = 0; cell < source.cellAlive.size(); ++cell) {
        if (!source.cellAlive[cell] || source.collapseTimer[cell] >= 0)
            continue;
        const bool supported =
            distance[cell] != unreachable && (limit <= 0 || distance[cell] <= limit);
        if (!supported)
            source.collapseTimer[cell] = source.preset->collapseDelay;
    }
}

int Destruction::applyShots(const CombatEvents &combat, float damagePerHit, DamageType type) {
    int landed = 0;
    for (const auto &shot : combat.shotEnds)
        if (shot.hit && shot.entity != 0 &&
            applyDamage(shot.entity, damagePerHit * shot.damageScale, type, shot.end,
                        shot.direction))
            ++landed;
    return landed;
}

int Destruction::applyRadialDamage(core::Vec3 center, float radius, float damage, DamageType type,
                                   float falloff) {
    if (!finite(center) || !std::isfinite(radius) || radius <= 0 || !std::isfinite(damage) ||
        damage <= 0 || !std::isfinite(falloff) || falloff < 0)
        return 0;
    int landed = 0;
    for (auto &source : sources) {
        if (source.stage == DestructionStage::Destroyed || source.pending || source.collapsed)
            continue;
        const auto local = toLocal(source, center);
        const auto size = absolute(source.entity.transform.scale);
        const float distance = boxDistance(local, {}, size);
        if (distance >= radius)
            continue;
        const float scaledDamage = damage * multiplier(source, type);
        if (scaledDamage <= 0)
            continue;
        const auto direction = normalized(sub(source.entity.transform.position, center), {0, 1, 0});
        if (source.cells) {
            source.hitPoint = center;
            source.hitDirection = direction;
            source.hasHit = true;
            (void)damageCells(source, local, radius, scaledDamage, true, falloff);
            ++landed;
            continue;
        }
        const float amount = damage * std::pow(1 - distance / radius, falloff);
        if (amount > 0 &&
            applyDamage(source.entity.id, amount, type,
                        add(source.entity.transform.position, scaled(direction, -.01f)), direction))
            ++landed;
    }
    return landed;
}

void Destruction::dent(Source &source) {
    // Dent mode never breaks: an effect and a heavy clang, then it is "fresh" again.
    source.health = source.maxHealth;
    const auto center = source.hasHit ? source.hitPoint : source.entity.transform.position;
    if (source.links.dentEffect) {
        EffectSpawn spawn;
        spawn.effect = source.links.dentEffect;
        spawn.position = center;
        spawn.normal = normalized(scaled(source.hitDirection, -1), {0, 1, 0});
        spawn.decals = false;
        effects.push_back(spawn);
    }
    events.push_back({source.entity.id, DestructionEvent::Kind::Dented, center, 0, 0});
}

void Destruction::expireOldest(physics::World &world) {
    if (fragments.empty())
        return;
    (void)world.removeBody(fragments.front().entity.id);
    fragments.erase(fragments.begin());
}

void Destruction::addFragment(physics::World &world, scene::Entity fragment, const Source &source,
                              core::Vec3 velocity, core::Vec3 spin) {
    if (budget == 0)
        return;
    while (!fragments.empty() && fragments.size() >= budget)
        expireOldest(world);
    const auto &preset = *source.preset;
    fragment.id = destructionFragmentBaseId +
                  (nextFragment++ % (destructionCellBaseId - destructionFragmentBaseId));
    fragment.name = "debris";
    fragment.gameObject.reset();
    fragment.destructible.reset();
    fragment.explosive.reset();
    fragment.target = 0;
    fragment.parent = 0;
    auto &collider = fragment.collider;
    collider.shape = scene::ColliderShape::Box;
    collider.motion = scene::ColliderMotion::Dynamic;
    collider.collisionEnabled = true;
    collider.queryEnabled = preset.debrisCollision;
    collider.target = 0;
    collider.linearDamping = .1f;
    collider.angularDamping = .25f;
    collider.initialVelocity = velocity;
    physics::BodyOptions options;
    options.angularVelocity = spin;
    options.debris = !preset.debrisCollision;
    if (!world.addBody(fragment, options))
        return;
    Fragment live;
    live.entity = std::move(fragment);
    live.persistence = preset.persistence;
    live.lifetime = preset.persistence == scene::DebrisPersistence::Persist
                        ? std::numeric_limits<float>::infinity()
                        : preset.debrisLifetime * random(.85f, 1.15f);
    live.fade = preset.persistence == scene::DebrisPersistence::Fade
                    ? std::min(preset.debrisFade, live.lifetime)
                    : 0;
    fragments.push_back(std::move(live));
}

void Destruction::fracture(physics::World &world, Source &source) {
    source.pending = false;
    const auto &preset = *source.preset;
    auto transform = source.entity.transform;
    core::Vec3 inherited{};
    if (const auto pose = world.bodyTransform(source.entity.id)) {
        transform.position = pose->position;
        transform.rotation = pose->rotation;
    }
    if (const auto velocity = world.bodyVelocity(source.entity.id))
        inherited = scaled(*velocity, preset.inheritVelocity);
    const bool wasDynamic = source.entity.collider.motion == scene::ColliderMotion::Dynamic;
    (void)world.removeBody(source.entity.id);
    source.entity.transform = transform;
    destroy(source);

    const auto size = absolute(transform.scale);
    const float volume = std::max(1e-6f, size.x * size.y * size.z);
    // More pieces until the largest fits the preset's maximum size (bounded by 64).
    const float largest = std::max(preset.fragmentSize.max, .005f);
    const int needed = static_cast<int>(std::ceil(volume / (largest * largest * largest)));
    const auto pieces = fractureBox(
        size, std::clamp(std::max(preset.fragmentCount, needed), 2, 64), effectiveSplinter(preset),
        static_cast<std::uint32_t>(source.entity.id * 2654435761u) ^ 0xB5E5'7A11u);
    const float density = source.material ? source.material->density : 1000.f;
    const float totalMass =
        (wasDynamic && source.entity.collider.massKg > 0 ? source.entity.collider.massKg
                                                         : volume * density) *
        preset.massScale;
    const auto origin = source.hasHit ? source.hitPoint : transform.position;
    const auto push = normalized(source.hitDirection, {});
    int spawned = 0;
    for (const auto &piece : pieces) {
        // Pieces below the minimum size become part of the dust effect instead of bodies.
        if (std::max({piece.size.x, piece.size.y, piece.size.z}) < preset.fragmentSize.min &&
            spawned + 1 < static_cast<int>(pieces.size()))
            continue;
        const auto center = add(transform.position, rotate(transform.rotation, piece.center));
        scene::Entity fragment = source.entity;
        fragment.mesh = true;
        fragment.meshAsset = "builtin:cube";
        fragment.transform = {center, piece.size, transform.rotation};
        const float share = std::abs(piece.size.x * piece.size.y * piece.size.z) / volume;
        fragment.collider.massKg = std::clamp(totalMass * share, .01f, 100000.f);
        if (source.material) {
            fragment.collider.friction = source.material->friction;
            fragment.collider.restitution = source.material->restitution;
        }
        // Outward from the break origin, randomized by spread, nudged along the bullet.
        const auto outward = normalized(sub(center, origin), {0, 1, 0});
        const auto randomDirection =
            normalized({random(-1, 1), random(-.2f, 1), random(-1, 1)}, {0, 1, 0});
        const auto direction = normalized(
            add(scaled(outward, 1 - preset.spread), scaled(randomDirection, preset.spread)),
            outward);
        auto velocity = add(inherited, scaled(direction, preset.breakImpulse * random(.6f, 1.2f)));
        velocity = add(velocity, scaled(push, preset.breakImpulse * .6f));
        velocity.y += preset.breakImpulse * .25f;
        const float spinRate = 2 + 8 * preset.spread;
        addFragment(world, std::move(fragment), source, velocity,
                    {random(-spinRate, spinRate), random(-spinRate, spinRate),
                     random(-spinRate, spinRate)});
        ++spawned;
    }
    if (source.links.dustEffect) {
        EffectSpawn spawn;
        spawn.effect = source.links.dustEffect;
        spawn.position = transform.position;
        spawn.volume = size;
        spawn.extent = std::max({size.x, size.y, size.z});
        spawn.decals = false;
        effects.push_back(spawn);
    }
    playBreak(source, transform.position);
    events.push_back(
        {source.entity.id, DestructionEvent::Kind::Destroyed, transform.position, spawned, 0});
}

void Destruction::collapseObject(physics::World &world, Source &source) {
    // Lost its support: the whole object falls as one Dynamic piece with its own mesh.
    source.collapsed = true;
    if (!source.hidden) {
        source.hidden = true;
        hiddenIds.push_back(source.entity.id);
    }
    (void)world.removeBody(source.entity.id);
    auto piece = source.entity;
    const auto size = absolute(piece.transform.scale);
    const float density = source.material ? source.material->density : 1000.f;
    piece.collider.massKg =
        std::clamp(size.x * size.y * size.z * density * source.preset->massScale, .01f, 100000.f);
    addFragment(world, std::move(piece), source, {random(-.3f, .3f), 0, random(-.3f, .3f)},
                {random(-1, 1), random(-1, 1), random(-1, 1)});
    events.push_back({source.entity.id, DestructionEvent::Kind::Collapsed,
                      source.entity.transform.position, 1, 0});
    pendingSupport.push_back(static_cast<std::size_t>(&source - sources.data()));
}

void Destruction::checkObjectSupport(physics::World &world, const Source &removed) {
    core::Vec3 removedMin, removedMax;
    worldBounds(removed.entity, removedMin, removedMax);
    const auto gone = [&](std::uint64_t id) {
        const auto *source = find(id);
        return source && (source->stage == DestructionStage::Destroyed || source->collapsed);
    };
    for (auto &source : sources) {
        if (&source == &removed || source.cells || source.collapsed ||
            source.stage == DestructionStage::Destroyed ||
            source.entity.collider.motion != scene::ColliderMotion::Static)
            continue;
        core::Vec3 min, max;
        worldBounds(source.entity, min, max);
        if (std::abs(min.y - removedMax.y) > supportContact ||
            !overlapXZ(min, max, removedMin, removedMax))
            continue; // it was not resting on the removed object
        const bool supported = std::any_of(statics.begin(), statics.end(), [&](const StaticBox &b) {
            return b.entity != source.entity.id && b.entity != removed.entity.id &&
                   !gone(b.entity) && std::abs(b.max.y - min.y) <= supportContact &&
                   overlapXZ(min, max, b.min, b.max);
        });
        if (!supported)
            collapseObject(world, source);
    }
}

void Destruction::spawnCellPiece(physics::World &world, Source &source, std::size_t cell) {
    const auto local = cellCenter(source, cell);
    const auto center = toWorld(source, local);
    const float density = source.material ? source.material->density : 1000.f;
    const auto &preset = *source.preset;
    const auto pieces =
        fractureBox(source.cellSize, std::max(2, preset.cellFragments), effectiveSplinter(preset),
                    static_cast<std::uint32_t>(cell * 2654435761u) ^ state);
    const auto origin = source.hasHit ? source.hitPoint : center;
    const auto push = normalized(source.hitDirection, {});
    const int count = preset.cellFragments <= 1 ? 1 : static_cast<int>(pieces.size());
    for (int i = 0; i < count; ++i) {
        const auto &piece =
            count == 1 ? FragmentBox{{}, source.cellSize} : pieces[static_cast<std::size_t>(i)];
        scene::Entity fragment = source.entity;
        fragment.mesh = true;
        fragment.meshAsset = "builtin:cube";
        const auto pieceCenter =
            add(center, rotate(source.entity.transform.rotation, piece.center));
        fragment.transform = {pieceCenter, scaled(piece.size, .96f),
                              source.entity.transform.rotation};
        if (source.stage == DestructionStage::Damaged)
            for (std::size_t c = 0; c < 3; ++c)
                fragment.tint[c] *= preset.damagedTint[c];
        const float volume = std::abs(piece.size.x * piece.size.y * piece.size.z);
        fragment.collider.massKg = std::clamp(volume * density * preset.massScale, .01f, 100000.f);
        if (source.material) {
            fragment.collider.friction = source.material->friction;
            fragment.collider.restitution = source.material->restitution;
        }
        const auto outward = normalized(sub(pieceCenter, origin), {0, 1, 0});
        const auto direction = normalized(
            add(scaled(outward, 1 - preset.spread),
                scaled(normalized({random(-1, 1), random(-.2f, 1), random(-1, 1)}, {0, 1, 0}),
                       preset.spread)),
            outward);
        auto velocity = scaled(direction, preset.breakImpulse * random(.6f, 1.2f));
        velocity = add(velocity, scaled(push, preset.breakImpulse * .5f));
        addFragment(world, std::move(fragment), source, velocity,
                    {random(-4, 4), random(-4, 4), random(-4, 4)});
    }
    if (source.links.dustEffect) {
        EffectSpawn spawn;
        spawn.effect = source.links.dustEffect;
        spawn.position = center;
        spawn.volume = source.cellSize;
        spawn.extent = std::max({source.cellSize.x, source.cellSize.y, source.cellSize.z});
        spawn.decals = false;
        effects.push_back(spawn);
    }
}

void Destruction::rebuildCells(physics::World &world, Source &source) {
    // Replace the source body (once) and every previous run with runs of live cells merged
    // along X, so a wall with a hole is a handful of static boxes rather than one per cell.
    if (!source.cellsActive) {
        (void)world.removeBody(source.entity.id);
        source.cellsActive = true;
        if (!source.hidden) {
            source.hidden = true;
            hiddenIds.push_back(source.entity.id);
        }
    }
    for (const auto id : source.cellBodies) {
        (void)world.removeBody(id);
        cellOwner.erase(id);
    }
    source.cellBodies.clear();
    source.cellsDirty = false;
    const int nx = source.grid[0], ny = source.grid[1], nz = source.grid[2];
    const auto owner = static_cast<std::size_t>(&source - sources.data());
    for (int z = 0; z < nz; ++z)
        for (int y = 0; y < ny; ++y)
            for (int x = 0; x < nx;) {
                const auto cell = static_cast<std::size_t>(x + nx * (y + ny * z));
                if (!source.cellAlive[cell]) {
                    ++x;
                    continue;
                }
                int end = x;
                while (end + 1 < nx &&
                       source.cellAlive[static_cast<std::size_t>(end + 1 + nx * (y + ny * z))])
                    ++end;
                const auto first = cellCenter(source, cell);
                const auto last =
                    cellCenter(source, static_cast<std::size_t>(end + nx * (y + ny * z)));
                scene::Entity run = source.entity;
                run.id = destructionCellBaseId +
                         (nextCellBody++ % (destructionIdEnd - destructionCellBaseId));
                run.name = "cells";
                run.mesh = true;
                run.meshAsset = "builtin:cube";
                run.gameObject.reset();
                run.destructible.reset();
                run.explosive.reset();
                run.target = 0;
                run.collider.target = 0;
                run.collider.motion = scene::ColliderMotion::Static;
                run.collider.shape = scene::ColliderShape::Box;
                run.transform = {toWorld(source, scaled(add(first, last), .5f)),
                                 {source.cellSize.x * static_cast<float>(end - x + 1),
                                  source.cellSize.y, source.cellSize.z},
                                 source.entity.transform.rotation};
                if (world.addBody(run)) {
                    source.cellBodies.push_back(run.id);
                    cellOwner[run.id] = owner;
                }
                x = end + 1;
            }
}

void Destruction::detonate(physics::World &world, Source &source) {
    source.exploded = true;
    const auto &explosive = *source.explosive;
    const auto center = source.entity.transform.position;
    // Radial damage first (chain reactions set other explosives' timers), then impulses.
    (void)applyRadialDamage(center, explosive.radius, explosive.damage, DamageType::Explosive,
                            explosive.falloff);
    const auto pushBody = [&](std::uint64_t id, core::Vec3 position, float massCap) {
        const auto offset = sub(position, center);
        const float distance = length(offset);
        if (distance >= explosive.radius)
            return;
        const float strength =
            explosive.impulse * std::pow(1 - distance / explosive.radius, explosive.falloff);
        auto direction = normalized(offset, {0, 1, 0});
        direction.y += .35f; // blasts lift what they push
        auto impulse = scaled(normalized(direction, {0, 1, 0}), strength);
        if (massCap > 0) {
            const float limit = massCap * 18; // keep light debris below ~18 m/s
            if (length(impulse) > limit)
                impulse = scaled(normalized(impulse, {0, 1, 0}), limit);
        }
        (void)world.applyImpulse(id, position, impulse);
    };
    for (const auto &hit : world.overlapSphere(center, explosive.radius))
        if (const auto position = world.bodyPosition(hit.entity))
            pushBody(hit.entity, *position, 0);
    for (const auto &fragment : fragments)
        if (const auto pose = world.bodyTransform(fragment.entity.id))
            pushBody(fragment.entity.id, pose->position, fragment.entity.collider.massKg);
    if (const auto effect = content->effectHandle(explosive.effect)) {
        EffectSpawn spawn;
        spawn.effect = effect;
        spawn.position = center;
        spawn.volume = {explosive.radius * .3f, explosive.radius * .2f, explosive.radius * .3f};
        spawn.extent = explosive.radius / 3;
        spawn.decals = false;
        effects.push_back(spawn);
    }
    if (const auto cue = content->cueHandle(explosive.sound))
        sounds.push_back({cue, center, 1, 1});
    explosions.push_back({source.entity.id, center, explosive.radius, explosive.shake});
    events.push_back({source.entity.id, DestructionEvent::Kind::Exploded, center, 0, 0});
}

void Destruction::step(physics::World &world, float seconds) {
    if (!std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("destruction needs a finite non-negative step");
    elapsed += seconds;
    const auto impacts = world.takeContactImpacts();
    if (elapsed > impactGraceSeconds)
        for (const auto &impact : impacts) {
            auto *source = find(impact.entity);
            if (!source || source->stage == DestructionStage::Destroyed || source->pending ||
                source->cells || source->preset->mode != DestructionMode::Fracture ||
                source->preset->impulseThreshold <= 0 ||
                impact.impulse * multiplier(*source, DamageType::Impact) <
                    source->preset->impulseThreshold)
                continue;
            // Chaos-like strain: one impact past the threshold breaks the object outright.
            source->pending = true;
            source->hitPoint = impact.point;
            source->hitDirection = {};
            source->hasHit = true;
        }
    // Explosive fuses.
    for (auto &source : sources)
        if (source.explosive && !source.exploded && source.explodeTimer >= 0) {
            source.explodeTimer -= seconds;
            if (source.explodeTimer <= 0)
                detonate(world, source);
        }
    for (auto &source : sources)
        if (source.pending && source.stage != DestructionStage::Destroyed)
            fracture(world, source);
    // Structural collapse timers for unsupported cells.
    for (auto &source : sources) {
        if (!source.cells)
            continue;
        int fell = 0;
        for (std::size_t cell = 0; cell < source.cellAlive.size(); ++cell) {
            if (!source.cellAlive[cell] || source.collapseTimer[cell] < 0)
                continue;
            source.collapseTimer[cell] -= seconds;
            if (source.collapseTimer[cell] <= 0) {
                removeCell(source, cell, true);
                ++fell;
            }
        }
        if (fell > 0) {
            events.push_back({source.entity.id, DestructionEvent::Kind::Collapsed,
                              source.entity.transform.position, 0, fell});
            playBreak(source, source.entity.transform.position);
            if (std::none_of(source.cellAlive.begin(), source.cellAlive.end(),
                             [](std::uint8_t alive) { return alive != 0; })) {
                destroy(source);
                events.push_back({source.entity.id, DestructionEvent::Kind::Destroyed,
                                  source.entity.transform.position, 0, 0});
            }
        }
    }
    // Physics pieces for removed cells, then the merged cell bodies.
    const auto queued = std::move(pieceQueue);
    pieceQueue.clear();
    for (const auto &request : queued) {
        auto &source = sources[request.source];
        if (request.collapse) {
            // A whole unsupported cell drops as one block.
            scene::Entity block = source.entity;
            block.mesh = true;
            block.meshAsset = "builtin:cube";
            block.transform = {toWorld(source, cellCenter(source, request.cell)),
                               scaled(source.cellSize, .98f), source.entity.transform.rotation};
            if (source.stage == DestructionStage::Damaged)
                for (std::size_t c = 0; c < 3; ++c)
                    block.tint[c] *= source.preset->damagedTint[c];
            const float density = source.material ? source.material->density : 1000.f;
            block.collider.massKg =
                std::clamp(source.cellSize.x * source.cellSize.y * source.cellSize.z * density *
                               source.preset->massScale,
                           .01f, 100000.f);
            addFragment(world, std::move(block), source,
                        {random(-.2f, .2f), random(-.5f, 0), random(-.2f, .2f)},
                        {random(-1.5f, 1.5f), random(-1.5f, 1.5f), random(-1.5f, 1.5f)});
        } else
            spawnCellPiece(world, source, request.cell);
    }
    for (auto &source : sources)
        if (source.cells && source.cellsDirty)
            rebuildCells(world, source);
    // Objects that rested on something destroyed or collapsed this step.
    while (!pendingSupport.empty()) {
        const auto removed = pendingSupport.back();
        pendingSupport.pop_back();
        checkObjectSupport(world, sources[removed]);
    }
    // Debris aging and expiry.
    for (auto &fragment : fragments)
        fragment.age += seconds;
    for (auto fragment = fragments.begin(); fragment != fragments.end();) {
        if (fragment->age >= fragment->lifetime) {
            (void)world.removeBody(fragment->entity.id);
            fragment = fragments.erase(fragment);
        } else
            ++fragment;
    }
}

const std::vector<std::uint64_t> &Destruction::hidden() const {
    return hiddenIds;
}

const std::vector<std::uint64_t> &Destruction::broken() const {
    return brokenIds;
}

std::vector<DestructionEvent> Destruction::takeEvents() {
    auto taken = std::move(events);
    events.clear();
    return taken;
}

std::vector<SoundRequest> Destruction::takeSounds() {
    auto taken = std::move(sounds);
    sounds.clear();
    return taken;
}

std::vector<EffectSpawn> Destruction::takeEffects() {
    auto taken = std::move(effects);
    effects.clear();
    return taken;
}

std::vector<ExplosionEvent> Destruction::takeExplosions() {
    auto taken = std::move(explosions);
    explosions.clear();
    return taken;
}

const std::vector<scene::Entity> &Destruction::entities(const physics::World &world) {
    output.clear();
    const auto renderOnly = [](scene::Entity &entity) {
        entity.collider.shape = scene::ColliderShape::None;
        entity.collider.collisionEnabled = false;
        entity.collider.queryEnabled = false;
    };
    for (const auto &source : sources) {
        if (!source.hidden || source.collapsed || source.stage == DestructionStage::Destroyed)
            continue;
        const bool damaged = source.stage == DestructionStage::Damaged;
        if (source.cells) {
            // Live cell runs (static; their bodies mirror these boxes after each rebuild).
            const int nx = source.grid[0], ny = source.grid[1], nz = source.grid[2];
            std::size_t run = 0;
            for (int z = 0; z < nz; ++z)
                for (int y = 0; y < ny; ++y)
                    for (int x = 0; x < nx;) {
                        const auto cell = static_cast<std::size_t>(x + nx * (y + ny * z));
                        if (!source.cellAlive[cell]) {
                            ++x;
                            continue;
                        }
                        int end = x;
                        while (
                            end + 1 < nx &&
                            source.cellAlive[static_cast<std::size_t>(end + 1 + nx * (y + ny * z))])
                            ++end;
                        scene::Entity entity = source.entity;
                        entity.id = run < source.cellBodies.size() ? source.cellBodies[run]
                                                                   : source.entity.id;
                        ++run;
                        entity.meshAsset = "builtin:cube";
                        entity.gameObject.reset();
                        const auto first = cellCenter(source, cell);
                        const auto last =
                            cellCenter(source, static_cast<std::size_t>(end + nx * (y + ny * z)));
                        entity.transform = {toWorld(source, scaled(add(first, last), .5f)),
                                            {source.cellSize.x * static_cast<float>(end - x + 1),
                                             source.cellSize.y, source.cellSize.z},
                                            source.entity.transform.rotation};
                        if (damaged)
                            for (std::size_t c = 0; c < 3; ++c)
                                entity.tint[c] *= source.preset->damagedTint[c];
                        renderOnly(entity);
                        output.push_back(std::move(entity));
                        x = end + 1;
                    }
            continue;
        }
        // Damaged stage: the authored entity is replaced by a darkened (or swapped) copy.
        scene::Entity entity = source.entity;
        if (const auto pose = world.bodyTransform(entity.id)) {
            entity.transform.position = pose->position;
            entity.transform.rotation = pose->rotation;
        }
        if (damaged) {
            for (std::size_t c = 0; c < 3; ++c)
                entity.tint[c] *= source.preset->damagedTint[c];
            if (!source.preset->damagedMesh.empty())
                entity.meshAsset = source.preset->damagedMesh;
        }
        renderOnly(entity);
        output.push_back(std::move(entity));
    }
    for (const auto &fragment : fragments) {
        auto entity = fragment.entity;
        if (const auto pose = world.bodyTransform(entity.id)) {
            entity.transform.position = pose->position;
            entity.transform.rotation = pose->rotation;
        }
        const float remaining = fragment.lifetime - fragment.age;
        if (fragment.fade > 0 && remaining < fragment.fade) {
            const float t = std::clamp(remaining / fragment.fade, 0.f, 1.f);
            entity.transform.scale = scaled(entity.transform.scale, t * t * (3 - 2 * t));
        }
        renderOnly(entity);
        output.push_back(std::move(entity));
    }
    return output;
}

float Destruction::health(std::uint64_t entity) const {
    const auto *source = find(entity);
    return source ? std::max(0.f, source->health) : -1.f;
}

std::optional<DestructionStage> Destruction::stage(std::uint64_t entity) const {
    const auto *source = find(entity);
    if (!source)
        return std::nullopt;
    return source->stage;
}

std::size_t Destruction::liveFragments() const {
    return fragments.size();
}

std::vector<std::uint64_t> Destruction::fragmentIds() const {
    std::vector<std::uint64_t> ids;
    ids.reserve(fragments.size());
    for (const auto &fragment : fragments)
        ids.push_back(fragment.entity.id);
    return ids;
}

std::size_t Destruction::cellCount(std::uint64_t entity) const {
    const auto *source = find(entity);
    return source && source->cells ? source->cellAlive.size() : 0;
}

std::size_t Destruction::aliveCells(std::uint64_t entity) const {
    const auto *source = find(entity);
    if (!source || !source->cells)
        return 0;
    return static_cast<std::size_t>(
        std::count(source->cellAlive.begin(), source->cellAlive.end(), std::uint8_t{1}));
}

std::size_t Destruction::pendingCollapse(std::uint64_t entity) const {
    const auto *source = find(entity);
    if (!source || !source->cells)
        return 0;
    std::size_t count = 0;
    for (std::size_t cell = 0; cell < source->cellAlive.size(); ++cell)
        if (source->cellAlive[cell] && source->collapseTimer[cell] >= 0)
            ++count;
    return count;
}

std::optional<bool> Destruction::cellAlive(std::uint64_t entity, int x, int y, int z) const {
    const auto *source = find(entity);
    if (!source || !source->cells || x < 0 || y < 0 || z < 0 || x >= source->grid[0] ||
        y >= source->grid[1] || z >= source->grid[2])
        return std::nullopt;
    return source->cellAlive[static_cast<std::size_t>(x + source->grid[0] *
                                                              (y + source->grid[1] * z))] != 0;
}

std::array<int, 3> Destruction::cellGrid(std::uint64_t entity) const {
    const auto *source = find(entity);
    return source && source->cells ? source->grid : std::array<int, 3>{0, 0, 0};
}

} // namespace fps::gameplay
