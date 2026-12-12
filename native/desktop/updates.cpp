// SPDX-License-Identifier: Apache-2.0
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "updates.hpp"
#include <windows.h>
#include <winhttp.h>
#include <roapi.h>
#include <bcrypt.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace bp::updates {
namespace {
using namespace winrt::Windows::Data::Json;
constexpr std::uint64_t jsonLimit = 1024 * 1024;
constexpr std::uint64_t fileLimit = 128ull * 1024 * 1024;
constexpr std::uint64_t totalLimit = 256ull * 1024 * 1024;
constexpr std::uint64_t daily = 24ull * 60 * 60 * 1000;
constexpr const char* repository = "https://github.com/Ludoonus/BetterPhoenix/";
constexpr std::array<const char*, 8> distribution = {
    "betterphoenix.exe", "betterphoenix-native.exe", "betterphoenix-update.exe", "phoenix-themes.dll",
    "LICENSE-Phoenix-Themes.txt", "LICENSE-MinHook.txt", "LICENSE-BetterPhoenix.txt", "NOTICE-BetterPhoenix.txt"
};
void checkCancelled(const std::shared_ptr<std::atomic<bool>>& cancelled) {
    if (cancelled && cancelled->load(std::memory_order_acquire)) throw std::runtime_error("Update operation cancelled.");
}
std::wstring wide(const std::string& value) {
    if (value.empty()) return {};
    if (value.size() > 32768 * 1024) throw std::runtime_error("Update text exceeds its limit.");
    const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (!length) throw std::runtime_error("Update metadata is not UTF-8.");
    std::wstring result(length, L'\0'); MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), length); return result;
}
std::string narrow(const std::wstring& value) {
    if (value.empty()) return {};
    const auto length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (!length) throw std::runtime_error("Update metadata contains invalid Unicode.");
    std::string result(length, '\0'); WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), length, nullptr, nullptr); return result;
}
struct Apartment {
    HRESULT result = RoInitialize(RO_INIT_MULTITHREADED);
    Apartment() { if (FAILED(result) && result != RPC_E_CHANGED_MODE) throw std::runtime_error("Windows update metadata could not be initialized."); }
    ~Apartment() { if (SUCCEEDED(result)) RoUninitialize(); }
};
void runtime() { thread_local Apartment apartment; (void)apartment; }
template<class F> auto jsonCall(F action) -> decltype(action()) {
    // C++/WinRT caches activation factories. Keep this thread's runtime alive
    // across independent Manager operations instead of invalidating that cache
    // each time stage(), pending(), or settings() returns.
    runtime();
    try { return action(); }
    catch (const winrt::hresult_error&) { throw std::runtime_error("Update metadata has an invalid JSON structure."); }
}
std::uint64_t now() {
    FILETIME value{}; GetSystemTimeAsFileTime(&value); ULARGE_INTEGER number{};
    number.LowPart = value.dwLowDateTime; number.HighPart = value.dwHighDateTime;
    return (number.QuadPart - 116444736000000000ull) / 10000;
}
bool equal(const fs::path& a, const fs::path& b) {
    const auto left = a.wstring(), right = b.wstring();
    return CompareStringOrdinal(left.c_str(), static_cast<int>(left.size()), right.c_str(), static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
}
bool inside(const fs::path& root, const fs::path& path) {
    auto a = root.begin(), b = path.begin();
    for (; a != root.end(); ++a, ++b) if (b == path.end() || !equal(*a, *b)) return false;
    return true;
}
bool reparse(const fs::path& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}
fs::path contained(const fs::path& root, const fs::path& candidate) {
    const auto resolved = fs::weakly_canonical(candidate);
    if (!inside(root, resolved)) throw std::runtime_error("Update storage cannot leave its owned directory.");
    auto cursor = root;
    const auto relative = candidate.lexically_relative(root);
    if (relative.empty() || relative.is_absolute()) throw std::runtime_error("Invalid update storage path.");
    for (const auto& component : relative) {
        if (component == L"..") throw std::runtime_error("Update paths cannot traverse directories.");
        cursor /= component;
        if (reparse(cursor)) throw std::runtime_error("Update files cannot use reparse points.");
    }
    return resolved;
}
std::wstring volume(const fs::path& path) {
    wchar_t mount[32768]{}, name[128]{};
    if (!GetVolumePathNameW(path.c_str(), mount, static_cast<DWORD>(std::size(mount))) ||
        !GetVolumeNameForVolumeMountPointW(mount, name, static_cast<DWORD>(std::size(name))))
        throw std::runtime_error("The updater could not identify the physical project drive.");
    return name;
}
std::wstring uuid() {
    GUID value{}; if (FAILED(CoCreateGuid(&value))) throw std::runtime_error("An update staging identifier could not be created.");
    wchar_t text[40]{}; StringFromGUID2(value, text, 40); return std::wstring(text + 1, 36);
}
std::string read(const fs::path& path, std::uint64_t limit = jsonLimit) {
    if (!fs::is_regular_file(path)) throw std::runtime_error("An update file is missing.");
    const auto size = fs::file_size(path);
    if (size > limit) throw std::runtime_error("An update file exceeds its size limit.");
    std::string bytes(static_cast<std::size_t>(size), '\0');
    std::ifstream stream(path, std::ios::binary);
    if (!stream || (size && !stream.read(bytes.data(), static_cast<std::streamsize>(size)))) throw std::runtime_error("An update file could not be read completely.");
    return bytes;
}
void atomicWrite(const fs::path& root, const fs::path& path, const std::uint8_t* bytes, std::size_t size) {
    const auto destination = contained(root, path);
    const auto temporary = contained(root, destination.parent_path() / (L".pending-" + uuid()));
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("The update could not be staged on its physical project drive.");
    bool success = true; std::size_t offset = 0;
    while (offset < size) {
        const auto count = static_cast<DWORD>((std::min)(size - offset, static_cast<std::size_t>(1024 * 1024))); DWORD written = 0;
        if (!WriteFile(file, bytes + offset, count, &written, nullptr) || written != count) { success = false; break; }
        offset += written;
    }
    if (success) success = FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    if (!success || !MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str()); throw std::runtime_error("The update could not be committed; previous pending files were retained.");
    }
}
void atomicWrite(const fs::path& root, const fs::path& path, const std::string& bytes) {
    atomicWrite(root, path, reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
}
JsonObject object(const std::string& document) {
    if (document.empty() || document.size() > jsonLimit) throw std::runtime_error("Update metadata is empty or too large.");
    return JsonObject::Parse(wide(document));
}
std::string string(const JsonObject& value, const wchar_t* key) {
    if (!value.HasKey(key) || value.GetNamedValue(key).ValueType() != JsonValueType::String) throw std::runtime_error("Update metadata requires a string field.");
    return narrow(value.GetNamedString(key).c_str());
}
std::uint64_t integer(const JsonObject& value, const wchar_t* key) {
    if (!value.HasKey(key) || value.GetNamedValue(key).ValueType() != JsonValueType::Number) throw std::runtime_error("Update metadata requires an integer field.");
    const double number = value.GetNamedNumber(key);
    if (!std::isfinite(number) || number < 0 || number > 9007199254740991.0 || std::floor(number) != number) throw std::runtime_error("Update metadata contains an invalid integer.");
    return static_cast<std::uint64_t>(number);
}
std::array<std::uint32_t, 3> version(const std::string& value) {
    if (value.empty() || value.size() > 40) throw std::runtime_error("Expected a stable semantic version such as 0.2.0.");
    std::array<std::uint32_t, 3> result{}; std::size_t position = 0;
    for (unsigned component = 0; component < 3; ++component) {
        const auto begin = position; std::uint64_t number = 0;
        while (position < value.size() && value[position] >= '0' && value[position] <= '9') {
            number = number * 10 + static_cast<unsigned>(value[position++] - '0');
            if (number > 2147483647) throw std::runtime_error("A semantic version component is too large.");
        }
        if (begin == position || (position - begin > 1 && value[begin] == '0') || (component < 2 && (position >= value.size() || value[position++] != '.')))
            throw std::runtime_error("Expected a stable semantic version such as 0.2.0.");
        result[component] = static_cast<std::uint32_t>(number);
    }
    if (position != value.size()) throw std::runtime_error("Prerelease or nonstandard update versions are not accepted.");
    return result;
}
bool assetName(const std::string& name) {
    return !name.empty() && name.size() <= 180 && name != "." && name != ".." &&
        std::all_of(name.begin(), name.end(), [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'; });
}
bool allowedFile(const std::string& path) { return std::find(distribution.begin(), distribution.end(), path) != distribution.end(); }
const Asset& asset(const Release& release, const std::string& name) {
    const auto found = std::find_if(release.assets.begin(), release.assets.end(), [&](const Asset& value) { return value.name == name; });
    if (found == release.assets.end()) throw std::runtime_error("The update manifest references a file outside its GitHub release.");
    return *found;
}
void validRelease(const Release& release) {
    version(release.version);
    if (release.tag != release.version && release.tag != "v" + release.version) throw std::runtime_error("The update tag does not match its stable version.");
    if (release.releaseUrl != std::string(repository) + "releases/tag/" + release.tag || release.assets.empty() || release.assets.size() > 100) throw std::runtime_error("The update does not identify an official release.");
    std::set<std::string> names;
    for (const auto& value : release.assets) {
        if (!assetName(value.name) || !names.insert(value.name).second || !value.bytes || value.bytes > 9007199254740991ull ||
            value.url != std::string(repository) + "releases/download/" + release.tag + "/" + value.name)
            throw std::runtime_error("An update asset URL is not bound to this official release.");
    }
    const auto& manifest = asset(release, manifestAssetName);
    if (manifest.bytes > jsonLimit || release.manifestAssetUrl != manifest.url) throw std::runtime_error("The release manifest asset is invalid.");
}
JsonObject releaseJson(const Release& release) {
    JsonObject value; value.Insert(L"version", JsonValue::CreateStringValue(wide(release.version))); value.Insert(L"tag", JsonValue::CreateStringValue(wide(release.tag)));
    value.Insert(L"manifestAssetUrl", JsonValue::CreateStringValue(wide(release.manifestAssetUrl))); value.Insert(L"releaseUrl", JsonValue::CreateStringValue(wide(release.releaseUrl)));
    JsonArray assets;
    for (const auto& item : release.assets) { JsonObject a; a.Insert(L"name", JsonValue::CreateStringValue(wide(item.name))); a.Insert(L"url", JsonValue::CreateStringValue(wide(item.url))); a.Insert(L"bytes", JsonValue::CreateNumberValue(static_cast<double>(item.bytes))); assets.Append(a); }
    value.Insert(L"assets", assets); return value;
}
Release storedRelease(const JsonObject& value) {
    Release release; release.version = string(value, L"version"); release.tag = string(value, L"tag"); release.manifestAssetUrl = string(value, L"manifestAssetUrl"); release.releaseUrl = string(value, L"releaseUrl");
    const auto assets = value.GetNamedArray(L"assets");
    if (assets.Size() > 100) throw std::runtime_error("Too many release assets.");
    for (const auto& item : assets) { const auto a = item.GetObject(); release.assets.push_back({ string(a,L"name"), string(a,L"url"), integer(a,L"bytes") }); }
    validRelease(release); return release;
}
struct Internet {
    HINTERNET handle = nullptr;
    explicit Internet(HINTERNET value) : handle(value) { if (!handle) throw std::runtime_error("The Windows HTTPS update connection could not be created."); }
    ~Internet() { WinHttpCloseHandle(handle); }
    Internet(const Internet&) = delete;
};
struct Url { std::wstring host, target; INTERNET_PORT port = 0; };
Url trustedUrl(const std::string& address) {
    if (address.size() > 16384 || address.find('#') != std::string::npos) throw std::runtime_error("Invalid update HTTPS URL.");
    const auto text = wide(address); URL_COMPONENTS parts{}; parts.dwStructSize = sizeof(parts);
    parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = parts.dwUserNameLength = parts.dwPasswordLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(text.c_str(), static_cast<DWORD>(text.size()), 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS || parts.nPort != INTERNET_DEFAULT_HTTPS_PORT || parts.dwUserNameLength || parts.dwPasswordLength)
        throw std::runtime_error("Updates require a trusted HTTPS connection.");
    Url result; result.host.assign(parts.lpszHostName, parts.dwHostNameLength); result.target.assign(parts.lpszUrlPath, parts.dwUrlPathLength); result.port = parts.nPort;
    if (parts.dwExtraInfoLength) result.target.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (result.host != L"api.github.com" && result.host != L"github.com" && result.host != L"release-assets.githubusercontent.com" && result.host != L"objects.githubusercontent.com")
        throw std::runtime_error("The update redirect left the trusted GitHub hosts.");
    if (result.host == L"api.github.com" && address != releaseEndpoint) throw std::runtime_error("Unexpected GitHub API update endpoint.");
    if (result.host == L"github.com" && result.target.rfind(L"/Ludoonus/BetterPhoenix/releases/download/", 0) != 0) throw std::runtime_error("The update URL left the official repository.");
    return result;
}
HttpResponse download(const std::string& initial, std::uint64_t limit, const std::shared_ptr<std::atomic<bool>>& cancelled) {
    checkCancelled(cancelled);
    Internet session(WinHttpOpen(L"BetterPhoenix native updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!WinHttpSetTimeouts(session.handle, 3000, 2000, 2000, 2000)) throw std::runtime_error("HTTPS update timeouts could not be set.");
    std::string address = initial; const auto deadline = GetTickCount64() + 60000;
    for (unsigned redirect = 0; redirect <= 5; ++redirect) {
        checkCancelled(cancelled);
        if (GetTickCount64() >= deadline) throw std::runtime_error("The update download timed out.");
        const auto url = trustedUrl(address);
        Internet connection(WinHttpConnect(session.handle, url.host.c_str(), url.port, 0));
        Internet request(WinHttpOpenRequest(connection.handle, L"GET", url.target.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy))) throw std::runtime_error("HTTPS redirect validation could not be enabled.");
        constexpr wchar_t headers[] = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
        if (!WinHttpSendRequest(request.handle, headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
            checkCancelled(cancelled);
            throw std::runtime_error("The official update service could not be reached over HTTPS.");
        }
        checkCancelled(cancelled);
        if (!WinHttpReceiveResponse(request.handle, nullptr)) {
            checkCancelled(cancelled);
            throw std::runtime_error("The official update service did not respond over HTTPS.");
        }
        checkCancelled(cancelled);
        DWORD status = 0, bytes = sizeof(status);
        if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX)) throw std::runtime_error("The update HTTP status could not be read.");
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            checkCancelled(cancelled);
            if (redirect == 5) throw std::runtime_error("The update service redirected too many times.");
            bytes = 0; WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &bytes, WINHTTP_NO_HEADER_INDEX);
            if (!bytes || bytes > 32768) throw std::runtime_error("The update redirect is invalid.");
            std::wstring location(bytes / sizeof(wchar_t), L'\0');
            if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, location.data(), &bytes, WINHTTP_NO_HEADER_INDEX)) throw std::runtime_error("The update redirect could not be read.");
            while (!location.empty() && location.back() == L'\0') location.pop_back();
            if (location.rfind(L"/", 0) == 0 && location.rfind(L"//", 0) != 0) location = L"https://" + url.host + location;
            address = narrow(location); trustedUrl(address); continue;
        }
        HttpResponse response; response.status = status;
        for (;;) {
            checkCancelled(cancelled);
            if (GetTickCount64() >= deadline) throw std::runtime_error("The update download timed out.");
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request.handle, &available)) { checkCancelled(cancelled); throw std::runtime_error("The update response was interrupted."); }
            checkCancelled(cancelled);
            if (!available) return response;
            if (response.body.size() + static_cast<std::uint64_t>(available) > limit) throw std::runtime_error("The update download exceeds its declared size limit.");
            const auto offset = response.body.size(); response.body.resize(offset + available); DWORD received = 0;
            if (!WinHttpReadData(request.handle, response.body.data() + offset, available, &received) || !received) { checkCancelled(cancelled); throw std::runtime_error("The update download was incomplete."); }
            checkCancelled(cancelled);
            response.body.resize(offset + received);
        }
    }
    throw std::runtime_error("The update download could not be completed.");
}
std::string body(const HttpResponse& response) { return std::string(response.body.begin(), response.body.end()); }
}

