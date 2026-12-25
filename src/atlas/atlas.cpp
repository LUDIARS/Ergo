#include "atlas_detail.h"

#include <limits>
#include <new>
#include <stdexcept>

namespace ergo::atlas::detail {

Result failure(Error error, const std::string& message) {
    Result result;
    result.error = error;
    result.detail = message;
    return result;
}

} // namespace ergo::atlas::detail

namespace ergo::atlas {

Result build(const Input& input, const Options& options) {
    try {
        auto result = detail::validate(input, options);
        if (!result) return result;
        Output output;
        result = detail::pack_textures(input, options, output);
        if (!result) return result;
        result = detail::make_batches(input, output);
        if (!result) return result;
        Result success;
        success.output = std::move(output);
        return success;
    } catch (const std::bad_alloc&) {
        return detail::failure(Error::CapacityExceeded, "allocation failed");
    } catch (const std::length_error&) {
        return detail::failure(Error::CapacityExceeded, "allocation length exceeded");
    }
}

} // namespace ergo::atlas
