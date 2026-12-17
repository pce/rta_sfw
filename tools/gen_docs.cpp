#include "template.hpp"
#include <filesystem>
#include <vector>
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace fs = std::filesystem;

struct ApiItem {
    size_t line_num = 0;
    std::string doc_text;
    std::string signature;
};

static std::string html_escape(std::string_view sv) {
    std::string out;
    out.reserve(sv.size() + 32);
    for (char c : sv) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default:  out.push_back(c); break;
        }
    }
    return out;
}

static std::string_view trim_left(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    return sv;
}

static std::string slugify(std::string_view rel_path) {
    std::string s(rel_path);
    for (char& c : s) {
        if (c == '/' || c == '\\' || c == '.') c = '_';
    }
    return s + ".html";
}

// Parses /// comments + immediately following C++ declaration and builds full literate source view
static std::pair<std::vector<ApiItem>, std::string> parse_literate_header(const fs::path& hpp_path) {
    std::ifstream in(hpp_path);
    std::vector<ApiItem> items;
    std::string full_source_html;
    std::string line, pending_doc;
    size_t line_no = 0;

    while (std::getline(in, line)) {
        ++line_no;
        char ln_buf[32];
        std::snprintf(ln_buf, sizeof(ln_buf), "%04zu", line_no);

        full_source_html += "<span id=\"L" + std::to_string(line_no) + "\" class=\"src-line\">"
                            "<span class=\"ln\">" + std::string(ln_buf) + "</span>" +
                            html_escape(line) + "</span>\n";

        std::string_view sv = trim_left(line);
        if (sv.starts_with("///")) {
            sv.remove_prefix(3);
            if (!sv.empty() && sv.front() == ' ') sv.remove_prefix(1);
            if (!pending_doc.empty()) pending_doc += "\n";
            pending_doc += sv;
        } else if (!pending_doc.empty()) {
            if (sv.empty()) continue;
            // Capture declaration line (up to '{' or ';')
            std::string sig(sv);
            items.push_back(ApiItem{ line_no, std::move(pending_doc), std::move(sig) });
            pending_doc.clear();
        }
    }
    return { std::move(items), std::move(full_source_html) };
}

