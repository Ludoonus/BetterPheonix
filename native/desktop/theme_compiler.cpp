// SPDX-License-Identifier: Apache-2.0
// Build-time tool. Uses the same parser, defaults and schema as the desktop manager.
#include "quick_css.hpp"
#include <fstream>
#include <iostream>

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected a local CSS file.");
        const bp::fs::path file(argv[1]);
        std::ifstream stream(file, std::ios::binary | std::ios::ate);
        if (!stream) throw std::runtime_error("Cannot open the CSS file.");
        const auto size = static_cast<std::streamoff>(stream.tellg());
        if (size < 0 || size > 512 * 1024) throw std::runtime_error("CSS must be at most 512 KiB.");
        std::string css(static_cast<size_t>(size), '\0');
        stream.seekg(0);
        if (!stream.read(css.data(), size)) throw std::runtime_error("Cannot read the CSS file.");
        auto base = bp::preset(0);
        base.name = file.stem().wstring();
        if (base.name.size() > 6 && base.name.substr(base.name.size() - 6) == L".theme")
            base.name.resize(base.name.size() - 6);
        if (base.name.size() > 80) base.name = L"Imported";
        const auto result = bp::quick_css::compile(base, std::move(css), bp::quick_css::Target::paletteOnly);
        if (!result.mapped) throw std::runtime_error("No palette declarations found.");
        const auto contract = bp::serializeTheme(result.theme);
        if (bp::parseTheme(contract).colors != result.theme.colors)
            throw std::runtime_error("Palette failed to round-trip.");
        std::cout << result.mapped << " " << result.skipped << "\n" << contract;
        if (result.skipped) std::cerr << result.firstGap << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
