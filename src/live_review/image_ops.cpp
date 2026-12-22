#include "image_ops.h"

#include <algorithm>
#include <cstring>

namespace ergo::live_review::detail {

bool image_valid(const Image& image) {
    if (image.width <= 0 || image.height <= 0) return false;
    const std::size_t expected = static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4u;
    return image.rgba.size() == expected;
}

Image to_top_down(Image image) {
    if (!image.bottom_up || !image_valid(image)) {
        image.bottom_up = false;
        return image;
    }
    const std::size_t row = static_cast<std::size_t>(image.width) * 4u;
    Bytes flipped(image.rgba.size());
    for (int y = 0; y < image.height; ++y) {
        const std::size_t src = static_cast<std::size_t>(image.height - 1 - y) * row;
        std::memcpy(flipped.data() + static_cast<std::size_t>(y) * row, image.rgba.data() + src, row);
    }
    image.rgba      = std::move(flipped);
    image.bottom_up = false;
    return image;
}

Image downscale_to_long_side(const Image& image, int long_side) {
    const int longest = std::max(image.width, image.height);
    if (!image_valid(image) || long_side <= 0 || longest <= long_side) return image;
    const double scale = static_cast<double>(long_side) / longest;
    Image out;
    out.width  = std::max(1, static_cast<int>(image.width * scale + 0.5));
    out.height = std::max(1, static_cast<int>(image.height * scale + 0.5));
    out.rgba.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4u);
    for (int y = 0; y < out.height; ++y) {
        const int y0 = static_cast<int>(static_cast<long long>(y) * image.height / out.height);
        const int y1 = std::max(y0 + 1, static_cast<int>(static_cast<long long>(y + 1) * image.height / out.height));
        for (int x = 0; x < out.width; ++x) {
            const int x0 = static_cast<int>(static_cast<long long>(x) * image.width / out.width);
            const int x1 = std::max(x0 + 1, static_cast<int>(static_cast<long long>(x + 1) * image.width / out.width));
            unsigned sum[4] = {0, 0, 0, 0};
            unsigned count  = 0;
            for (int sy = y0; sy < y1 && sy < image.height; ++sy) {
                const std::uint8_t* p = image.rgba.data() + (static_cast<std::size_t>(sy) * image.width + x0) * 4u;
                for (int sx = x0; sx < x1 && sx < image.width; ++sx, p += 4) {
                    sum[0] += p[0];
                    sum[1] += p[1];
                    sum[2] += p[2];
                    sum[3] += p[3];
                    ++count;
                }
            }
            std::uint8_t* d = out.rgba.data() + (static_cast<std::size_t>(y) * out.width + x) * 4u;
            for (int c = 0; c < 4; ++c) d[c] = static_cast<std::uint8_t>(count ? (sum[c] + count / 2) / count : 0);
        }
    }
    return out;
}

std::string sniff_content_type(const Bytes& data) {
    if (data.size() >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) return "image/jpeg";
    static const std::uint8_t kPng[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (data.size() >= 8 && std::memcmp(data.data(), kPng, 8) == 0) return "image/png";
    if (data.size() >= 12 && std::memcmp(data.data(), "RIFF", 4) == 0 && std::memcmp(data.data() + 8, "WEBP", 4) == 0) {
        return "image/webp";
    }
    return {};
}

} // namespace ergo::live_review::detail