int compareVersions(const std::string& left, const std::string& right) { const auto a = version(left), b = version(right); return a < b ? -1 : a > b ? 1 : 0; }
CheckResult parseRelease(unsigned httpStatus, const std::string& document, const std::string& currentVersion) {
    version(currentVersion);
    if (httpStatus == 404) return { State::NoRelease, {}, L"No published stable update is available." };
    if (httpStatus != 200) throw std::runtime_error("GitHub could not check for updates. Try again later.");
    return jsonCall([&] {
        const auto value = object(document);
        if (!value.HasKey(L"draft") || value.GetNamedValue(L"draft").ValueType() != JsonValueType::Boolean || value.GetNamedBoolean(L"draft") ||
            !value.HasKey(L"prerelease") || value.GetNamedValue(L"prerelease").ValueType() != JsonValueType::Boolean || value.GetNamedBoolean(L"prerelease")) throw std::runtime_error("Only published stable updates are supported.");
        Release release; release.tag = string(value,L"tag_name"); release.version = release.tag.rfind("v",0) == 0 ? release.tag.substr(1) : release.tag;
        release.releaseUrl = string(value,L"html_url"); const auto assets = value.GetNamedArray(L"assets");
        if (assets.Size() > 100) throw std::runtime_error("Too many release assets.");
        for (const auto& item : assets) { const auto a = item.GetObject(); release.assets.push_back({ string(a,L"name"),string(a,L"browser_download_url"),integer(a,L"size") }); }
        release.manifestAssetUrl = asset(release, manifestAssetName).url; validRelease(release);
        const bool newer = compareVersions(release.version,currentVersion) > 0;
        return CheckResult{ newer ? State::Available : State::UpToDate, release, newer ? L"A verified update can be downloaded." : L"You are using the latest published version." };
    });
}
Manifest parseManifest(const std::string& document, const Release& release) {
    validRelease(release);
    return jsonCall([&] {
        const auto value = object(document);
        if (integer(value,L"schemaVersion") != 1) throw std::runtime_error("Unsupported update manifest version.");
        Manifest manifest; manifest.version = string(value,L"version"); manifest.platform = string(value,L"platform");
        if (manifest.version != release.version || manifest.platform != "windows-x64") throw std::runtime_error("The update version or platform does not match this release.");
        const auto files = value.GetNamedArray(L"files");
        if (files.Size() != distribution.size()) throw std::runtime_error("The update must contain the complete eight-file distribution.");
        std::set<std::string> paths, assets; std::uint64_t total = 0;
        for (const auto& item : files) {
            const auto f = item.GetObject(); File file{ string(f,L"path"),string(f,L"asset"),integer(f,L"bytes"),string(f,L"sha256") };
            if (!allowedFile(file.path) || !paths.insert(file.path).second || !assetName(file.asset) || !assets.insert(file.asset).second ||
                !file.bytes || file.bytes > fileLimit || file.sha256.size() != 64 || !std::all_of(file.sha256.begin(),file.sha256.end(),[](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); })) throw std::runtime_error("The update manifest contains an unsafe file or hash.");
            const auto& source = asset(release,file.asset);
            if (source.bytes != file.bytes) throw std::runtime_error("An update size disagrees with the bound GitHub release asset.");
            total += file.bytes; if (total > totalLimit) throw std::runtime_error("The complete update exceeds its size limit.");
            manifest.files.push_back(std::move(file));
        }
        return manifest;
    });
}
fs::path validateInstallPath(const fs::path& installRoot, const std::string& relative) {
    if (!allowedFile(relative)) throw std::runtime_error("Updates may replace only the fixed distribution files.");
    const auto root = fs::canonical(installRoot);
    if (!fs::is_directory(root)) throw std::runtime_error("The update install directory is invalid.");
    return contained(root, root / wide(relative));
}
void verifyFile(const fs::path& path, const File& expected) {
    if (reparse(path) || !fs::is_regular_file(path) || fs::file_size(path) != expected.bytes || !expected.bytes || expected.bytes > fileLimit) throw std::runtime_error("A staged update file has an invalid size or path.");
    BCRYPT_ALG_HANDLE algorithm = nullptr; BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0) < 0) throw std::runtime_error("Windows SHA-256 is unavailable.");
    try {
        if (BCryptCreateHash(algorithm,&hash,nullptr,0,nullptr,0,0) < 0) throw std::runtime_error("The update hash could not be initialized.");
        std::ifstream stream(path,std::ios::binary); std::array<char,64 * 1024> buffer{}; std::uint64_t readBytes = 0;
        while (stream) { stream.read(buffer.data(),buffer.size()); const auto count = stream.gcount(); if (count > 0) { readBytes += static_cast<std::uint64_t>(count); if (readBytes > expected.bytes) throw std::runtime_error("The staged update grew during verification."); if (BCryptHashData(hash,reinterpret_cast<PUCHAR>(buffer.data()),static_cast<ULONG>(count),0) < 0) throw std::runtime_error("The update hash could not be calculated."); } }
        if (stream.bad() || readBytes != expected.bytes) throw std::runtime_error("The staged update could not be read completely.");
        std::array<BYTE,32> digest{}; if (BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0) < 0) throw std::runtime_error("The update hash could not be completed.");
        std::ostringstream text; for (BYTE b : digest) text << std::hex << std::setfill('0') << std::setw(2) << static_cast<unsigned>(b);
        if (text.str() != expected.sha256) throw std::runtime_error("The update SHA-256 verification failed. The previous pending update was retained.");
        BCryptDestroyHash(hash); hash = nullptr; BCryptCloseAlgorithmProvider(algorithm,0); algorithm = nullptr;
    } catch (...) { if (hash) BCryptDestroyHash(hash); if (algorithm) BCryptCloseAlgorithmProvider(algorithm,0); throw; }
}
Manager::Manager(fs::path workspace, fs::path installRoot, std::string currentVersion, Fetch fetch)
    : workspace_(fs::canonical(workspace)), installRoot_(fs::canonical(installRoot)), currentVersion_(std::move(currentVersion)), fetch_(std::move(fetch)) {
    version(currentVersion_);
    if (!fs::is_directory(workspace_) || !fs::is_directory(installRoot_) || volume(workspace_) != volume(installRoot_)) throw std::runtime_error("Update staging and installation must stay on the same physical project drive.");
    storage_ = contained(workspace_,workspace_ / L".local" / L"updates");
    if (!fetch_) fetch_ = [cancelled = cancelled_](const std::string& address, std::uint64_t limit) { return download(address,limit,cancelled); };
}
void Manager::cancel() noexcept { if (cancelled_) cancelled_->store(true,std::memory_order_release); }
Settings Manager::settings() const {
    const auto file = contained(storage_,storage_ / L"settings.json");
    if (!fs::exists(file)) return {};
    return jsonCall([&] { const auto value = object(read(file)); if (integer(value,L"schemaVersion") != 1 || !value.HasKey(L"automatic") || value.GetNamedValue(L"automatic").ValueType() != JsonValueType::Boolean) throw std::runtime_error("Updater preferences are invalid."); return Settings{value.GetNamedBoolean(L"automatic"),integer(value,L"lastCheckUnixMs")}; });
}
void Manager::saveSettings(const Settings& settings) const {
    checkCancelled(cancelled_);
    if (settings.lastCheckUnixMs > 9007199254740991ull) throw std::runtime_error("The update check timestamp is invalid.");
    jsonCall([&] { contained(workspace_,storage_); fs::create_directories(storage_); JsonObject value;
        value.Insert(L"schemaVersion",JsonValue::CreateNumberValue(1)); value.Insert(L"automatic",JsonValue::CreateBooleanValue(settings.automatic)); value.Insert(L"lastCheckUnixMs",JsonValue::CreateNumberValue(static_cast<double>(settings.lastCheckUnixMs)));
        atomicWrite(storage_,storage_ / L"settings.json",narrow(value.Stringify().c_str())); });
}
bool Manager::due(std::uint64_t timestamp) const { const auto preferences = settings(); if (!timestamp) timestamp = now(); return preferences.automatic && (!preferences.lastCheckUnixMs || timestamp >= preferences.lastCheckUnixMs + daily || preferences.lastCheckUnixMs > timestamp + 5 * 60 * 1000); }
CheckResult Manager::check() const {
    checkCancelled(cancelled_);
    auto preferences = settings(); preferences.lastCheckUnixMs = now(); saveSettings(preferences);
    const auto response = fetch_(releaseEndpoint,jsonLimit);
    checkCancelled(cancelled_);
    if (response.body.size() > jsonLimit) throw std::runtime_error("The release response exceeds its size limit.");
    return parseRelease(response.status,body(response),currentVersion_);
}
Pending Manager::stage(const Release& release) const {
    checkCancelled(cancelled_);
    validRelease(release);
    if (compareVersions(release.version,currentVersion_) <= 0) throw std::runtime_error("Only a newer stable release can be staged.");
    const auto& manifestAsset = asset(release,manifestAssetName);
    const auto downloaded = fetch_(manifestAsset.url,manifestAsset.bytes);
    checkCancelled(cancelled_);
    if (downloaded.status != 200 || downloaded.body.size() != manifestAsset.bytes) throw std::runtime_error("The release manifest download was incomplete.");
    const auto document = body(downloaded); const auto manifest = parseManifest(document,release);
    std::uint64_t total = 0; for (const auto& f : manifest.files) { validateInstallPath(installRoot_,f.path); total += f.bytes; }
    if (fs::space(workspace_).available < total + 8 * 1024 * 1024) throw std::runtime_error("The project drive needs more free space to stage this update.");
    contained(workspace_,storage_); fs::create_directories(storage_);
    const auto staging = contained(storage_,storage_ / (L"stage-" + uuid()));
    if (!fs::create_directory(staging)) throw std::runtime_error("The unique update staging folder could not be created.");
    try {
        Pending pending{release.version,installRoot_,staging,staging / L"manifest.json",manifest.files};
        for (const auto& f : manifest.files) {
            checkCancelled(cancelled_);
            const auto response = fetch_(asset(release,f.asset).url,f.bytes);
            checkCancelled(cancelled_);
            if (response.status != 200 || response.body.size() != f.bytes) throw std::runtime_error("A release asset download was incomplete.");
            const auto target = contained(staging,staging / wide(f.path));
            atomicWrite(staging,target,response.body.data(),response.body.size()); verifyFile(target,f);
            checkCancelled(cancelled_);
        }
        checkCancelled(cancelled_);
        atomicWrite(staging,pending.manifestFile,document);
        jsonCall([&] { JsonObject value;
            value.Insert(L"schemaVersion",JsonValue::CreateNumberValue(1)); value.Insert(L"version",JsonValue::CreateStringValue(wide(release.version))); value.Insert(L"platform",JsonValue::CreateStringValue(L"windows-x64"));
            value.Insert(L"installRoot",JsonValue::CreateStringValue(installRoot_.wstring())); value.Insert(L"stageDirectory",JsonValue::CreateStringValue(staging.wstring())); value.Insert(L"manifestFile",JsonValue::CreateStringValue(pending.manifestFile.wstring()));
            value.Insert(L"release",releaseJson(release)); value.Insert(L"files",object(document).GetNamedArray(L"files"));
            checkCancelled(cancelled_);
            atomicWrite(storage_,storage_ / L"pending.json",narrow(value.Stringify().c_str())); });
        return pending;
    } catch (...) {
        try { const auto physical = contained(storage_,staging); if (physical.parent_path() == storage_ && physical.filename().wstring().rfind(L"stage-",0) == 0) fs::remove_all(physical); } catch (...) {}
        throw;
    }
}
// The detached copy is still executing while it checks the new window.
// Wait on the update worker before inspecting pending.json so the helper
// can finish deleting its stage without racing the new manager's reads.
void Manager::finishRestart() const noexcept {
    try {
        if (!fs::exists(contained(workspace_, storage_ / L"pending.json"))) return;
        const auto receipt = [&] {
            return jsonCall([&] { return object(read(contained(workspace_, storage_ / L"apply-last.json"))); });
        };
        const auto matches = [&](const JsonObject& row) {
            return integer(row, L"schemaVersion") == 1 && string(row, L"version") == currentVersion_ &&
                equal(wide(string(row, L"installRoot")), installRoot_) && row.GetNamedBoolean(L"installedHashesVerified");
        };
        const auto start = receipt();
        if (!matches(start) || string(start, L"phase") != "starting") return;
        const auto pid = integer(start, L"helperPid");
        if (!pid || pid > MAXDWORD || pid == GetCurrentProcessId()) return;
        using Owned = std::unique_ptr<void, decltype(&CloseHandle)>;
        Owned process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, static_cast<DWORD>(pid)), CloseHandle);
        std::wstring image(32768, L'\0');
        DWORD length = static_cast<DWORD>(image.size());
        if (!process || !QueryFullProcessImageNameW(process.get(), 0, image.data(), &length)) return;
        image.resize(length);
        const auto path = contained(workspace_, image);
        const auto name = path.filename().wstring();
        if (!equal(path.parent_path(), storage_) || name.size() != 47 || !name.starts_with(L"runner-") ||
            !name.ends_with(L".exe")) return;
        GUID id{};
        if (FAILED(CLSIDFromString((L"{" + name.substr(7, 36) + L"}").c_str(), &id))) return;

        // Pin the running file's identity. Never sweep by filename, follow a
        // redirect, or delete a replacement that appeared after the exit.
        const auto open = [&](DWORD access) {
            HANDLE file = CreateFileW(path.c_str(), access | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_DELETE,
                nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            return Owned(file == INVALID_HANDLE_VALUE ? nullptr : file, CloseHandle);
        };
        auto original = open(0);
        BY_HANDLE_FILE_INFORMATION before{}, after{};
        if (!original || !GetFileInformationByHandle(original.get(), &before) ||
            before.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return;
        for (unsigned n = 0; n < 80; ++n) {
            if (cancelled_->load()) return;
            const auto result = WaitForSingleObject(process.get(), 100);
            if (result == WAIT_OBJECT_0) break;
            if (result != WAIT_TIMEOUT) return;
        }
        if (WaitForSingleObject(process.get(), 0) != WAIT_OBJECT_0) return;
        const auto end = receipt();
        if (!matches(end) || string(end, L"phase") != "complete" ||
            integer(end, L"helperPid") != pid || integer(end, L"guiPid") != GetCurrentProcessId()) return;
        auto file = open(DELETE);
        if (!file || !GetFileInformationByHandle(file.get(), &after) || after.nNumberOfLinks != 1 ||
            before.dwVolumeSerialNumber != after.dwVolumeSerialNumber ||
            before.nFileIndexHigh != after.nFileIndexHigh || before.nFileIndexLow != after.nFileIndexLow) return;
        FILE_DISPOSITION_INFO remove{TRUE};
        SetFileInformationByHandle(file.get(), FileDispositionInfo, &remove, sizeof(remove));
    } catch (...) {
        // A stale receipt or locked runner must never prevent manager startup.
    }
}
std::optional<Pending> Manager::pending() const {
    checkCancelled(cancelled_);
    const auto path = contained(storage_,storage_ / L"pending.json");
    if (!fs::exists(path)) return std::nullopt;
    return jsonCall([&]() -> std::optional<Pending> {
        const auto value = object(read(path));
        if (integer(value,L"schemaVersion") != 1 || string(value,L"platform") != "windows-x64") throw std::runtime_error("Pending update metadata is unsupported.");
        const auto release = storedRelease(value.GetNamedObject(L"release"));
        if (string(value,L"version") != release.version) throw std::runtime_error("The pending update version does not match its release.");
        const bool alreadyInstalledVersion = compareVersions(release.version,currentVersion_) <= 0;
        const auto destination = fs::canonical(wide(string(value,L"installRoot")));
        if (!equal(destination,installRoot_)) throw std::runtime_error("The pending update belongs to another installation.");
        const auto staging = contained(storage_,fs::path(wide(string(value,L"stageDirectory"))));
        if (staging.parent_path() != storage_ || staging.filename().wstring().rfind(L"stage-",0) != 0 || !fs::is_directory(staging)) throw std::runtime_error("The pending update stage is invalid.");
        const auto manifestPath = contained(staging,fs::path(wide(string(value,L"manifestFile"))));
        if (!equal(manifestPath,staging / L"manifest.json")) throw std::runtime_error("The pending manifest path is invalid.");
        const auto manifest = parseManifest(read(manifestPath),release);
        for (const auto& file : manifest.files) { checkCancelled(cancelled_); validateInstallPath(installRoot_,file.path); verifyFile(contained(staging,staging / wide(file.path)),file); }
        if (alreadyInstalledVersion) {
            // The helper keeps the marker until the new GUI proves startup.
            // Recognize that narrow transaction window only after both staged
            // and installed bytes independently match the complete manifest.
            for (const auto& file : manifest.files) { checkCancelled(cancelled_); verifyFile(validateInstallPath(installRoot_,file.path),file); }
            checkCancelled(cancelled_);
            return std::nullopt;
        }
        checkCancelled(cancelled_);
        return Pending{release.version,installRoot_,staging,manifestPath,manifest.files};
    });
}
}
