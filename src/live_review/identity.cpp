#include "identity.h"

#include <chrono>
#include <cstdio>
#include <random>

namespace ergo::live_review::detail {

std::string random_uuid_v4() {
    std::random_device device;
    std::uint8_t bytes[16];
    for (std::size_t i = 0; i < sizeof(bytes); i += 4) {
        const std::uint32_t v = device();
        bytes[i]     = static_cast<std::uint8_t>(v);
        bytes[i + 1] = static_cast<std::uint8_t>(v >> 8);
        bytes[i + 2] = static_cast<std::uint8_t>(v >> 16);
        bytes[i + 3] = static_cast<std::uint8_t>(v >> 24);
    }
    bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0F) | 0x40);  // version 4
    bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3F) | 0x80);  // RFC 4122 variant
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(36);
    for (std::size_t i = 0; i < sizeof(bytes); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out.push_back('-');
        out.push_back(kHex[bytes[i] >> 4]);
        out.push_back(kHex[bytes[i] & 0x0F]);
    }
    return out;
}

std::string format_iso8601_utc(std::int64_t unix_ms) {
    std::int64_t secs = unix_ms / 1000;
    std::int64_t ms   = unix_ms % 1000;
    if (ms < 0) {
        ms += 1000;
        secs -= 1;
    }
    std::int64_t days = secs / 86400;
    std::int64_t sod  = secs % 86400;
    if (sod < 0) {
        sod += 86400;
        days -= 1;
    }
    // Civil date from days since 1970-01-01 (H. Hinnant's algorithm).
    const std::int64_t z   = days + 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const std::int64_t doe = z - era * 146097;
    const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const std::int64_t mp  = (5 * doy + 2) / 153;
    const std::int64_t d   = doy - (153 * mp + 2) / 5 + 1;
    const std::int64_t m   = mp < 10 ? mp + 3 : mp - 9;
    const std::int64_t y   = yoe + era * 400 + (m <= 2 ? 1 : 0);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%04lld-%02lld-%02lldT%02lld:%02lld:%02lld.%03lldZ",
                  static_cast<long long>(y), static_cast<long long>(m), static_cast<long long>(d),
                  static_cast<long long>(sod / 3600), static_cast<long long>((sod / 60) % 60),
                  static_cast<long long>(sod % 60), static_cast<long long>(ms));
    return std::string(buf);
}

std::string now_iso8601_utc() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return format_iso8601_utc(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

} // namespace ergo::live_review::detail
