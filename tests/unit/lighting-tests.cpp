#include "engine/renderer/lighting.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

} // namespace

// Sun shadow fitting moved to the cascades (tests/unit/cascade-tests.cpp, ADR 0053); this test
// keeps the scene-bounds accumulation that sizes the casters' reach.
int main() {
    try {
        using namespace fps;
        std::optional<renderer::Bounds> accumulated;
        renderer::includeBox(accumulated, {1, 2, 3}, {2, 1, 4});
        renderer::includeBox(accumulated, {-4, 0, 1}, {1, 1, 1});
        require(accumulated && accumulated->minimum.x == -5 && accumulated->minimum.y == -1 &&
                    accumulated->minimum.z == -1 && accumulated->maximum.x == 3 &&
                    accumulated->maximum.y == 3 && accumulated->maximum.z == 7,
                "scene-bound accumulation must include every submitted box");

        bool rejected = false;
        try {
            renderer::includeBox(accumulated, {std::nanf(""), 0, 0}, {1, 1, 1});
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        require(rejected, "non-finite shadow bounds must be rejected");
        std::cout << "Scene bounds accumulation passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
