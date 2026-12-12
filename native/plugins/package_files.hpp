// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <stdexcept>
#include <vector>

namespace bp::package {
namespace fs = std::filesystem;

inline void ordinary(const fs::path& path) {
    const auto attrs=GetFileAttributesW(path.c_str());
    if (attrs==INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
        fs::canonical(path)!=path)
        throw std::runtime_error("Choose an existing plugin folder without shortcuts or linked files.");
}

inline std::string readFile(const fs::path& file, size_t limit) {
    ordinary(file);
    if (!fs::is_regular_file(file) || fs::hard_link_count(file)!=1)
        throw std::runtime_error("A plugin file is missing, linked or unreadable.");
    std::ifstream input(file,std::ios::binary | std::ios::ate);
    const auto size=static_cast<std::streamoff>(input.tellg());
    if (size<0 || static_cast<uint64_t>(size)>limit)
        throw std::runtime_error("The package is unreadable or exceeds its size limit.");
    std::string bytes(static_cast<size_t>(size),'\0');
    input.seekg(0);
    if (!input.read(bytes.data(),size) || input.peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("A plugin file changed during the read. Try again.");
    return bytes;
}

struct File {
    fs::path name;
    std::string bytes;
};

inline bool module(const fs::path& path) {
    const auto ext=path.extension();
    return ext==L".js" || ext==L".cjs" || ext==L".json" || ext==L".css";
}

// A folder is a bounded snapshot. No file operations are exposed to scripts.
// Read the whole input before creating any destination directories.
inline std::vector<File> snapshot(const fs::path& root, bool modulesOnly) {
    ordinary(root);
    std::vector<File> files;
    size_t remaining=16u*1024*1024, count=0;
    for (fs::recursive_directory_iterator it(root),end;it!=end;++it) {
        const auto& path=it->path();
        if (++count>256 || it.depth()>12)
            throw std::runtime_error("Use a package with at most 256 entries and 12 folder levels.");
        const auto base=path.filename().wstring();
        if (base.starts_with(L".") || !_wcsicmp(base.c_str(),L"node_modules")) {
            it.disable_recursion_pending();
            continue;
        }
        ordinary(path);
        if (it->is_directory()) continue;
        if (!module(path)) {
            if (modulesOnly) continue;
            const auto ext=path.extension();
            if (base!=L"LICENSE" && base!=L"NOTICE" && ext!=L".md" && ext!=L".txt" &&
                ext!=L".gif" && ext!=L".png" && ext!=L".jpg" && ext!=L".jpeg" &&
                ext!=L".webp" && ext!=L".svg" && ext!=L".map")
                throw std::runtime_error("Unsupported package file. Choose a built JavaScript plugin folder.");
        }
        auto bytes=readFile(path,(std::min)(remaining,static_cast<size_t>(8u*1024*1024)));
        remaining-=bytes.size();
        files.push_back({path.lexically_relative(root),std::move(bytes)});
    }
    return files;
}
} // namespace bp::package
