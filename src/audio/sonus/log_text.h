#pragma once
/// Text of Sonus' log records (snd_callbacks::on_log) for ergo_audio's log lines.
///
/// A record is a static printf-style format over two raw 64-bit values. The
/// format is never handed to printf: each conversion is written with a fixed
/// format of its own, the way Sonus' own log formatter reads the same values
/// (d i: signed, u o x X: unsigned, c: low byte, p and s: address, the rest: the
/// bits of a double). Flags, width, precision and length are skipped.
#include <cstddef>
#include <cstdint>

namespace ergo::audio::sonus_detail {

/// Writes the NUL-terminated text into out[0..n) and returns its length
/// (cut at n - 1). A missing argument prints "<?>", an unknown conversion
/// and a dangling '%' are kept as written, a null format prints "(null format)".
std::size_t format_log_record(const char* format, std::uint64_t arg0, std::uint64_t arg1, char* out,
                              std::size_t n);

} // namespace ergo::audio::sonus_detail
