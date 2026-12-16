
#include <cassert>
#include <array>
#include "tpl.hpp"

int main() {
    using namespace tpl;

    // UTF-8 validation
    assert(valid_utf8("Überprüfung"));
    assert(valid_utf8("技術文書"));
    assert(valid_utf8("∞ → √"));

    // Invalid UTF-8
    assert(!valid_utf8("\xC0\xAF"));
    assert(!valid_utf8("\xED\xA0\x80"));
    assert(!valid_utf8("\xF4\x90\x80\x80"));

    // BOM
    assert(strip_bom("\xEF\xBB\xBFHello") == "Hello");

    // Rendering
    const std::array<Token, 2> tokens{{
        {"NAME", "Überprüfung"},
        {"VERSION", "2.3"}
    }};

    const auto output = render(
        "Dokument: {{NAME}}, Version {{VERSION}}",
        tokens
    );

    assert(output ==
        "Dokument: Überprüfung, Version 2.3");

    // Unknown token remains untouched
    assert(render("{{UNKNOWN}}", {}) == "{{UNKNOWN}}");

    // Malformed token remains untouched
    assert(render("{{BROKEN", {}) == "{{BROKEN");

    // Empty replacement
    const std::array<Token, 1> empty_token{{
        {"EMPTY", ""}
    }};

    assert(render("A{{EMPTY}}B", empty_token) == "AB");

    // Embedded NUL is preserved
    const std::string binary{"A\0B", 3};
    assert(render(binary, {}).size() == 3);
}
