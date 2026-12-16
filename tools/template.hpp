// @tag: CORE // TEMPLATE
// @title: tpl::render
// @desc: UTF-8-aware, zero-regex C++23 token template renderer and file I/O helpers.
#pragma once

#include <string>
#include <string_view>
#include <span>
#include <utility>
#include <fstream>
#include <limits>
#include <unordered_map>
#include <system_error>
#include <cstdint>
#include <cstddef>

namespace tpl {

using Token = std::pair<std::string_view, std::string_view>;

enum class Error {
    none,
    open_failed,
    read_failed,
    write_failed,
    invalid_utf8
};

struct Result {
    std::string content;
    Error error = Error::none;

    [[nodiscard]]
    explicit operator bool() const noexcept {
        return error == Error::none;
    }
};

// ------------------------------------------------------------
// UTF-8 validation
// ------------------------------------------------------------

/// Validates UTF-8 without allocating memory.
[[nodiscard]]
inline bool valid_utf8(std::string_view s) noexcept {
    const auto* p =
        reinterpret_cast<const unsigned char*>(s.data());

    const std::size_t n = s.size();

    std::size_t i = 0;

    while (i < n) {
        const unsigned char c = p[i];

        if (c <= 0x7F) {
            ++i;
            continue;
        }

        std::uint32_t cp = 0;
        std::size_t count = 0;

        if (c >= 0xC2 && c <= 0xDF) {
            cp = c & 0x1F;
            count = 1;
        }
        else if (c >= 0xE0 && c <= 0xEF) {
            cp = c & 0x0F;
            count = 2;
        }
        else if (c >= 0xF0 && c <= 0xF4) {
            cp = c & 0x07;
            count = 3;
        }
        else {
            return false;
        }

        if (count > n - i - 1)
            return false;

        for (std::size_t j = 1; j <= count; ++j) {
            const unsigned char next = p[i + j];

            if ((next & 0xC0) != 0x80)
                return false;

            cp = (cp << 6) | (next & 0x3F);
        }

        // Reject overlong sequences, surrogates and
        // Unicode code points outside U+10FFFF.
        if ((count == 1 && cp < 0x80) ||
            (count == 2 && cp < 0x800) ||
            (count == 3 && cp < 0x10000) ||
            (cp >= 0xD800 && cp <= 0xDFFF) ||
            cp > 0x10FFFF) {
            return false;
        }

        i += count + 1;
    }

    return true;
}

// ------------------------------------------------------------
// UTF-8 BOM handling
// ------------------------------------------------------------

[[nodiscard]]
inline std::string_view strip_bom(std::string_view s) noexcept {
    constexpr std::string_view bom = "\xEF\xBB\xBF";

    if (s.starts_with(bom))
        return s.substr(bom.size());

    return s;
}

// ------------------------------------------------------------
// Token renderer
// ------------------------------------------------------------

/// Replaces {{KEY}} placeholders in one pass.
/// Unknown and malformed placeholders remain unchanged.
inline std::string render(
    std::string_view tmpl,
    std::span<const Token> tokens
) {
    std::unordered_map<std::string_view, std::string_view> lookup;
    lookup.reserve(tokens.size());

    for (const auto& [key, value] : tokens)
        lookup.try_emplace(key, value);

    std::string out;
    out.reserve(tmpl.size() + 256);

    std::size_t pos = 0;

    while (pos < tmpl.size()) {
        const auto open = tmpl.find("{{", pos);

        if (open == std::string_view::npos) {
            out.append(tmpl.substr(pos));
            break;
        }

        out.append(tmpl.substr(pos, open - pos));

        const auto close = tmpl.find("}}", open + 2);

        if (close == std::string_view::npos) {
            out.append(tmpl.substr(open));
            break;
        }

        const auto key =
            tmpl.substr(open + 2, close - open - 2);

        if (const auto it = lookup.find(key);
            it != lookup.end()) {
            out.append(it->second);
        }
        else {
            out.append(tmpl.substr(open, close + 2 - open));
        }

        pos = close + 2;
    }

    return out;
}

// ------------------------------------------------------------
// File loading
// ------------------------------------------------------------

/// Loads a file in binary mode.
/// Optionally strips UTF-8 BOM and validates UTF-8.
inline Result load_file_ex(
    std::string_view path,
    bool validate = true,
    bool remove_bom = true
) {
    Result result;

    std::ifstream in(
        std::string(path),
        std::ios::binary
    );

    if (!in) {
        result.error = Error::open_failed;
        return result;
    }

    in.seekg(0, std::ios::end);

    const auto size = in.tellg();

    if (size < 0) {
        result.error = Error::read_failed;
        return result;
    }

    if (static_cast<std::uintmax_t>(size) >
        static_cast<std::uintmax_t>(
            std::numeric_limits<std::size_t>::max())) {
        result.error = Error::read_failed;
        return result;
    }

    result.content.resize(static_cast<std::size_t>(size));

    in.seekg(0, std::ios::beg);

    if (!result.content.empty()) {
        in.read(
            result.content.data(),
            static_cast<std::streamsize>(result.content.size())
        );

        if (!in || static_cast<std::size_t>(in.gcount())
                      != result.content.size()) {
            result.content.clear();
            result.error = Error::read_failed;
            return result;
        }
    }

    if (remove_bom)
        result.content = std::string(strip_bom(result.content));

    if (validate && !valid_utf8(result.content)) {
        result.content.clear();
        result.error = Error::invalid_utf8;
    }

    return result;
}

/// Convenience API compatible with the original implementation.
inline std::string load_file(std::string_view path) {
    auto result = load_file_ex(path, false, false);

    if (!result)
        return {};

    return std::move(result.content);
}

// ------------------------------------------------------------
// File saving
// ------------------------------------------------------------

/// Writes bytes verbatim. UTF-8 validation is optional.
inline bool save_file(
    std::string_view path,
    std::string_view content,
    bool validate = false
) {
    if (validate && !valid_utf8(content))
        return false;

    std::ofstream out(
        std::string(path),
        std::ios::binary | std::ios::trunc
    );

    if (!out)
        return false;

    if (!content.empty()) {
        out.write(
            content.data(),
            static_cast<std::streamsize>(content.size())
        );
    }

    return out.good();
}

} // namespace tpl
