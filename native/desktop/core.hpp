// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#include <set>
#include "../../vendor/phoenix-themes/src/framing.hpp"

namespace bp {
namespace fs = std::filesystem;

// Windows metadata filenames can exceed MAX_PATH even when the PNG fits.
// Apply extended syntax only after containment and canonicalization.
inline fs::path extendedFilePath(const fs::path& canonical) {
    const auto& path = canonical.native();
    if (!canonical.is_absolute() || path.starts_with(LR"(\\?\)")) return canonical;
    if (path.starts_with(LR"(\\)")) return LR"(\\?\UNC\)" + path.substr(2);
    return LR"(\\?\)" + path;
}

struct Theme {
    std::wstring name = L"Ember";
    std::array<COLORREF, 8> colors = { RGB(21,18,22), RGB(29,24,32), RGB(36,30,39), RGB(48,39,51), RGB(244,167,127), RGB(68,52,73), RGB(244,234,240), RGB(182,164,180) };
    double radiusScale = 1.0;
    std::wstring wallpaperAsset;
    phoenix_wallpaper::Framing framing;
    double wallpaperOpacity = 0.45;
    double panelOpacity = 0.82;
    double previewBlur = 0;
    double previewFontSize = 15;
    std::wstring previewDensity = L"comfortable";
    std::string quickCss; // Source is stored separately from the base palette.
};

struct ImageInfo {
    fs::path file;
    std::wstring assetPath;
    std::wstring displayName;
    unsigned width = 0;
    unsigned height = 0;
    unsigned sourceWidth = 0;
    unsigned sourceHeight = 0;
    std::uint64_t sourceBytes = 0;
};

struct ClientInfo {
    fs::path executable;
    std::wstring kind;
    bool x64 = false;
    std::uint64_t bytes = 0;
    std::wstring channel, version;
    bool running = false;
};

std::vector<ClientInfo> discoverPhoenix(const fs::path& local, const fs::path& saved,
                                        const std::set<std::wstring>& running);

struct NativeStatus {
    bool online = false;
    bool presented = false;
    std::wstring phase = L"offline";
    std::wstring message = L"No compatible renderer session is reporting status.";
    std::string requestedRevision;
    std::string reportedRevision;
    DWORD pid = 0;
    std::uint64_t processCreationTime = 0;
    std::uint64_t heartbeatUnixMs = 0;
};

std::wstring wide(const std::string& value);
std::string utf8(const std::wstring& value);
Theme preset(unsigned index);
void validateTheme(const Theme& theme);
std::string serializeTheme(const Theme& theme);
Theme parseTheme(const std::string& document);

class Model {
public:
    explicit Model(fs::path projectRoot, fs::path installRoot = {});
    const fs::path& root() const noexcept;
    void prepareBundledPlugins() const;
    Theme load() const;
    std::string save(const Theme& theme);
    ImageInfo pasteImage() const;
    ImageInfo importImage(const fs::path& source) const;
    ImageInfo imageInfo(const std::wstring& asset) const;
    fs::path exportTheme(const Theme& theme) const;
    std::vector<ClientInfo> inspectClients() const;
    NativeStatus nativeStatus() const;
    void openNormally(const fs::path& executable) const;
    void launchClient(const fs::path& executable, bool dryRun) const;
private:
    fs::path root_;
    fs::path installRoot_;
};

// Windows native decoding: enforce byte/pixel bounds, apply EXIF orientation,
// normalize to a bounded PNG and publish only after a successful full decode.
ImageInfo importPastedImage(const fs::path& root, std::vector<BYTE> bytes, bool dib);
ImageInfo importImageAsset(const fs::path& root, const fs::path& source);
ImageInfo inspectImageAsset(const fs::path& root, const std::wstring& asset);

} // namespace bp
