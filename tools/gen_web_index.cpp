#include "core/template.hpp"
#include <filesystem>
#include <vector>
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace fs = std::filesystem;

struct CardMeta {
    std::string tag;
    std::string title;
    std::string desc;
};

static std::pair<std::string, std::string> split_prefix_and_slug(std::string_view dir_name) {
    size_t i = 0;
    while (i < dir_name.size() && std::isdigit(static_cast<unsigned char>(dir_name[i]))) ++i;
    std::string num(dir_name.substr(0, i));
    if (i > 0 && i < dir_name.size() && dir_name[i] == '_') ++i;
    return { num, std::string(dir_name.substr(i)) };
}

static std::string_view trim(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())))  sv.remove_suffix(1);
    return sv;
}

static CardMeta parse_example_meta(const fs::path& cpp_file) {
    std::ifstream in(cpp_file);
    std::string line;
    CardMeta meta;
    std::vector<std::string> plain_comments;

    while (std::getline(in, line)) {
        std::string_view sv = trim(line);
        if (sv.empty()) continue;
        if (!sv.starts_with("//")) break;
        sv = trim(sv.substr(2));

        if (sv.starts_with("@tag:"))        meta.tag   = std::string(trim(sv.substr(5)));
        else if (sv.starts_with("@title:")) meta.title = std::string(trim(sv.substr(7)));
        else if (sv.starts_with("@desc:"))  meta.desc  = std::string(trim(sv.substr(6)));
        else if (!sv.empty())               plain_comments.emplace_back(sv);
    }

    if (meta.title.empty() && !plain_comments.empty()) meta.title = plain_comments[0];
    if (meta.desc.empty()  && plain_comments.size() > 1) meta.desc = plain_comments[1];
    return meta;
}

int main(int argc, char** argv) {
    fs::path root_dir = (argc > 1) ? argv[1] : ".";
    fs::path out_dir  = (argc > 2) ? argv[2] : "dist_web";
    std::string bg    = (argc > 3) ? argv[3] : "#F4F4F0";
    std::string fg    = (argc > 4) ? argv[4] : "#111111";

    std::string page_tpl = tpl::load_file((root_dir / "web/index.template.html").string());
    std::string card_tpl = tpl::load_file((root_dir / "web/partials/launch_box.html").string());
    if (page_tpl.empty() || card_tpl.empty()) {
        std::fprintf(stderr, "[web_index] Missing web/index.template.html or web/partials/launch_box.html\n");
        return 1;
    }

    fs::create_directories(out_dir);
    fs::copy_file(root_dir / "web/theme.css", out_dir / "theme.css", fs::copy_options::overwrite_existing);

    std::string cards_html;

    // 1. Featured Core Showcase Card
    {
        tpl::Token t[] = {
            {"FEATURED", "featured"},
            {"HREF",     "framework_demo.html"},
            {"TAG",      "00 // CORE SHOWCASE"},
            {"TITLE",    "FRAMEWORK DEMO"},
            {"DESC",     "3D raymarched background shader, ping-pong post-FX, EnTT physics &amp; collapsible HUD panels."}
        };
        cards_html += tpl::render(card_tpl, t);
    }

    // 2. Auto-discover all examples/*/main.cpp
    std::vector<fs::path> dirs;
    fs::path ex_root = root_dir / "examples";
    if (fs::exists(ex_root)) {
        for (const auto& entry : fs::directory_iterator(ex_root)) {
            if (entry.is_directory() && fs::exists(entry.path() / "main.cpp")) {
                dirs.push_back(entry.path());
            }
        }
    }
    std::sort(dirs.begin(), dirs.end());

    for (const auto& dir : dirs) {
        auto [num, slug] = split_prefix_and_slug(dir.filename().string());
        CardMeta meta = parse_example_meta(dir / "main.cpp");

        std::string display_title = meta.title.empty() ? slug : meta.title;
        if (!num.empty() && !display_title.starts_with(num + ".")) {
            display_title = num + ". " + display_title;
        }
        std::string display_tag  = meta.tag.empty()  ? ("EXAMPLE // " + dir.filename().string()) : meta.tag;
        std::string display_desc = meta.desc.empty() ? ("Playable C++23 WebAssembly prototype: " + slug) : meta.desc;

        tpl::Token t[] = {
            {"FEATURED", ""},
            {"HREF",     slug + ".html"},
            {"TAG",      display_tag},
            {"TITLE",    display_title},
            {"DESC",     display_desc}
        };
        cards_html += tpl::render(card_tpl, t);
    }

    tpl::Token page_tokens[] = {
        {"SITE_TITLE", "ALLEGRO 5 // C++23 DOD ENGINE"},
        {"SUBTITLE",   "ENTT ECS &bull; WEBGL 2 &bull; ZERO-COPY AUDIO"},
        {"BG_COLOR",   bg},
        {"FG_COLOR",   fg},
        {"CARDS",      cards_html}
    };

    tpl::save_file((out_dir / "index.html").string(), tpl::render(page_tpl, page_tokens));
    std::printf("[web_index] Generated %s/index.html (%zu examples)\n", out_dir.c_str(), dirs.size());
    return 0;
}
