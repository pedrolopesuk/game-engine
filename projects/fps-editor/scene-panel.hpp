#pragma once

#include "engine/scene/scene.hpp"

#include <imgui.h>

#include <cstdint>

namespace fps::editor {

// Right-clicking a row selects it and, when `contextEntity` is set, reports the entity so the
// caller can open the shared actor context menu.
float drawOutliner(const scene::Scene &scene, std::uint64_t parent, std::uint64_t &selected,
                   const ImGuiTextFilter &filter, float guideX = -1,
                   std::uint64_t *contextEntity = nullptr);

} // namespace fps::editor
