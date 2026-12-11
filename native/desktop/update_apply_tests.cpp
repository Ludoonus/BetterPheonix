// SPDX-License-Identifier: Apache-2.0
// Compile this console TU with updates.cpp, not update_apply.cpp separately.
// It exercises the production file transaction; no child process is started.
#include "update_apply.cpp"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>

namespace {
unsigned testChecks = 0;
const char* testCheckpoint = "entry";
void testTrace(const char* phase) { testCheckpoint = phase; std::cerr << "CHECKPOINT: " << phase << std::endl; }
LONG WINAPI testUnhandled(EXCEPTION_POINTERS* fault) {
    char message[512]{};
    const auto address = reinterpret_cast<std::uintptr_t>(fault->ExceptionRecord->ExceptionAddress);
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const int length = std::snprintf(message,sizeof(message),"CRASH: checkpoint=%s code=%08lX address=%p module=%p offset=%llx\r\n",testCheckpoint,static_cast<unsigned long>(fault->ExceptionRecord->ExceptionCode),fault->ExceptionRecord->ExceptionAddress,reinterpret_cast<void*>(base),static_cast<unsigned long long>(address-base));
    if (length > 0) { DWORD written = 0; WriteFile(GetStdHandle(STD_ERROR_HANDLE),message,static_cast<DWORD>((std::min)(static_cast<std::size_t>(length),sizeof(message)-1)),&written,nullptr); }
    return EXCEPTION_CONTINUE_SEARCH;
}
void testRequire(bool condition, const std::string& message) {
    ++testChecks; if (!condition) throw std::runtime_error(message);
}
template<class Action> std::string testRejects(Action action, const std::string& message) {
    try { action(); }
    catch (const std::exception& error) { testRequire(*error.what() != '\0',message + ": error must be actionable"); return error.what(); }
    throw std::runtime_error(message + ": operation unexpectedly succeeded");
}
void testWrite(const fs::path& path, const std::string& value) {
    fs::create_directories(path.parent_path()); std::ofstream stream(path,std::ios::binary | std::ios::trunc);
    if (!stream || !stream.write(value.data(),static_cast<std::streamsize>(value.size()))) throw std::runtime_error("Could not write isolated updater apply fixture.");
}
std::string testRead(const fs::path& path) {
    std::ifstream stream(path,std::ios::binary); if (!stream) throw std::runtime_error("Could not read isolated updater apply fixture.");
    return std::string(std::istreambuf_iterator<char>(stream),{});
}
bp::updates::HttpResponse testResponse(const std::string& text) { return {200,std::vector<std::uint8_t>(text.begin(),text.end())}; }
struct ApplyFixture {
    Options options;
    fs::path storage;
    std::unique_ptr<bp::updates::Manager> manager;
    Pending pending;
    Receipt receipt;
    std::string marker;
    std::map<std::wstring,std::string> userFiles;
    std::map<std::string,std::string> originals;
    unsigned fetches = 0;
    explicit ApplyFixture(const fs::path& root, bool missingNotice = false) {
        options.workspace = root/L"w"; options.install = root/L"i";
        fs::create_directories(options.workspace); fs::create_directories(options.install);
        for (const auto* name : distribution) {
            if (missingNotice && std::string(name) == "NOTICE-BetterPhoenix.txt") continue;
            const auto text = std::string("original:")+name; originals[name] = text; testWrite(options.install/wide(name),text);
        }
        for (const auto& relative : {L".local/theme.json",L".local/native/config.json",L".local/native/status.json",L"assets/personal.png",L"themes/custom.theme.css",L"source-sentinel.cpp"}) {
            const auto file = options.workspace/relative; const auto text = std::string("user-owned:")+utf8(relative); testWrite(file,text); userFiles[file.wstring()] = text;
        }
        const auto extra = options.install/L"custom.plugin.dll"; testWrite(extra,"unmanaged installation file"); userFiles[extra.wstring()] = "unmanaged installation file";
        constexpr const char* hash = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        bp::updates::Release release;
        release.version = "0.2.0"; release.tag = "v0.2.0"; release.releaseUrl = "https://github.com/Ludoonus/BetterPhoenix/releases/tag/v0.2.0";
        const std::string base = "https://github.com/Ludoonus/BetterPhoenix/releases/download/v0.2.0/";
        release.manifestAssetUrl = base+bp::updates::manifestAssetName;
        std::ostringstream json; json << "{\"schemaVersion\":1,\"version\":\"0.2.0\",\"platform\":\"windows-x64\",\"files\":[";
        bool comma = false;
        for (const auto* name : distribution) {
            const auto asset = std::string("windows-x64-")+name;
            if (comma) json << ','; comma = true;
            json << "{\"path\":" << escaped(name) << ",\"asset\":" << escaped(asset) << ",\"bytes\":3,\"sha256\":" << escaped(hash) << '}';
            release.assets.push_back({asset,base+asset,3});
        }
        json << "]}"; const auto manifest = json.str(); release.assets.push_back({bp::updates::manifestAssetName,release.manifestAssetUrl,static_cast<std::uint64_t>(manifest.size())});
        testTrace("fixture: creating manager");
        manager = std::make_unique<bp::updates::Manager>(options.workspace,options.install,"0.1.0",[this,release,manifest](const std::string& address,std::uint64_t limit) {
            ++fetches;
            if (address == release.manifestAssetUrl) { testRequire(limit == manifest.size(),"Offline manifest fetch must retain the declared size bound"); return testResponse(manifest); }
            const auto found = std::find_if(release.assets.begin(),release.assets.end(),[&](const bp::updates::Asset& value) { return value.url == address; });
            testRequire(found != release.assets.end() && limit == 3,"Offline fixture must reject every unbound transport request"); return testResponse("abc");
        });
        testTrace("fixture: staging in-memory release");
        const auto staged = manager->stage(release);
        testTrace("fixture: revalidating pending");
        const auto validated = manager->pending();
        testRequire(validated.has_value() && samePending(staged,*validated),"Transaction fixture must come from Manager.pending() integrity validation"); pending = *validated;
        storage = options.workspace/L".local"/L"updates"; marker = testRead(storage/L"pending.json");
        receipt.storage = storage; receipt.file = storage/(L"apply-"+uuid()+L".json"); receipt.install = options.install; receipt.stage = pending.stageDirectory; receipt.version = pending.version;
        testTrace("fixture: creating transaction directories");
        const auto id = uuid(); receipt.backup = ensureDirectory(storage,storage/(L"backup-"+id)); receipt.temporary = ensureDirectory(options.install,options.install/(L".betterphoenix-update-"+id));
        testTrace("fixture: ready");
        testRequire(fetches == 9,"Fixture stages exactly one manifest and eight assets through in-memory transport");
    }
    void requireOriginals() const {
        for (const auto* name : distribution) {
            const auto file = options.install/wide(name); const auto expected = originals.find(name);
            if (expected == originals.end()) testRequire(!fs::exists(file),"Rollback must remove a newly introduced distribution file");
            else testRequire(testRead(file) == expected->second,"Rollback must restore original distribution bytes: "+std::string(name));
        }
    }
    void requireUserFiles() const {
        for (const auto& item : userFiles) testRequire(testRead(fs::path(item.first)) == item.second,"Updater must preserve theme, wallpaper, profile, source and unmanaged installation data");
    }
    void requirePending() const {
        testRequire(testRead(storage/L"pending.json") == marker,"Pending marker must remain byte-identical before accepted GUI startup");
        testRequire(fs::is_directory(pending.stageDirectory) && testRead(pending.manifestFile).find("0.2.0") != std::string::npos,"Pending payload and manifest must remain available for retry");
    }
};
void testSuccessfulFileTransaction(const fs::path& root) {
    ApplyFixture f(root,true); bool verifiedCallback = false;
    testTrace("success: replacing distribution");
    replaceDistribution(f.options,f.storage,f.pending,f.receipt,[&] {
        testTrace("success: installed hashes callback");
        verifiedCallback = true;
        testRequire(f.receipt.installedHashesVerified,"Completion callback must run only after all installed hashes pass");
        testRequire(!canFinalize(f.receipt),"A successful file transaction alone must not grant GUI startup proof");
        for (const auto& file : f.pending.files) { bp::updates::verifyFile(f.options.install/wide(file.path),file); testRequire(testRead(f.options.install/wide(file.path)) == "abc","Successful transaction must install every staged file"); }
    },0);
    testTrace("success: verifying retained original/pending/user data");
    testRequire(verifiedCallback && f.receipt.startupProof == "not-attempted" && f.receipt.child == 0,"Offline file success must never fabricate a GUI child or startup proof");
    for (const auto& item : f.originals) testRequire(testRead(f.receipt.backup/wide(item.first)) == item.second,"Successful replacement must preserve original backup bytes until GUI startup");
    testRequire(!fs::exists(f.receipt.backup/L"NOTICE-BetterPhoenix.txt"),"A previously missing file must not invent an original backup");
    testRequire(f.manager->pending().has_value(),"File success must leave the validated pending update intact"); f.requirePending(); f.requireUserFiles();
}
void testStartupFailureRollback(const fs::path& root) {
    ApplyFixture f(root,true); bool reachedVerified = false;
    const auto error = testRejects([&] { replaceDistribution(f.options,f.storage,f.pending,f.receipt,[&] { reachedVerified = true; throw std::runtime_error("Simulated startup refusal after installed hash verification."); },0); },"Post-verification startup failure must rollback");
    testRequire(reachedVerified && error.find("Simulated startup refusal") != std::string::npos,"Rollback must preserve the actual startup failure reason");
    f.requireOriginals(); f.requirePending(); f.requireUserFiles();
    testRequire(f.receipt.phase == "rolled-back" && !f.receipt.installedHashesVerified && !canFinalize(f.receipt),"Rollback must revoke installed/startup evidence");
    testRequire(testRead(f.receipt.file).find("rolled-back") != std::string::npos && testRead(f.receipt.file).find("Simulated startup refusal") != std::string::npos,"Failure receipt must durably describe rollback and original error");
    testRequire(f.manager->pending().has_value(),"Rollback must retain a hash-valid payload for retry");
}
void testPartialPromotionRollback(const fs::path& root) {
    ApplyFixture f(root); const auto collision = f.receipt.backup/wide(f.pending.files.at(2).path); testWrite(collision,"preexisting backup collision"); bool callback = false;
    testRejects([&] { replaceDistribution(f.options,f.storage,f.pending,f.receipt,[&] { callback = true; },0); },"A backup rename failure after earlier promotions must rollback");
    testRequire(!callback,"Partial promotion cannot report installed success"); f.requireOriginals(); f.requirePending(); f.requireUserFiles();
    testRequire(testRead(collision) == "preexisting backup collision","Rollback must preserve a conflicting backup instead of replacing it");
    testRequire(f.receipt.phase == "rolled-back","Partial rename failure must restore the previous installation");
}
void testLockedBeforePayloadWrites(const fs::path& root) {
    ApplyFixture f(root); const auto target = f.options.install/L"phoenix-themes.dll";
    Handle locked(CreateFileW(target.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    testRequire(locked.valid(),"Fixture must hold a real distribution-file lock"); bool callback = false;
    const auto error = testRejects([&] { replaceDistribution(f.options,f.storage,f.pending,f.receipt,[&] { callback = true; },0); },"Locked distribution file must fail before payload writes");
    testRequire(!callback && error.find("phoenix-themes.dll") != std::string::npos,"Lock refusal must identify the blocked file without pretending completion");
    testRequire(fs::is_empty(f.receipt.temporary) && fs::is_empty(f.receipt.backup),"Lock refusal must precede any payload preparation or original rename");
    f.requireOriginals(); f.requirePending(); f.requireUserFiles();
}
void testTamperedCopyAndPathEscape(const fs::path& root) {
    ApplyFixture f(root); testWrite(f.pending.stageDirectory/L"betterphoenix-native.exe","abd"); bool callback = false;
    testRejects([&] { replaceDistribution(f.options,f.storage,f.pending,f.receipt,[&] { callback = true; },0); },"A same-size changed payload must fail its prepared-copy hash");
    testRequire(!callback && fs::is_empty(f.receipt.backup),"Prepared-copy hash failure must precede all original moves"); f.requireOriginals(); f.requirePending(); f.requireUserFiles();
    testRejects([&] { f.manager->pending(); },"Pending integrity must independently reject the changed staged bytes");
    testWrite(f.pending.stageDirectory/L"betterphoenix-native.exe","abc");
    testRejects([&] { guarded(f.storage,f.options.workspace/L"userdata.json"); },"Owned storage paths must reject physical escapes");
    testRejects([&] { bp::updates::validateInstallPath(f.options.install,"../userdata.json"); },"Distribution allowlist must independently reject traversal");
    ApplyFixture escapedFixture(root/L"escape"); auto unsafe = escapedFixture.pending; unsafe.files.front().path = "../userdata.json";
    testRejects([&] { replaceDistribution(escapedFixture.options,escapedFixture.storage,unsafe,escapedFixture.receipt,[] {},0); },"Actual replacement routine must reject a forged escaping file path");
    escapedFixture.requireOriginals(); escapedFixture.requirePending(); escapedFixture.requireUserFiles();
    testRequire(!fs::exists(escapedFixture.options.workspace/L"userdata.json") && fs::is_empty(escapedFixture.receipt.temporary),"Rejected escaping paths must create no payload file");
}
void testOwnershipAndProtection(const fs::path& root) {
    ApplyFixture f(root); auto owner = acquireApplyLock(f.storage);
    testRejects([&] { auto second = acquireApplyLock(f.storage); (void)second; },"Concurrent update owner must be rejected"); owner.reset(); auto next = acquireApplyLock(f.storage); testRequire(next.valid(),"Updater ownership must recover after the prior owner exits");
    const auto source = f.pending.stageDirectory/L"betterphoenix.exe"; auto protectedFile = protectFile(source);
    Handle writer(CreateFileW(source.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    testRequire(!writer.valid(),"Verified source pin must reject concurrent writes");
    testRequire(!DeleteFileW(source.c_str()),"Verified source pin must reject concurrent deletion"); protectedFile.reset();
    testRequire(f.manager->pending().has_value(),"Protection checks must leave staged hashes intact"); f.requireOriginals(); f.requirePending(); f.requireUserFiles();
}
void testArgumentsAndEvidence() {
    const std::wstring argument = L"C:\\A folder\\quoted\"name\\";
    const auto command = std::wstring(L"helper ")+quote(argument); int count = 0; auto* parsed = CommandLineToArgvW(command.c_str(),&count);
    const bool preserved = parsed && count == 2 && std::wstring(parsed[1]) == argument; if (parsed) LocalFree(parsed);
    testRequire(preserved,"Win32 argument quoting must preserve spaces, quotes and trailing backslashes");
    testRequire(identifier(uuid()) && !identifier(L"../runner.exe"),"Detached runner identifier must use the fixed GUID grammar");
    Receipt proof; proof.installedHashesVerified = true; testRequire(!canFinalize(proof),"Installed hashes without a launched GUI cannot clear pending");
    proof.child = 1; proof.startupProof = "not-attempted"; testRequire(!canFinalize(proof),"A PID alone must not count as accepted startup proof");
    proof.startupProof = "running-child-process"; proof.installedHashesVerified = false; testRequire(!canFinalize(proof),"Startup observation cannot substitute for installed hash verification");
}
} // namespace
int wmain(int argc, wchar_t** argv) {
    if (argc != 2) { std::cerr << "Usage: desktop-update-apply-tests <existing-isolated-project-test-workspace>\n"; return 2; }
    SetUnhandledExceptionFilter(testUnhandled);
    testTrace("entry: resolving fixture workspace");
    fs::path fixtureRoot;
    try {
        const auto workspace = physicalDirectory(fs::path(argv[1]));
        fixtureRoot = guarded(workspace,workspace/(L"ua-"+std::to_wstring(GetCurrentProcessId())+L"-"+uuid().substr(0,8)));
        // Keep the real production GUID staging/receipt names intact. Compact only
        // the enclosing test fixture so plain Win32 APIs stay below MAX_PATH.
        const auto longestTemporary = fixtureRoot/L"startup-rollback"/L"w"/L".local"/L"updates"/(L"stage-"+uuid())/(L".pending-"+uuid());
        if (longestTemporary.wstring().size() >= MAX_PATH) throw std::runtime_error("Updater apply fixture would exceed Win32 MAX_PATH ("+std::to_string(longestTemporary.wstring().size())+" characters). Choose a shorter project-local test output path.");
        testRequire(fs::create_directory(fixtureRoot),"Updater apply test root must be unique");
        testWrite(fixtureRoot/L".fixture-owner","BetterPhoenix offline updater apply fixture");
        testTrace("arguments and startup evidence"); testArgumentsAndEvidence();
        testTrace("successful file transaction"); testSuccessfulFileTransaction(fixtureRoot/L"success");
        testTrace("startup-failure rollback"); testStartupFailureRollback(fixtureRoot/L"startup-rollback");
        testTrace("partial-promotion rollback"); testPartialPromotionRollback(fixtureRoot/L"partial-rollback");
        testTrace("locked-file refusal"); testLockedBeforePayloadWrites(fixtureRoot/L"locked");
        testTrace("tampered file and path escape"); testTamperedCopyAndPathEscape(fixtureRoot/L"tampered");
        testTrace("ownership and source protection"); testOwnershipAndProtection(fixtureRoot/L"ownership");
        testTrace("verified fixture cleanup");
        const auto physical = fs::canonical(fixtureRoot);
        testRequire(equal(physical.parent_path(),workspace) && physical.filename().wstring().rfind(L"ua-",0) == 0 && testRead(physical/L".fixture-owner") == "BetterPhoenix offline updater apply fixture","Fixture cleanup must remain in the explicitly supplied physical workspace");
        for (const auto& entry : fs::recursive_directory_iterator(physical)) {
            const DWORD attributes = GetFileAttributesW(entry.path().c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) throw std::runtime_error("Fixture cleanup refused a missing/reparse path; evidence retained.");
        }
        fs::remove_all(physical);
        std::cout << "PASS: Native update apply: " << testChecks << " offline checks (real file replacement, full/partial rollback, locks before writes, SHA-256, traversal, user data, owner/source pins, startup proof). No process launch or network.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Native update apply test failed: " << error.what() << "\nEvidence retained in " << utf8(fixtureRoot.wstring()) << "\n"; return 1;
    }
}
