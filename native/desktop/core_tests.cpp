// SPDX-License-Identifier: Apache-2.0
#include "core.hpp"
#include "plugin_client.hpp"
#include "quick_css.hpp"
#include <cstring>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <wincodec.h>
#include <roapi.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>

namespace {
using namespace bp;
using namespace winrt::Windows::Data::Json;
unsigned checks = 0;
void require(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
template<class Action> void rejects(Action action, const std::string& label) {
    bool rejected = false;
    try { action(); }
    catch (const std::exception& error) { rejected = *error.what() != '\0'; }
    require(rejected, label + " must fail with an actionable standard exception");
}
std::string read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Test file could not be opened");
    return std::string(std::istreambuf_iterator<char>(input), {});
}
void write(const fs::path& path, const std::string& value) {
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output || !output.write(value.data(), static_cast<std::streamsize>(value.size()))) throw std::runtime_error("Test fixture could not be written");
}
JsonObject json(const fs::path& path) { return JsonObject::Parse(wide(read(path))); }
std::wstring unique() {
    GUID value{}; winrt::check_hresult(CoCreateGuid(&value));
    wchar_t name[40]{}; StringFromGUID2(value, name, 40);
    return std::wstring(name + 1, 36);
}
std::wstring hash(const std::string& input) {
    BCRYPT_ALG_HANDLE algorithm = nullptr; BCRYPT_HASH_HANDLE state = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) throw std::runtime_error("Test SHA-256 unavailable");
    std::array<BYTE, 32> digest{};
    const bool success = BCryptCreateHash(algorithm, &state, nullptr, 0, nullptr, 0, 0) >= 0 &&
        BCryptHashData(state, reinterpret_cast<PUCHAR>(const_cast<char*>(input.data())), static_cast<ULONG>(input.size()), 0) >= 0 &&
        BCryptFinishHash(state, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0;
    if (state) BCryptDestroyHash(state);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (!success) throw std::runtime_error("Test image hash failed");
    std::wostringstream value;
    for (BYTE byte : digest) value << std::hex << std::setfill(L'0') << std::setw(2) << static_cast<unsigned>(byte);
    return value.str();
}
void makeImage(const fs::path& path, UINT width, UINT height, bool jpeg = false, USHORT orientation = 1) {
    winrt::com_ptr<IWICImagingFactory> imaging;
    winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    winrt::com_ptr<IWICStream> stream;
    winrt::check_hresult(imaging->CreateStream(stream.put()));
    winrt::check_hresult(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
    winrt::com_ptr<IWICBitmapEncoder> encoder;
    winrt::check_hresult(imaging->CreateEncoder(jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, nullptr, encoder.put()));
    winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    winrt::com_ptr<IWICBitmapFrameEncode> frame;
    winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
    winrt::check_hresult(frame->Initialize(nullptr));
    winrt::check_hresult(frame->SetSize(width, height));
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppRGBA;
    winrt::check_hresult(frame->SetPixelFormat(&format));
    if (jpeg && orientation != 1) {
        winrt::com_ptr<IWICMetadataQueryWriter> metadata;
        winrt::check_hresult(frame->GetMetadataQueryWriter(metadata.put()));
        PROPVARIANT value{}; value.vt = VT_UI2; value.uiVal = orientation;
        winrt::check_hresult(metadata->SetMetadataByName(L"/app1/ifd/{ushort=274}", &value));
    }
    std::vector<BYTE> pixels(static_cast<std::size_t>(width) * height * 4);
    for (std::size_t i = 0; i < pixels.size(); i += 4) { pixels[i] = 240; pixels[i + 1] = static_cast<BYTE>((i / 4) % 255); pixels[i + 2] = 100; pixels[i + 3] = 255; }
    winrt::com_ptr<IWICBitmap> bitmap;
    winrt::check_hresult(imaging->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppRGBA, width * 4, static_cast<UINT>(pixels.size()), pixels.data(), bitmap.put()));
    winrt::com_ptr<IWICFormatConverter> converter;
    winrt::check_hresult(imaging->CreateFormatConverter(converter.put()));
    winrt::check_hresult(converter->Initialize(bitmap.get(), format, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
    winrt::check_hresult(frame->WriteSource(converter.get(), nullptr));
    winrt::check_hresult(frame->Commit());
    winrt::check_hresult(encoder->Commit());
}
std::uint64_t filetime(FILETIME value) {
    ULARGE_INTEGER stamp{}; stamp.LowPart = value.dwLowDateTime; stamp.HighPart = value.dwHighDateTime; return stamp.QuadPart;
}
JsonObject status(const std::string& revision, const wchar_t* phase, std::int64_t age = 0) {
    FILETIME now{}, start{}, end{}, kernel{}, user{};
    GetSystemTimeAsFileTime(&now);
    winrt::check_bool(GetProcessTimes(GetCurrentProcess(), &start, &end, &kernel, &user));
    const auto unixTime = static_cast<std::int64_t>((filetime(now) - 116444736000000000ULL) / 10000ULL) - age;
    JsonObject value;
    value.Insert(L"schemaVersion", JsonValue::CreateNumberValue(1));
    value.Insert(L"sessionId", JsonValue::CreateStringValue(L"isolated-native-core-tests"));
    value.Insert(L"pid", JsonValue::CreateNumberValue(GetCurrentProcessId()));
    value.Insert(L"heartbeatUnixMs", JsonValue::CreateNumberValue(static_cast<double>(unixTime)));
    value.Insert(L"processCreationTime", JsonValue::CreateStringValue(std::to_wstring(filetime(start))));
    value.Insert(L"revision", JsonValue::CreateStringValue(wide(revision)));
    value.Insert(L"phase", JsonValue::CreateStringValue(phase));
    value.Insert(L"message", JsonValue::CreateStringValue(L"Test-owned process receipt"));
    return value;
}
void receipt(const fs::path& path, const JsonObject& value) { write(path, utf8(value.Stringify().c_str())); }
void testContract(const fs::path& fixture) {
    const auto cases = json(fixture).GetNamedArray(L"cases");
    require(cases.Size() >= 22, "Shared theme contract must contain all cases");
    for (const auto& item : cases) {
        const auto value = item.GetObject();
        const auto name = utf8(value.GetNamedString(L"name").c_str());
        const auto document = utf8(value.GetNamedObject(L"theme").Stringify().c_str());
        bool accepted = false;
        try { const auto parsed = parseTheme(document); validateTheme(parseTheme(serializeTheme(parsed))); accepted = true; }
        catch (const std::exception&) {}
        require(accepted == value.GetNamedBoolean(L"valid"), "Shared contract mismatch: " + name);
    }
}
void testQuickCss(const fs::path& root) {
    const auto dir = root / L"quick-css";
    fs::create_directory(dir);
    Model model(dir);
    Theme base = preset(1);
    base.quickCss = R"(/* @name Sample */
        :root { --primary: #abc; --background-primary: var(--primary); --accent: rgb(20, 80, 240); }
        .irrelevant { --background-primary: #fff; }
        @media print { .irrelevant { color: #fff; } }
        :root { --text-normal: var(--absent, #ffeedd); }
    )";
    const auto result = quick_css::compile(base, base.quickCss);
    require(result.mapped == 3 && result.skipped == 1, "CSS should report partial coverage");
    require(result.theme.colors[2] == RGB(170,187,204) && result.theme.colors[4] == RGB(20,80,240) &&
            result.theme.colors[6] == RGB(255,238,221) && result.theme.colors[1] == base.colors[1], "CSS variable resolution and inheritance");
    require(result.panelSelectors==3 && result.panelCss.find(".irrelevant{--background-primary:#ffffff;}")!=std::string::npos &&
            result.panelCss.find("print")==std::string::npos, "Scoped variables must not leak into the global palette");
    const auto plugin=quick_css::compile(base,R"CSS(
        .item > button:hover, #panel [aria-label="pause"] { color: var(--absent,var(--ink,rgb(12,34,56))) !important; }
        .badge { background: #abcd; height: 48px; background-image: url(https://example.invalid); }
        .other:unsupported { color: #ff0000; }
    )CSS");
    require(!plugin.mapped && plugin.theme.colors==base.colors && plugin.panelSelectors==3 && plugin.skipped==2 &&
        plugin.panelCss.find("var(--absent,var(--ink,#0c2238))!important")!=std::string::npos &&
        plugin.panelCss.find("#aabbccdd")!=std::string::npos && plugin.panelCss.find("https")==std::string::npos &&
        plugin.panelCss.find(".other")==std::string::npos,"Plugin CSS targets, nested fallback or diagnostics");
    const auto motion=quick_css::compile(base,R"CSS(
        .card { opacity: 35%; transition: opacity .2s ease-out, height 400ms linear -40ms; }
        .card:hover { opacity: 1; text-decoration: underline; }
        img:hover { filter: brightness(1.25); transition-property: filter; transition-duration: 150ms; }
    )CSS");
    require(motion.panelSelectors==3 && !motion.skipped && motion.theme.colors==base.colors &&
            motion.panelCss.find("brightness(1.25)")!=std::string::npos &&
            motion.panelCss.find("height 400ms linear -40ms")!=std::string::npos &&
            motion.panelCss.find("text-decoration:underline")!=std::string::npos,"Plugin transition compilation");
    for (auto bad : {"opacity:2", "transition:height 11s", "transition-duration:-1ms", "filter:url(bad)",
                     "transition:color 1s", "transition:height .5s,", "filter:brightness(900%)",
                     "transition-timing-function:invalid", "transition-property:opacity,whatever"}) {
        rejects([&]{quick_css::compile(base,std::string(".card{")+bad+"}");},"Invalid panel effect");
    }
    std::string many;
    for (int i=0;i<129;++i) many+="button{color:#123;}";
    rejects([&]{quick_css::compile(base,many);},"Plugin selector budget");
    model.save(base);
    const auto cssPath = dir / L".local/native/themes/betterphoenix.theme.css";
    const auto saved = read(cssPath);
    const auto restored = model.load();
    require(restored.colors == base.colors && restored.quickCss == base.quickCss, "Quick CSS should preserve the source and base palette");
    require(saved.find("--bg-primary: #aabbcc") != std::string::npos, "Quick CSS must reach the renderer contract");
    for (const auto* bad : {":root{--accent:#123", "}", ":root{--accent:var(--accent);}", "@import url('https://example.invalid');",
                            ":root{--accent:#1234;}", ":root{--accent:rgba(1,2,3,0.5);}", ".foo{color:;}", ".foo{color:bogus;}", ".foo{color:#123", ".x:not(.y){color:#eee;}"}) {
        base.quickCss = bad;
        rejects([&]{ model.save(base); }, "Unsupported CSS");
        require(read(cssPath) == saved && model.load().quickCss == restored.quickCss, "Invalid CSS must preserve the last good revision");
    }
    base.quickCss.clear();
    model.save(base);
    require(model.load().quickCss.empty() && read(cssPath) != saved, "Removing CSS should restore the base theme");
}

void testPluginClient() {
    namespace pc=bp::plugin_client;
    // Real windows owned by this test process, never the user's Discord.
    WNDCLASSW wc{};
    wc.lpfnWndProc=DefWindowProcW;
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"Zed::Window";
    require(RegisterClassW(&wc)!=0,"Register local test class");
    const auto create=[&](const wchar_t* name, HWND owner=nullptr) {
        HWND w=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,name,L"",WS_POPUP,-30000,-30000,
            600,360,owner,nullptr,wc.hInstance,nullptr);
        require(w!=nullptr,"Create local test window");
        return w;
    };
    const auto primary=create(wc.lpszClassName);
    const auto child=create(wc.lpszClassName,primary);
    const auto unrelated=create(L"Static");
    pc::Window live;
    require(!pc::inspect(primary,live),"Hidden Phoenix windows must wait");
    for (HWND w:{primary,child,unrelated}) ShowWindow(w,SW_SHOWNOACTIVATE);
    require(!pc::inspect(child,live) && !pc::inspect(unrelated,live),"Reject owned popups and unrelated windows");
    require(pc::inspect(primary,live) && live.pid==GetCurrentProcessId() && live.created &&
            live.current()==primary && live.area==600*360,"Read the visible window's owner and creation time");
    const auto windows=pc::visible();
    require(std::any_of(windows.begin(),windows.end(),[&](const auto& w){return w.handle==primary;}),
            "Visible test window disappeared during enumeration");
    require(!pc::choose({}, {live}, {}, {}).target.handle,"A matching class alone cannot identify Phoenix");
    pc::Window stale=live;
    ++stale.pid;
    require(!stale.current(),"Reused handle with a different owner must detach");
    ShowWindow(primary,SW_SHOWMINNOACTIVE);
    require(!live.current() && !pc::inspect(primary,stale),"Minimized panels must suspend");
    ShowWindow(primary,SW_SHOWNOACTIVATE);
    DestroyWindow(child);
    DestroyWindow(unrelated);
    DestroyWindow(primary);
    UnregisterClassW(wc.lpszClassName,wc.hInstance);
    require(!live.current(),"A destroyed window must detach");

    // Exercise selection independently of process enumeration and installation state.
    const fs::path first=L"C:\\Fixture\\Discord\\phoenix-2.0.10\\Discord.exe";
    const fs::path second=L"C:\\Fixture\\DiscordCanary\\phoenix-2.0.11\\DiscordCanary.exe";
    const ClientInfo a{first,L"native-candidate",true,1,L"Discord",L"2.0.10",false};
    const ClientInfo b{second,L"native-candidate",true,1,L"DiscordCanary",L"2.0.11",false};
    const pc::Window one{reinterpret_cast<HWND>(1),100,1234,first,900};
    const pc::Window two{reinterpret_cast<HWND>(2),200,5678,second,1000};
    require(pc::choose({a,b},{one},{},{}).target.handle==one.handle,"A late launch must work without renderer status");
    require(!pc::choose({a,b},{one},second,{}).target.handle,"Respect an explicit unavailable selection");
    const auto multiple=pc::choose({a,b},{one,two},{},{});
    require(multiple.ambiguous && !multiple.target.handle,"Wait for a choice when several clients are visible");
    require(pc::choose({a,b},{one,two},second,{}).target.handle==two.handle,"Select the specified channel");
    auto smallerWindow=one; smallerWindow.handle=reinterpret_cast<HWND>(3); smallerWindow.area=42;
    require(pc::choose({a},{smallerWindow,one},{},{}).target.handle==one.handle,"Choose the largest window for the same process");
    auto invalid=a; invalid.kind=L"electron";
    require(!pc::choose({invalid},{one},{},{}).target.handle,"Electron must never receive a panel");
    invalid=a; invalid.x64=false;
    require(!pc::choose({invalid},{one},{},{}).target.handle,"Reject a non-x64 installation");
    const auto updated=pc::choose({a},{two},{},{});
    require(updated.unknownBuild && !updated.target.handle,"Unknown releases require a new inventory before binding");
    require(pc::choose({a,b},{two},{},{}).target.handle==two.handle,"Attach after inventory refresh");
    NativeStatus renderer;
    renderer.online=true; renderer.pid=one.pid; renderer.processCreationTime=one.created;
    require(pc::choose({a,b},{one,two},{},renderer).target.handle==one.handle,"Prefer this profile's active renderer");
    require(!pc::choose({a,b},{one,two},second,renderer).target.handle,"Conflicting identities must not silently switch");
    ++renderer.processCreationTime;
    require(!pc::choose({a},{one},{},renderer).target.handle,"Reject reused renderer PID");
    std::cout << "PASS plugin window discovery identity selection isolation restart and update\n";
}

void testDiscovery(const fs::path& root) {
    const auto base = root / "installs";
    require(discoverPhoenix(base, {}, {}).empty(), "Missing Phoenix should be empty");
    wchar_t exe[MAX_PATH]{};
    require(GetModuleFileNameW(nullptr, exe, MAX_PATH) != 0, "Missing test image");
    auto fixture = [&](const wchar_t* channel, const wchar_t* version) {
        const auto folder = base / channel / version;
        write(folder / "discord-packaging.json", R"({"platform":"win","runtime_executable":"Discord.exe"})");
        fs::copy_file(exe, folder / "Discord.exe");
        return folder / "Discord.exe";
    };
    const auto old = fixture(L"Discord", L"phoenix-2.0.9");
    const auto current = fixture(L"DiscordCanary", L"phoenix-2.0.10");
    fixture(L"Discord", L"phoenix-2.0.11.installing");
    fixture(L"Discord", L"app-99");
    const auto electron = fixture(L"Discord", L"phoenix-2.0.12");
    write(electron.parent_path() / "resources/app.asar", "Electron");
    const auto damaged = fixture(L"Discord", L"phoenix-2.0.13");
    write(damaged, "incomplete");
    write(base / "Discord/phoenix-2.0.14/discord-packaging.json", "{}");
    const auto all = discoverPhoenix(base, {}, {});
    require(all.size() == 2 && all.front().executable == current, "Choose numeric version 10 over 9 and ignore incomplete installs");
    require(discoverPhoenix(base, old, {}).front().executable == old, "Prefer a saved version when available");
    auto running = current.wstring();
    CharLowerBuffW(running.data(), static_cast<DWORD>(running.size()));
    const auto active = discoverPhoenix(base, old, {running});
    require(active.front().running && active.front().executable == current, "Prefer the running version");
    fs::remove(old);
    require(discoverPhoenix(base, old, {}).front().executable == current, "Recover after an update");
}

void testModel(const fs::path& root) {
    Model model(root);
    require(model.load().name == L"Ember", "Missing settings must load defaults");
    for (unsigned index = 0; index < 3; ++index) {
        auto theme = preset(index); auto parsed = parseTheme(serializeTheme(theme));
        require(parsed.colors == theme.colors && parsed.name == theme.name, "Preset JSON round trip failed");
    }
    auto framed = preset(1);
    require(framed.framing.centeredFill(), "Legacy placement defaults");
    framed.framing = {true, 1.75, 0.25, 1};
    model.save(framed);
    const auto savedFrame = model.load().framing;
    require(savedFrame.fit && savedFrame.zoom == 1.75 && savedFrame.x == 0.25 && savedFrame.y == 1, "Framing round trip");
    const auto nativeFrame = json(root / L".local/native/config.json");
    require(nativeFrame.GetNamedBoolean(L"wallpaper_fit") && nativeFrame.GetNamedNumber(L"wallpaper_zoom") == 1.75 &&
        nativeFrame.GetNamedNumber(L"wallpaper_x") == 0.25 && nativeFrame.GetNamedNumber(L"wallpaper_y") == 1, "Renderer framing");
    framed.framing.zoom = 4.01;
    rejects([&] { model.save(framed); }, "Oversized zoom");
    framed.framing.zoom = 1;
    framed.framing.y = -0.01;
    rejects([&] { model.save(framed); }, "Negative alignment");
    auto theme = preset(1); theme.name = L"夜の部屋 — Café"; theme.wallpaperOpacity = 0; theme.panelOpacity = 1; theme.radiusScale = 0;
    auto revision = model.save(theme);
    require(revision.size() == 36, "Save must create a revision UUID");
    require(model.load().name == theme.name && model.load().wallpaperOpacity == 0 && model.load().radiusScale == 0, "Unicode or zero-valued settings were lost");
    const auto configPath = root / L".local/native/config.json";
    require(utf8(json(configPath).GetNamedString(L"betterphoenix_revision").c_str()) == revision, "Native config must publish the requested revision");
    const auto lastGood = read(root / L".local/theme.json"), lastConfig = read(configPath);
    auto bad = theme; bad.panelOpacity = std::numeric_limits<double>::quiet_NaN();
    rejects([&] { model.save(bad); }, "NaN opacity");
    rejects([&] { parseTheme("{ broken json"); }, "Malformed JSON");
    rejects([&] { parseTheme(std::string("\xff", 1)); }, "Invalid UTF-8");
    bad = theme; bad.wallpaperAsset = L"assets/../../outside.png";
    rejects([&] { model.save(bad); }, "Traversal asset");
    require(read(root / L".local/theme.json") == lastGood && read(configPath) == lastConfig, "Rejected save must preserve the previous theme and native config");

    const auto statusPath = root / L".local/native/status.json";
    require(!model.nativeStatus().online, "Missing status cannot count as applied");
    receipt(statusPath, status(revision, L"presented"));
    require(model.nativeStatus().online && model.nativeStatus().presented, "Matching live frame receipt should be presented");
    receipt(statusPath, status("older-revision", L"presented"));
    require(model.nativeStatus().online && !model.nativeStatus().presented && model.nativeStatus().phase == L"pending", "Older frame receipt must remain pending");
    auto rendererError = status("older-revision", L"error");
    rendererError.Insert(L"message", JsonValue::CreateStringValue(L"Wallpaper resources could not be decoded."));
    receipt(statusPath, rendererError);
    const auto errorStatus = model.nativeStatus();
    require(errorStatus.online && !errorStatus.presented && errorStatus.phase == L"error" && errorStatus.message == L"Wallpaper resources could not be decoded.",
            "Explicit renderer errors must survive a revision mismatch");
    rendererError.Insert(L"message", JsonValue::CreateNumberValue(123));
    receipt(statusPath, rendererError);
    require(model.nativeStatus().online && model.nativeStatus().phase == L"error" && !model.nativeStatus().message.empty(), "Malformed optional error text must use the safe error fallback");
    receipt(statusPath, status(revision, L"unknown-phase"));
    require(!model.nativeStatus().online && !model.nativeStatus().presented, "Unsupported renderer phases must be rejected");
    auto malformedPhase = status(revision, L"presented"); malformedPhase.Insert(L"phase", JsonValue::CreateBooleanValue(true));
    receipt(statusPath, malformedPhase);
    require(!model.nativeStatus().online, "Renderer phase must have the schema's string type");
    receipt(statusPath, status(revision, L"resources-ready"));
    require(!model.nativeStatus().presented, "Resource loading cannot count as a presented frame");
    receipt(statusPath, status(revision, L"presented", 10000));
    require(!model.nativeStatus().online, "Stale heartbeat cannot count as an active client");
    receipt(statusPath, status(revision, L"presented", -10000));
    require(!model.nativeStatus().online, "Future heartbeat cannot count as an active client");
    auto wrongProcess = status(revision, L"presented"); wrongProcess.Insert(L"processCreationTime", JsonValue::CreateStringValue(L"1"));
    receipt(statusPath, wrongProcess);
    require(!model.nativeStatus().online, "Reused process identity must be rejected");
    write(statusPath, "not json"); require(!model.nativeStatus().online, "Corrupt status must be handled safely");
    rejects([&] { model.openNormally(root / L"missing/Discord.exe"); }, "Unrecognized normal launch");
    rejects([&] { model.launchClient(root / L"missing/Discord.exe", true); }, "Missing native payload dry run");
}
void testImages(const fs::path& root) {
    Model model(root);
    const auto inputs = root / L"test-inputs"; fs::create_directories(inputs);
    const auto source = inputs / L"Wallpaper café.png"; makeImage(source, 5, 3);
    const auto original = read(source);
    const auto image = model.importImage(source);
    require(image.width == 5 && image.height == 3 && image.sourceWidth == 5 && image.sourceBytes == original.size(), "Imported image metadata is incorrect");
    require(image.assetPath.size() == 75 && image.file.extension() == L".png", "Image must be a content-addressed PNG");
    require(image.displayName == source.filename().wstring(), "Source basename should be preserved");
    require(read(source) == original, "Import must preserve the source image");
    const auto reopened = Model(root).imageInfo(image.assetPath);
    require(reopened.displayName == image.displayName && reopened.sourceBytes == image.sourceBytes, "Image details must survive reopening");
    require(model.importImage(source).assetPath == image.assetPath, "Identical images should reuse one content-addressed asset");
    const auto pasted = importPastedImage(root, std::vector<BYTE>(original.begin(), original.end()), false);
    require(pasted.assetPath == image.assetPath && pasted.displayName == L"Pasted image", "Pasted PNG should use the normal importer");
    BITMAPINFOHEADER dibHeader{};
    dibHeader.biSize = sizeof(dibHeader); dibHeader.biWidth = 3; dibHeader.biHeight = -2;
    dibHeader.biPlanes = 1; dibHeader.biBitCount = 24;
    std::vector<BYTE> dib(sizeof(dibHeader) + 24, 0x88);
    std::memcpy(dib.data(), &dibHeader, sizeof(dibHeader));
    const auto bitmap = importPastedImage(root, dib, true);
    require(bitmap.width == 3 && bitmap.height == 2 && bitmap.file.extension() == L".png", "Clipboard DIB conversion");
    dib.pop_back();
    rejects([&] { importPastedImage(root, dib, true); }, "Truncated DIB");
    dibHeader.biWidth = 60000; dibHeader.biHeight = 60000;
    std::memcpy(dib.data(), &dibHeader, sizeof(dibHeader));
    rejects([&] { importPastedImage(root, dib, true); }, "Oversized DIB");
    rejects([&] { importPastedImage(root, { 0, 1, 2 }, true); }, "Missing DIB header");
    const auto wideSource = inputs / L"wide.png"; makeImage(wideSource, 4200, 2);
    const auto resized = model.importImage(wideSource);
    require(resized.width == 4096 && resized.height >= 1 && resized.sourceWidth == 4200, "Image import must enforce the 4096-pixel derived edge limit");
    const auto rotatedSource = inputs / L"portrait-orientation.jpg"; makeImage(rotatedSource, 2, 3, true, 6);
    const auto rotated = model.importImage(rotatedSource);
    require(rotated.width == 3 && rotated.height == 2 && rotated.sourceWidth == 2 && rotated.sourceHeight == 3, "EXIF orientation must be applied before publishing the PNG");

    auto theme = preset(0); theme.wallpaperAsset = image.assetPath;
    model.save(theme);
    const auto priorTheme = read(root / L".local/theme.json"), priorConfig = read(root / L".local/native/config.json"), priorCss = read(root / L".local/native/themes/betterphoenix.theme.css");
    const unsigned char header[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,3};
    const std::string corrupt(reinterpret_cast<const char*>(header), sizeof(header));
    const auto corruptSource = inputs / L"header-only.png"; write(corruptSource, corrupt);
    rejects([&] { model.importImage(corruptSource); }, "Header-only PNG import");
    require(model.load().wallpaperAsset == image.assetPath, "Failed import must keep the previously selected asset");
    const auto corruptAsset = L"assets/" + hash(corrupt) + L".png";
    write(root / L".local" / corruptAsset, corrupt);
    auto bad = theme; bad.wallpaperAsset = corruptAsset;
    rejects([&] { model.imageInfo(corruptAsset); }, "Hash-valid but undecodable saved PNG");
    rejects([&] { model.save(bad); }, "Saving corrupt existing image");
    rejects([&] { model.exportTheme(bad); }, "Exporting corrupt existing image");
    require(read(root / L".local/theme.json") == priorTheme && read(root / L".local/native/config.json") == priorConfig && read(root / L".local/native/themes/betterphoenix.theme.css") == priorCss,
            "Corrupt image validation must precede every theme/native write");
    require(!fs::exists(root / L"exports"), "Corrupt export must not publish an output directory");
    rejects([&] { model.imageInfo(L"assets/../test-inputs/Wallpaper café.png"); }, "Escaping saved image path");
    rejects([&] { model.imageInfo(L"https://example.test/image.png"); }, "Remote image path");
    const auto output = model.exportTheme(theme);
    require(read(output / L"themes/wallpaper.png") == read(image.file), "Portable export must include its validated image");
    require(read(output / L"themes/betterphoenix.theme.css").find("./wallpaper.png") != std::string::npos, "Portable export CSS must use a relative image path");
    require(json(output / L"config.json").GetNamedString(L"wallpaper_file").empty(), "Portable config cannot override the relative CSS image");
    require(read(output / L"themes/betterphoenix.theme.css").find(utf8(root.wstring())) == std::string::npos, "Portable CSS cannot retain a workstation path");
    const auto exportBefore = read(output / L"themes/betterphoenix.theme.css");
    rejects([&] { model.exportTheme(bad); }, "Corrupt replacement export");
    require(read(output / L"themes/betterphoenix.theme.css") == exportBefore, "Failed replacement export must retain the last good bundle");
    require(read(source) == original, "Save and export must preserve the user-selected source");
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) { std::cerr << "Usage: desktop-core-tests <isolated-project-test-workspace> <theme-contract.json>\n"; return 2; }
    fs::path testRoot;
    const HRESULT apartment = RoInitialize(RO_INIT_SINGLETHREADED);
    if (FAILED(apartment)) { std::cerr << "Windows runtime initialization failed\n"; return 1; }
    int result = 0;
    try {
        fs::path workspace(argv[1]);
        if (!workspace.is_absolute()) throw std::runtime_error("Pass an absolute project-owned fixture directory");
        fs::create_directories(workspace); workspace = fs::canonical(workspace);
        testRoot = workspace / (L"native-core-" + unique()); fs::create_directory(testRoot);
        testContract(fs::path(argv[2]));
        testQuickCss(testRoot); testDiscovery(testRoot); testPluginClient(); testModel(testRoot); testImages(testRoot);
        std::cout << "PASS: Native desktop core: " << checks << " checks passed (shared theme contract, WIC images, persistence, receipts, portable export).\n";
        // This unique task-owned directory is the only recursive cleanup target.
        const auto physical = fs::canonical(testRoot);
        if (physical.parent_path() != workspace || physical.filename().wstring().rfind(L"native-core-", 0) != 0) throw std::runtime_error("Fixture cleanup target left its workspace");
        fs::remove_all(bp::extendedFilePath(physical));
    } catch (const winrt::hresult_error& error) {
        std::cerr << "Native desktop core failed: " << utf8(error.message().c_str()) << "\n"; result = 1;
    } catch (const std::exception& error) {
        std::cerr << "Native desktop core failed: " << error.what() << "\n"; result = 1;
    }
    RoUninitialize();
    return result;
}
