#pragma once

#include "engine/scene/scene.hpp"

#include <imgui.h>

#include <cstdint>

namespace fps::editor {

float drawOutliner(const scene::Scene &scene, std::uint64_t parent, std::uint64_t &selected,
                   const ImGuiTextFilter &filter, float guideX = -1);

} // namespace fps::editor
