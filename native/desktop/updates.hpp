// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace bp::updates {
namespace fs = std::filesystem;
inline constexpr const char* releaseEndpoint = "https://api.github.com/repos/Ludoonus/BetterPhoenix/releases/latest";
inline constexpr const char* manifestAssetName = "betterphoenix-update.json";
struct Settings { bool automatic = true; std::uint64_t lastCheckUnixMs = 0; };
struct Asset { std::string name, url; std::uint64_t bytes = 0; };
struct Release { std::string version, tag, manifestAssetUrl, releaseUrl; std::vector<Asset> assets; };
enum class State { NoRelease, UpToDate, Available };
struct CheckResult { State state = State::NoRelease; Release release; std::wstring message; };
struct File { std::string path, asset; std::uint64_t bytes = 0; std::string sha256; };
struct Manifest { unsigned schemaVersion = 1; std::string version, platform = "windows-x64"; std::vector<File> files; };
struct Pending {
    std::string version;
    fs::path installRoot, stageDirectory, manifestFile;
    std::vector<File> files;
};
// Injectable bounded transport is for offline tests; production uses WinHTTP.
struct HttpResponse { unsigned status = 0; std::vector<std::uint8_t> body; };
using Fetch = std::function<HttpResponse(const std::string&, std::uint64_t)>;
int compareVersions(const std::string& left, const std::string& right);
CheckResult parseRelease(unsigned httpStatus, const std::string& document, const std::string& currentVersion);
Manifest parseManifest(const std::string& document, const Release& release);
fs::path validateInstallPath(const fs::path& installRoot, const std::string& relative);
void verifyFile(const fs::path& path, const File& expected);
// All I/O methods are synchronous: call check/stage/pending on the UI worker.
// Only the eight fixed distribution files are writable by the updater.
class Manager {
public:
    Manager(fs::path workspace, fs::path installRoot, std::string currentVersion, Fetch fetch = {});
    Settings settings() const;
    void saveSettings(const Settings&) const;
    bool due(std::uint64_t nowUnixMs = 0) const;
    CheckResult check() const;
    Pending stage(const Release&) const;
    std::optional<Pending> pending() const;
    void finishRestart() const noexcept;
    // Permanent for this instance; request before joining the updater on app close.
    void cancel() noexcept;
private:
    fs::path workspace_, installRoot_, storage_;
    std::string currentVersion_;
    Fetch fetch_;
    std::shared_ptr<std::atomic<bool>> cancelled_ = std::make_shared<std::atomic<bool>>(false);
};
}