int main(int argc, char** argv) {
    fs::path root_dir = (argc > 1) ? argv[1] : ".";
    fs::path out_dir  = (argc > 2) ? argv[2] : "dist_web/docs";

    std::string page_tpl = tpl::load_file((root_dir / "web/docs/doc_page.template.html").string());
    std::string toc_tpl  = tpl::load_file((root_dir / "web/partials/toc.html").string());
    if (page_tpl.empty() || toc_tpl.empty()) {
        std::fprintf(stderr, "[gen_docs] Missing web/docs/doc_page.template.html or web/partials/toc.html\n");
        return 1;
    }

    fs::create_directories(out_dir);

    // 1. Collect docs/*.txt guides
    std::vector<fs::path> txt_files;
    if (fs::exists(root_dir / "docs")) {
        for (const auto& e : fs::directory_iterator(root_dir / "docs")) {
            if (e.is_regular_file() && e.path().extension() == ".txt") txt_files.push_back(e.path());
        }
    }
    std::sort(txt_files.begin(), txt_files.end());

    // 2. Collect src/**/*.hpp headers
    std::vector<fs::path> hpp_files;
    if (fs::exists(root_dir / "src")) {
        for (const auto& e : fs::recursive_directory_iterator(root_dir / "src")) {
            if (e.is_regular_file() && e.path().extension() == ".hpp") hpp_files.push_back(e.path());
        }
    }
    std::sort(hpp_files.begin(), hpp_files.end());

    // 3. Collect includes/rtacc/**/*.hpp headers (C++23 operators)
    std::vector<fs::path> rtacc_files;
    if (fs::exists(root_dir / "includes" / "rtacc")) {
        for (const auto& e : fs::recursive_directory_iterator(root_dir / "includes" / "rtacc")) {
            if (e.is_regular_file() && e.path().extension() == ".hpp") rtacc_files.push_back(e.path());
        }
    }
    std::sort(rtacc_files.begin(), rtacc_files.end());

    auto build_toc = [&](std::string_view active_href) {
        std::string guide_links, api_links;
        for (const auto& p : txt_files) {
            std::string stem = p.stem().string();
            std::string href = "guide_" + stem + ".html";
            std::string cls  = (href == active_href) ? "toc-link active" : "toc-link";
            guide_links += "<a class=\"" + cls + "\" href=\"" + href + "\">" + stem + ".txt</a>\n";
        }
        for (const auto& p : hpp_files) {
            std::string rel  = fs::relative(p, root_dir / "src").generic_string();
            std::string href = "api_" + slugify(rel);
            std::string cls  = (href == active_href) ? "toc-link active" : "toc-link";
            api_links += "<a class=\"" + cls + "\" href=\"" + href + "\">" + rel + "</a>\n";
        }
        tpl::Token t[] = { {"GUIDE_LINKS", guide_links}, {"API_LINKS", api_links} };
        return tpl::render(toc_tpl, t);
    };

    // 3. Render Guide Pages (docs/*.txt)
    for (const auto& p : txt_files) {
        std::string stem = p.stem().string();
        std::string href = "guide_" + stem + ".html";
        std::string raw  = tpl::load_file(p.string());
        std::string body = "<div class=\"tag\">ARCHITECTURE GUIDE // " + stem + ".txt</div>"
                           "<pre class=\"prose-block\">" + html_escape(raw) + "</pre>";

        tpl::Token tokens[] = {
            {"DOC_TITLE",    stem},
            {"DOC_SUBTITLE", "GUIDE // docs/" + stem + ".txt"},
            {"TOC_SIDEBAR",  build_toc(href)},
            {"DOC_CONTENT",  body}
        };
        tpl::save_file((out_dir / href).string(), tpl::render(page_tpl, tokens));
    }

    // 4. Render Literate API Pages (src/**/*.hpp)
    for (const auto& p : hpp_files) {
        std::string rel  = fs::relative(p, root_dir / "src").generic_string();
        std::string href = "api_" + slugify(rel);
        auto [items, src_html] = parse_literate_header(p);

        std::string body = "<div class=\"tag\">HEADER MODULE // src/" + rel + "</div>";
        if (items.empty()) {
            body += "<p style=\"margin-top:12px;font-size:13px;\">No <code>///</code> doc comments yet. Expand full literate source below.</p>";
        } else {
            for (const auto& item : items) {
                std::string lref = "#L" + std::to_string(item.line_num);
                body += "<div class=\"api-entry\">"
                        "<div class=\"api-doc\">" + html_escape(item.doc_text) + "</div>"
                        "<pre class=\"code-box\"><a class=\"line-ref\" href=\"" + lref + "\">[L" +
                        std::to_string(item.line_num) + "]</a>" + html_escape(item.signature) + "</pre>"
                        "</div>";
            }
        }

        body += "<details class=\"literate-src\" open><summary>LITERATE SOURCE // src/" + rel + "</summary>"
                "<pre class=\"code-box\" style=\"margin-top:0;border-top:0;\">" + src_html + "</pre></details>";

        tpl::Token tokens[] = {
            {"DOC_TITLE",    rel},
            {"DOC_SUBTITLE", "API &amp; LITERATE CODE // src/" + rel},
            {"TOC_SIDEBAR",  build_toc(href)},
            {"DOC_CONTENT",  body}
        };
        tpl::save_file((out_dir / href).string(), tpl::render(page_tpl, tokens));
    }

    // 5. Render Literate API Pages (includes/rtacc/**/*.hpp)
    for (const auto& p : rtacc_files) {
        std::string rel  = fs::relative(p, root_dir / "includes" / "rtacc").generic_string();
        std::string href = "api_rtacc_" + slugify(rel);
        auto [items, src_html] = parse_literate_header(p);

        std::string body = "<div class=\"tag\">HEADER MODULE // includes/rtacc/" + rel + "</div>";
        if (items.empty()) {
            body += "<p style=\"margin-top:12px;font-size:13px;\">No <code>///</code> doc comments yet. Expand full literate source below.</p>";
        } else {
            for (const auto& item : items) {
                std::string lref = "#L" + std::to_string(item.line_num);
                body += "<div class=\"api-entry\">"
                        "<div class=\"api-doc\">" + html_escape(item.doc_text) + "</div>"
                        "<pre class=\"code-box\"><a class=\"line-ref\" href=\"" + lref + "\">[L" +
                        std::to_string(item.line_num) + "]</a>" + html_escape(item.signature) + "</pre>"
                        "</div>";
            }
        }

        body += "<details class=\"literate-src\" open><summary>LITERATE SOURCE // includes/rtacc/" + rel + "</summary>"
                "<pre class=\"code-box\" style=\"margin-top:0;border-top:0;\">" + src_html + "</pre></details>";

        tpl::Token tokens[] = {
            {"DOC_TITLE",    rel},
            {"DOC_SUBTITLE", "API &amp; LITERATE CODE // includes/rtacc/" + rel},
            {"TOC_SIDEBAR",  build_toc(href)},
            {"DOC_CONTENT",  body}
        };
        tpl::save_file((out_dir / href).string(), tpl::render(page_tpl, tokens));
    }

    // 5. Render Docs Landing Index (dist_web/docs/index.html)
    std::string overview = "<div class=\"tag\">ENGINE DOCUMENTATION</div>"
                           "<p style=\"margin-top:12px;font-size:13px;line-height:1.6;\">"
                           "Select a plain-text building-block guide (<code>docs/*.txt</code>) or a C++23 header module "
                           "(<code>src/**/*.hpp</code>) from the left navigation tree to inspect <code>///</code> API docs "
                           "and line-numbered literate source code.</p>";
    tpl::Token idx_tokens[] = {
        {"DOC_TITLE",    "ENGINE DOCS & LITERATE API"},
        {"DOC_SUBTITLE", "ZERO-DEPENDENCY HTML GENERATOR"},
        {"TOC_SIDEBAR",  build_toc("index.html")},
        {"DOC_CONTENT",  overview}
    };
    tpl::save_file((out_dir / "index.html").string(), tpl::render(page_tpl, idx_tokens));

    std::printf("[gen_docs] Built %zu guides + %zu API pages in %s\n", txt_files.size(), hpp_files.size(), out_dir.c_str());
    return 0;
}
