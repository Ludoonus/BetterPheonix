// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "core.hpp"
#include "../../vendor/phoenix-themes/src/theme_css.hpp"
#include <map>
#include <optional>
#include <sstream>

// Deliberately limited to palette declarations. No network access, image paths,
// script evaluation or interpretation of browser selectors as global rules.
namespace bp::quick_css {
struct Result {
    Theme theme;
    unsigned mapped = 0, skipped = 0;
    std::string firstGap;
};
struct Declaration {
    std::string value;
    unsigned line = 0;
    bool important = false;
    mutable bool consumed = false;
};
using Variables = std::map<std::string, Declaration>;
inline std::string trim(const std::string& value) { return phoenix_theme::TrimAscii(value); }

inline std::string resolve(std::string value, const Variables& vars, unsigned depth = 0) {
    if (depth > 24) throw std::runtime_error("Circular or deeply nested CSS variables.");
    if (value.rfind("var(", 0) != 0 || value.back() != ')') return value;
    const auto inside = value.substr(4, value.size() - 5);
    const auto split = inside.find(',');
    const auto key = trim(inside.substr(0, split));
    if (auto it = vars.find(key); it != vars.end()) {
        it->second.consumed = true;
        return resolve(it->second.value, vars, depth + 1);
    }
    if (split != std::string::npos) return resolve(trim(inside.substr(split + 1)), vars, depth + 1);
    throw std::runtime_error("Missing CSS variable " + key);
}

inline Result compile(const Theme& base, std::string source) {
    Result result{base, 0, 0, {}};
    if (source.size() > 512 * 1024 || source.find('\0') != std::string::npos)
        throw std::runtime_error("Use a UTF-8 CSS file up to 512 KiB.");
    if (source.rfind("\xef\xbb\xbf", 0) == 0) source.erase(0, 3);
    (void)wide(source); // Reject invalid UTF-8 even in comments and skipped selectors.
    Variables vars;
    auto gap = [&](unsigned line, const std::string& name) {
        ++result.skipped;
        if (result.firstGap.empty()) result.firstGap = "Line " + std::to_string(line) + " skipped " + name.substr(0, 60);
    };
    unsigned line = 1, start = 1;
    auto fail = [&](const std::string& reason) {
        throw std::runtime_error("CSS line " + std::to_string(start) + ". " + reason);
    };
    int depth = 0, parens = 0;
    char quote = 0;
    std::string token;
    bool active = false;
    auto declaration = [&] {
        auto text = trim(token);
        if (text.empty()) return;
        const auto colon = text.find(':');
        if (colon == std::string::npos) fail("Expected a property and value.");
        auto key = trim(text.substr(0, colon));
        auto value = trim(text.substr(colon + 1));
        if (key.empty() || value.empty()) fail("Missing property or value.");
        if (key.rfind("--", 0) != 0) { gap(start, key); return; }
        constexpr size_t importantLength = 10;
        const bool important = value.size() >= importantLength &&
            phoenix_theme::LowerAscii(value.substr(value.size() - importantLength)) == "!important";
        if (important) value = trim(value.substr(0, value.size() - importantLength));
        const auto prior = vars.find(key);
        if (prior == vars.end() || important || !prior->second.important) vars[key] = {value, start, important};
    };
    for (size_t i = 0; i < source.size(); ++i) {
        const char c = source[i];
        if (c == '\n') ++line;
        if (quote) {
            token += c;
            if (c == '\\' && i + 1 < source.size()) token += source[++i];
            else if (c == quote) quote = 0;
            continue;
        }
        if (c == '/' && i + 1 < source.size() && source[i + 1] == '*') {
            const auto end = source.find("*/", i + 2);
            if (end == std::string::npos) fail("Unclosed comment.");
            for (; i < end; ++i) if (source[i] == '\n') ++line;
            ++i;
            if (!token.empty()) token += ' ';
            continue;
        }
        if (token.empty()) {
            if (c == ' ' || c == '\r' || c == '\n' || c == '\t') continue;
            start = line;
        }
        if (c == '"' || c == '\'') quote = c;
        if (c == '(') ++parens;
        if (c == ')' && --parens < 0) fail("Unexpected closing parenthesis.");
        if (quote || parens || (c != '{' && c != '}' && c != ';')) { token += c; continue; }
        if (c == '{') {
            if (depth == 0) {
                const auto selector = trim(token);
                active = selector == ":root" || selector == "html";
                if (!active) gap(start, selector);
            } else if (active && depth == 1) gap(start, trim(token));
            ++depth;
        } else {
            if (depth == 1 && active) declaration();
            if (depth == 0 && !token.empty()) {
                if (token.front() != '@') fail("Expected a CSS rule.");
                gap(start, token.substr(0, token.find_first_of(" \t")));
            }
            if (c == '}' && --depth < 0) fail("Unexpected closing brace.");
        }
        token.clear();
    }
    if (quote || depth || parens || !trim(token).empty()) fail("Incomplete CSS rule.");
    const std::initializer_list<const char*> aliases[] = {
        {"--bg-tertiary","--background-tertiary","--bg-base-tertiary","--guildlist-bg","--bg-rail"},
        {"--bg-secondary","--background-secondary","--bg-base-secondary","--sidebar-bg","--bg-sidebar","--sidebar"},
        {"--bg-primary","--background-primary","--bg-base-primary","--chat-bg","--bg-chat","--background"},
        {"--bg-elevated","--background-floating","--popover-bg","--background-elevated"},
        {"--accent-color","--brand-experiment","--brand-500","--accent-1","--accent"},
        {"--ui-border-color","--background-modifier-accent","--border-subtle","--border-color","--divider"},
        {"--text-normal","--text-primary","--header-primary","--foreground"},
        {"--text-muted","--text-secondary","--header-secondary","--muted"}
    };
    for (size_t slot = 0; slot < std::size(aliases); ++slot) {
        for (const auto* key : aliases[slot]) {
            const auto it = vars.find(key);
            if (it == vars.end()) continue;
            it->second.consumed = true;
            start = it->second.line;
            const auto value = resolve(it->second.value, vars);
            phoenix_theme::Hsla color{};
            if (!phoenix_theme::ParseCssColor(value, color) || !std::isfinite(color.a) || color.a != 1.0f)
                fail(std::string(key) + " needs an opaque hex, RGB or HSL color.");
            float r = 0, g = 0, b = 0;
            phoenix_theme::HslaToRgb(color, r, g, b);
            if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) fail("Invalid color.");
            result.theme.colors[slot] = RGB(std::lround(r * 255), std::lround(g * 255), std::lround(b * 255));
            ++result.mapped;
            break;
        }
    }
    for (const auto& [key, variable] : vars)
        if (!variable.consumed) gap(variable.line, key);
    if (!result.mapped && (!vars.empty() || result.skipped))
        throw std::runtime_error("No supported colors found. Use :root { --accent-color: #f4a77f; }");
    return result;
}
} // namespace bp::quick_css
