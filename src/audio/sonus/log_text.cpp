#include "log_text.h"

#include <cstdio>
#include <cstring>

namespace ergo::audio::sonus_detail {

namespace {

struct Out {
    char* p;
    std::size_t n;   // capacity including the NUL
    std::size_t len; // characters written so far

    void put(const char* s, std::size_t k) {
        for (std::size_t i = 0; i < k && len + 1 < n; ++i) p[len++] = s[i];
    }
    void put(const char* s) { put(s, std::strlen(s)); }
};

bool is_skipped(char c) { // flags, width, precision and length
    return std::strchr("-+ #0123456789.hlLqjzt", c) != nullptr;
}

// One conversion with a fixed format; buf is large enough for every integer,
// pointer and %g form.
void put_value(Out& o, char conv, std::uint64_t a) {
    char buf[64];
    int k = 0;
    switch (conv) {
    case 'd':
    case 'i': k = std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(a)); break;
    case 'u': k = std::snprintf(buf, sizeof buf, "%llu", static_cast<unsigned long long>(a)); break;
    case 'o': k = std::snprintf(buf, sizeof buf, "%llo", static_cast<unsigned long long>(a)); break;
    case 'x': k = std::snprintf(buf, sizeof buf, "%llx", static_cast<unsigned long long>(a)); break;
    case 'X': k = std::snprintf(buf, sizeof buf, "%llX", static_cast<unsigned long long>(a)); break;
    case 'c': buf[0] = static_cast<char>(static_cast<unsigned char>(a)); k = 1; break;
    case 'p':
    case 's': // a string argument is printed as its address, never read
        k = std::snprintf(buf, sizeof buf, "0x%llx", static_cast<unsigned long long>(a));
        break;
    default: { // floating point: the record carries the bits of a double
        double d = 0;
        std::memcpy(&d, &a, sizeof d);
        k = std::snprintf(buf, sizeof buf, "%g", d);
        break;
    }
    }
    if (k > 0) o.put(buf, static_cast<std::size_t>(k) < sizeof buf ? static_cast<std::size_t>(k) : sizeof buf - 1);
}

} // namespace

std::size_t format_log_record(const char* format, std::uint64_t arg0, std::uint64_t arg1, char* out,
                              std::size_t n) {
    if (out == nullptr || n == 0) return 0;
    Out o{out, n, 0};
    const char* f = format != nullptr ? format : "(null format)";
    const std::uint64_t args[2] = {arg0, arg1};
    unsigned used = 0;
    while (*f != '\0') {
        if (*f != '%') {
            o.put(f++, 1);
            continue;
        }
        const char* start = f++;
        if (*f == '%') {
            o.put("%");
            ++f;
            continue;
        }
        while (*f != '\0' && is_skipped(*f)) ++f;
        const char conv = *f;
        if (conv == '\0') { // dangling '%': kept as written
            o.put(start, static_cast<std::size_t>(f - start));
            break;
        }
        ++f;
        if (std::strchr("diuoxXcpsfFeEgGaA", conv) == nullptr) {
            o.put(start, static_cast<std::size_t>(f - start));
            continue;
        }
        if (used >= 2) {
            o.put("<?>");
            continue;
        }
        put_value(o, conv, args[used++]);
    }
    out[o.len] = '\0';
    return o.len;
}

} // namespace ergo::audio::sonus_detail
