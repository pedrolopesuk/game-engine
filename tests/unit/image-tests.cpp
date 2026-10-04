#include "engine/resources/image.hpp"

#include <chrono>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Function> void rejects(Function function, const char *expected) {
    try {
        function();
    } catch (const std::runtime_error &error) {
        require(std::string(error.what()).find(expected) != std::string::npos,
                "asset rejection did not identify the cause");
        return;
    }
    throw std::runtime_error("invalid asset accepted");
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-image-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        require(std::filesystem::create_directory(path), "test directory must be newly created");
    }
    ~TemporaryRoot() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

void write(const std::filesystem::path &path, const std::vector<char> &bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    require(static_cast<bool>(file), "fixture write failed");
}

void putLittle(std::vector<char> &bytes, std::size_t offset, std::uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i) {
        bytes[offset + i] = static_cast<char>((value >> (i * 8)) & 255u);
    }
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_image_tests <built-assets-root>");
        using fps::resources::loadBitmap;
        const std::filesystem::path root(argv[1]);
        const auto image = loadBitmap(root, "checker.bmp");
        require(image.width == 32 && image.height == 32 && image.pixels.size() == 4096,
                "original bitmap dimensions/RGBA byte count are incorrect");
        require(image.pixels[0] == 255 && image.pixels[1] == 255 && image.pixels[2] == 255 &&
                    image.pixels[3] == 255 && image.pixels[8 * 4] == 160 &&
                    image.pixels[8 * 32 * 4] == 160 && image.pixels[31 * 32 * 4] == 160,
                "checker import must preserve top-down RGBA color/opaque alpha");
        const auto again = loadBitmap(root, "checker.bmp");
        require(again.pixels == image.pixels, "repeat import must preserve pixels");
        rejects([&] { loadBitmap(root, "missing.bmp"); }, "missing asset");
        rejects([&] { loadBitmap(root, "../outside.bmp"); }, "outside project root");
        rejects([&] { loadBitmap(root, std::filesystem::absolute(root / "checker.bmp")); },
                "relative path");
        rejects([&] { loadBitmap(root, ""); }, "relative path");
        TemporaryRoot temporary;
        // An odd-width, asymmetric top-down BMP verifies row padding and RGB order,
        // independently of the grayscale sandbox checker and its build generator.
        std::vector<char> rgb(78, 0);
        rgb[0] = 'B';
        rgb[1] = 'M';
        putLittle(rgb, 2, 78);
        putLittle(rgb, 10, 54);
        putLittle(rgb, 14, 40);
        putLittle(rgb, 18, 3);
        putLittle(rgb, 22, 0xfffffffeu);
        rgb[26] = 1;
        rgb[28] = 24;
        putLittle(rgb, 34, 24);
        rgb[56] = static_cast<char>(255); // first row starts red (BGR)
        rgb[58] = static_cast<char>(255); // next pixel green
        rgb[66] = static_cast<char>(255); // second row starts blue
        write(temporary.path / "rgb.bmp", rgb);
        const auto imported = loadBitmap(temporary.path, "rgb.bmp");
        require(imported.width == 3 && imported.height == 2 && imported.pixels.size() == 24 &&
                    imported.pixels[0] == 255 && imported.pixels[1] == 0 &&
                    imported.pixels[2] == 0 && imported.pixels[3] == 255 &&
                    imported.pixels[5] == 255 && imported.pixels[12] == 0 &&
                    imported.pixels[14] == 255,
                "odd-width/top-down BMP must preserve row stride, RGB order and alpha");
        std::ifstream source(root / "checker.bmp", std::ios::binary);
        std::vector<char> valid{std::istreambuf_iterator<char>(source),
                                std::istreambuf_iterator<char>()};
        require(valid.size() > 54, "fixture source is missing");
        auto corrupt = valid;
        corrupt[0] = '!';
        write(temporary.path / "bad.bmp", corrupt);
        rejects([&] { loadBitmap(temporary.path, "bad.bmp"); }, "unsupported BMP");
        corrupt = valid;
        corrupt[18] = corrupt[19] = corrupt[20] = 127;
        write(temporary.path / "huge-dimensions.bmp", corrupt);
        rejects([&] { loadBitmap(temporary.path, "huge-dimensions.bmp"); }, "dimensions");
        corrupt = valid;
        corrupt[30] = 1;
        write(temporary.path / "compressed.bmp", corrupt);
        rejects([&] { loadBitmap(temporary.path, "compressed.bmp"); }, "unsupported BMP");
        valid.resize(54);
        write(temporary.path / "truncated.bmp", valid);
        rejects([&] { loadBitmap(temporary.path, "truncated.bmp"); }, "truncated BMP");
        {
            std::ofstream large(temporary.path / "oversized.bmp", std::ios::binary);
            large.seekp(16 * 1024 * 1024);
            large.put('x');
        }
        rejects([&] { loadBitmap(temporary.path, "oversized.bmp"); }, "file size");
        require(loadBitmap(root, "checker.bmp").pixels == image.pixels,
                "failed imports must not poison later valid imports");
        std::cout << "BMP pixels/orientation, path confinement, bounds and failure/recovery checks "
                     "passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
