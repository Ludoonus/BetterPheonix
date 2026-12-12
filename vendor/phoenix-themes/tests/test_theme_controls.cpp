// BetterPhoenix native control contract checks. No client loading or UI interaction.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <string>
#include "../src/config.hpp"
#include "../src/heartbeat.hpp"
#include "../src/theme_css.hpp"
#include "../src/wallpaper_d3d.hpp"

int wmain(int argc, wchar_t** argv) {
    auto fail = [](const char* message) { std::printf("FAIL: %s\n", message); return 1; };
    phoenix_status::Heartbeat heartbeat;
    if (!heartbeat.due(0, 1, "parsed", "")) return fail("Publish the first status promptly");
    heartbeat.published(0, 1, "parsed", "");
    if (heartbeat.due(1999, 1, "parsed", "")) return fail("Avoid unchanged writes");
    if (!heartbeat.due(350, 2, "parsed", "") || !heartbeat.due(350, 1, "resources-ready", "") ||
        !heartbeat.due(350, 1, "parsed", "new message")) return fail("Publish changes promptly");
    if (!heartbeat.due(2000, 1, "parsed", "") || !heartbeat.due(2350, 1, "parsed", ""))
        return fail("Keep alive and retry a failed write");
    heartbeat.published(2350, 1, "parsed", "");
    if (heartbeat.due(2700, 1, "parsed", "")) return fail("Successful retry must reset the interval");
    auto zero = phoenix_theme::ParseThemeCss(":root { --background-opacity: 0; --panel-opacity: 0; --radius-scale: 0; }");
    if (!zero.has_background_opacity || zero.background_opacity != 0 || !zero.has_panel_opacity || zero.panel_opacity != 0 || !zero.has_radius_scale) return fail("CSS zero values must be accepted");
    auto invalid = phoenix_theme::ParseThemeCss(":root { --background-opacity: -0.01; --panel-opacity: 1.01; }");
    if (invalid.has_background_opacity || invalid.has_panel_opacity) return fail("Out-of-range CSS opacity must be rejected");
    auto exact = phoenix_theme::ParseThemeCss(":root { --background-opacity: 1; --panel-opacity: 0.4; }");
    if (!exact.has_background_opacity || exact.background_opacity != 1 || std::fabs(exact.panel_opacity - 0.4f) > 0.0001f) return fail("CSS opacity boundaries");
    exact.active = true;
    for (auto role : {phoenix_theme::QuadRole::MainPane, phoenix_theme::QuadRole::ServerRail, phoenix_theme::QuadRole::Sidebar, phoenix_theme::QuadRole::HeaderBar}) {
        phoenix_theme::Hsla color{0.0f, 0.0f, 0.12f, 1.0f};
        phoenix_theme::RemapQuadColor(exact, color, true, false, true, false, role);
        if (std::fabs(color.a - 0.4f) > 0.0001f) return fail("All matching panel roles must share the opacity cap");
        exact.panel_opacity = 0;
        color.a = 1;
        phoenix_theme::RemapQuadColor(exact, color, true, false, true, false, role);
        if (color.a != 0) return fail("Zero panel opacity must be transparent");
        exact.panel_opacity = 0.4f;
    }
    phoenix_theme::Hsla root{0.0f, 0.0f, 0.12f, 1.0f};
    phoenix_theme::RemapQuadColor(exact, root, true, false, true, true, phoenix_theme::QuadRole::FullWindowRoot);
    if (root.a != 0) return fail("Wallpaper structural backdrop must not add another tint");
    if (phoenix_theme::ScaleEligibleCornerRadius(0, 2) != 0 || phoenix_theme::ScaleEligibleCornerRadius(0.5f, 2) != 0.5f ||
        phoenix_theme::ScaleEligibleCornerRadius(8, 2) != 16 || phoenix_theme::ScaleEligibleCornerRadius(24, 2) != 24 ||
        phoenix_theme::ScaleEligibleCornerRadius(8, 0) != 0) return fail("Radius scope must remain explicit and bounded");
    phoenix_themes::Config config;
    phoenix_themes::ParseConfigJsonInto("{\"betterpheonix_revision\":\"revision-123\",\"wallpaper_opacity\":0,\"panel_opacity\":0}", config);
    if (config.betterphoenix_revision != "revision-123" || config.wallpaper_opacity != 0 || config.panel_opacity != 0) return fail("JSON revision and zero opacity");
    phoenix_themes::Config canonical;
    phoenix_themes::ParseConfigJsonInto("{\"betterphoenix_revision\":\"new-name\",\"betterpheonix_revision\":\"legacy\"}", canonical);
    if (canonical.betterphoenix_revision != "new-name") return fail("Canonical revision must take precedence over legacy spelling");
    wchar_t temporary[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temporary)) return fail("Temporary path unavailable");
    const std::wstring directory = argc > 1 ? argv[1] : temporary;
    phoenix_themes::EnsureDirRecursive(directory);
    const std::wstring path = directory + L"\\betterphoenix-controls-" + std::to_wstring(GetCurrentProcessId()) + L".json";
    if (!phoenix_themes::SaveConfig(config, path)) return fail("Config save failed");
    const auto reloaded = phoenix_themes::LoadConfig(path, L"", L"");
    DeleteFileW(path.c_str());
    if (reloaded.betterphoenix_revision != config.betterphoenix_revision || reloaded.wallpaper_opacity != 0 || reloaded.panel_opacity != 0) return fail("Config roundtrip lost revision or zero opacity");
    const std::wstring bitmapPath = directory + L"\\control-wallpaper.bmp";
    BITMAPFILEHEADER fileHeader{};
    fileHeader.bfType = 0x4d42;
    fileHeader.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fileHeader.bfSize = fileHeader.bfOffBits + 8;
    BITMAPINFOHEADER imageHeader{};
    imageHeader.biSize = sizeof(imageHeader);
    imageHeader.biWidth = 2; imageHeader.biHeight = 1;
    imageHeader.biPlanes = 1; imageHeader.biBitCount = 24;
    imageHeader.biSizeImage = 8;
    const unsigned char pixels[8] = {0, 0, 255, 255, 0, 0, 0, 0};
    HANDLE image = CreateFileW(bitmapPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (image == INVALID_HANDLE_VALUE) return fail("Wallpaper fixture creation failed");
    DWORD written = 0;
    bool wrote = WriteFile(image, &fileHeader, sizeof(fileHeader), &written, nullptr) != 0;
    wrote = wrote && WriteFile(image, &imageHeader, sizeof(imageHeader), &written, nullptr) != 0;
    wrote = wrote && WriteFile(image, pixels, sizeof(pixels), &written, nullptr) != 0;
    CloseHandle(image);
    if (!wrote) return fail("Wallpaper fixture write failed");
    std::string decodeError;
    const bool loaded = phoenix_wallpaper::LoadWallpaperFromFile(bitmapPath, &decodeError);
    DeleteFileW(bitmapPath.c_str());
    if (!loaded) return fail(decodeError.c_str());
    const auto good = phoenix_wallpaper::GetResourceState();
    if (!good.loaded || good.width != 2 || good.height != 1 || !good.generation) return fail("Successful decode must publish resource metadata");
    if (phoenix_wallpaper::LoadWallpaperFromFile(directory + L"\\missing-wallpaper.png", &decodeError)) return fail("Missing replacement must fail");
    const auto retained = phoenix_wallpaper::GetResourceState();
    if (!retained.loaded || retained.generation != good.generation || decodeError.empty()) return fail("Decode failure must preserve last good image and explain failure");
    if (!phoenix_wallpaper::LoadWallpaperFromFile(L"", &decodeError)) return fail("Explicit wallpaper clear must succeed");
    const auto cleared = phoenix_wallpaper::GetResourceState();
    if (cleared.loaded || cleared.generation <= good.generation) return fail("Clearing wallpaper must advance resource generation");
    std::puts("PASS: BetterPhoenix native control contract");
    return 0;
}
