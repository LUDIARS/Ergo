#include "atlas_detail.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

namespace ergo::atlas::detail {
namespace {

struct Shelf {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t height = 0;
};

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<Pixel> pixels;
};

struct PendingPage {
    Page page;
    Shelf shelf;
    std::uint32_t used_width = 0;
    std::uint32_t used_height = 0;
};

bool same_texture(const Texture& a, const Texture& b) {
    return a.semantic == b.semantic && a.wrap_u == b.wrap_u && a.wrap_v == b.wrap_v &&
           a.width == b.width && a.height == b.height && a.pixels == b.pixels;
}

Image next_level(const Image& source, Semantic semantic) {
    Image result;
    result.width = (source.width + 1) / 2;
    result.height = (source.height + 1) / 2;
    result.pixels.resize(static_cast<std::size_t>(result.width) * result.height);
    for (std::uint32_t y = 0; y < result.height; ++y) {
        for (std::uint32_t x = 0; x < result.width; ++x) {
            Color sum{};
            unsigned count = 0;
            for (std::uint32_t dy = 0; dy < 2 && 2 * y + dy < source.height; ++dy) {
                for (std::uint32_t dx = 0; dx < 2 && 2 * x + dx < source.width; ++dx) {
                    const auto pixel = decode(source.pixels[(2 * y + dy) * source.width + 2 * x + dx], semantic);
                    for (std::size_t c = 0; c < sum.size(); ++c) sum[c] += pixel[c];
                    ++count;
                }
            }
            for (auto& component : sum) component /= static_cast<float>(count);
            result.pixels[static_cast<std::size_t>(y) * result.width + x] = encode(sum, semantic);
        }
    }
    return result;
}

// Deterministic first-fit shelf. All levels use independently padded rectangles.
bool place(Shelf& shelf, std::uint32_t width, std::uint32_t height, std::uint32_t edge,
           std::uint32_t& x, std::uint32_t& y) {
    auto trial = shelf;
    if (width > edge - trial.x) {
        trial.y += trial.height;
        trial.x = 0;
        trial.height = 0;
    }
    if (trial.y > edge || height > edge - trial.y) return false;
    x = trial.x;
    y = trial.y;
    trial.x += width;
    trial.height = std::max(trial.height, height);
    shelf = trial;
    return true;
}

void copy_padded(PendingPage& target, const Texture& source, const Image& image,
                 std::uint32_t x, std::uint32_t y, std::uint32_t pad) {
    const auto width = image.width + 2 * pad;
    const auto height = image.height + 2 * pad;
    for (std::uint32_t dy = 0; dy < height; ++dy) {
        const auto sy = wrap_index(static_cast<std::int64_t>(dy) - pad, image.height, source.wrap_v);
        for (std::uint32_t dx = 0; dx < width; ++dx) {
            const auto sx = wrap_index(static_cast<std::int64_t>(dx) - pad, image.width, source.wrap_u);
            target.page.pixels[static_cast<std::size_t>(dy + y) * target.page.width + dx + x] =
                image.pixels[static_cast<std::size_t>(sy) * image.width + sx];
        }
    }
    target.used_width = std::max(target.used_width, width + x);
    target.used_height = std::max(target.used_height, height + y);
}

Result pack_image(const Texture& texture, const Image& image, const Options& options,
                  std::vector<PendingPage>& pages, Tile& tile) {
    auto width = image.width + 2 * options.padding;
    auto height = image.height + 2 * options.padding;
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::size_t p = 0;
    for (; p < pages.size(); ++p) {
        if (pages[p].page.semantic == texture.semantic &&
            place(pages[p].shelf, width, height, options.max_page_edge, x, y)) break;
    }
    if (p == pages.size()) {
        const auto texels = static_cast<std::uint64_t>(options.max_page_edge) * options.max_page_edge;
        if (p >= options.max_pages || (p + 1) > options.max_page_texels / texels)
            return failure(Error::CapacityExceeded, "atlas page budget: " + texture.id);
        PendingPage page;
        page.page.semantic = texture.semantic;
        page.page.width = page.page.height = options.max_page_edge;
        page.page.pixels.resize(static_cast<std::size_t>(texels));
        pages.push_back(std::move(page));
        if (!place(pages.back().shelf, width, height, options.max_page_edge, x, y))
            return failure(Error::CapacityExceeded, "atlas tile: " + texture.id);
    }
    copy_padded(pages[p], texture, image, x, y, options.padding);
    tile = {static_cast<std::uint32_t>(p), x + options.padding, y + options.padding,
            image.width, image.height};
    return {};
}

void crop_pages(std::vector<PendingPage>& pending, Output& output) {
    for (auto& p : pending) {
        Page page;
        page.semantic = p.page.semantic;
        page.width = p.used_width;
        page.height = p.used_height;
        page.pixels.resize(static_cast<std::size_t>(page.width) * page.height);
        for (std::uint32_t y = 0; y < page.height; ++y) {
            const auto from = p.page.pixels.begin() + static_cast<std::ptrdiff_t>(y) * p.page.width;
            std::copy_n(from, page.width, page.pixels.begin() + static_cast<std::ptrdiff_t>(y) * page.width);
        }
        output.page_bytes += static_cast<std::uint64_t>(page.pixels.size()) * sizeof(Pixel);
        output.pages.push_back(std::move(page));
    }
}

} // namespace

Result pack_textures(const Input& input, const Options& options, Output& output) {
    std::vector<const Texture*> sorted;
    sorted.reserve(input.textures.size());
    for (const auto& texture : input.textures) sorted.push_back(&texture);
    std::sort(sorted.begin(), sorted.end(), [](const Texture* a, const Texture* b) {
        return a->id < b->id;
    });

    std::vector<PendingPage> pages;
    std::vector<std::pair<const Texture*, std::size_t>> unique;
    for (const auto* source : sorted) {
        Binding binding{source->id, source->semantic, source->wrap_u, source->wrap_v, {}};
        auto match = std::find_if(unique.begin(), unique.end(), [source](const auto& entry) {
            return same_texture(*entry.first, *source);
        });
        if (match != unique.end()) {
            binding.levels = output.bindings[match->second].levels;
        } else {
            Image image{source->width, source->height, source->pixels};
            for (;;) {
                Tile tile;
                const auto result = pack_image(*source, image, options, pages, tile);
                if (!result) return result;
                binding.levels.push_back(tile);
                if (image.width == 1 && image.height == 1) break;
                image = next_level(image, source->semantic);
            }
            unique.emplace_back(source, output.bindings.size());
        }
        output.bindings.push_back(std::move(binding));
    }
    output.unique_textures = unique.size();
    crop_pages(pages, output);
    return {};
}

} // namespace ergo::atlas::detail
