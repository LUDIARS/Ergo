#pragma once
/// A small JSON text writer that keeps member order, so the same values always give the same bytes
/// (ergo_live_review internal).

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace ergo::live_review::detail {

class JsonWriter {
public:
    void begin_object();
    void end_object();
    void begin_array();
    void end_array();
    void key(std::string_view name);
    void string(std::string_view text);
    void integer(std::int64_t value);
    /// Rounded to `decimals` places, trailing zeros removed ("0" for non-finite values).
    void number(double value, int decimals = 6);
    void boolean(bool value);
    void null();
    /// Inserts already valid JSON text as one value.
    void raw(std::string_view json);

    const std::string& text() const { return out_; }
    std::string take() { return std::move(out_); }

private:
    void before_value();

    std::string out_;
    bool        need_comma_ = false;
};

/// `text` as a JSON string literal (quotes and escapes; control characters as \u00XX).
void append_quoted(std::string_view text, std::string& out);

} // namespace ergo::live_review::detail
