#include <cstdio>
#include <vector>
#include <png.h>

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&image, argv[1])) return 1;
    if (image.width != 512 || image.height != 256) { png_image_free(&image); return 1; }
    image.format = PNG_FORMAT_RGBA;
    std::vector<unsigned char> pixels(PNG_IMAGE_SIZE(image));
    if (!png_image_finish_read(&image, nullptr, pixels.data(), 0, nullptr)) {
        png_image_free(&image); return 1;
    }
    for (std::size_t i = 0; i < pixels.size(); i += 4)
        for (unsigned c = 0; c < 3; ++c)
            pixels[i + c] = static_cast<unsigned char>((pixels[i + c] * pixels[i + 3] + 127) / 255);
    const bool ok = png_image_write_to_file(&image, argv[2], 0, pixels.data(), 0, nullptr) != 0;
    png_image_free(&image);
    return ok ? 0 : 1;
}
