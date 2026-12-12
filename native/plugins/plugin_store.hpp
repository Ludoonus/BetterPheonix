// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <windows.h>
#include <winsqlite/winsqlite3.h>
#include <filesystem>
#include <map>
#include <vector>
#include <stdexcept>
#include <string>
#pragma comment(lib, "winsqlite3.lib")

namespace bp::addon {
using Values = std::map<std::string, std::string>;
inline constexpr size_t maxBytes = 1024 * 1024;
inline constexpr size_t maxEntries = 1024;
inline constexpr size_t maxKey = 512, maxValue = 65536;

// The host supplies the owner. Plugin IDs and data are bound parameters and
// never contribute to a filesystem path. BLOBs preserve embedded NULs.
class Store {
    sqlite3* db_ = nullptr;
    static void check(int rc) {
        if (rc != SQLITE_OK) throw std::runtime_error("Plugin data is unavailable");
    }
    void exec(const char* sql) { check(sqlite3_exec(db_, sql, nullptr, nullptr, nullptr)); }
    struct Statement {
        sqlite3_stmt* stmt{};
        Statement(sqlite3* db, const char* sql) {
            check(sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr));
        }
        ~Statement() { sqlite3_finalize(stmt); }
        void bind(int index, const std::string& bytes) {
            check(sqlite3_bind_blob(stmt, index, bytes.data(), static_cast<int>(bytes.size()), SQLITE_TRANSIENT));
        }
        void owner(const std::wstring& id) {
            if (id.empty() || id.size() > 4096) throw std::runtime_error("Invalid plugin ID");
            check(sqlite3_bind_text16(stmt, 1, id.data(), static_cast<int>(id.size() * sizeof(wchar_t)), SQLITE_TRANSIENT));
        }
        void run() {
            if (sqlite3_step(stmt) != SQLITE_DONE) throw std::runtime_error("Plugin save failed");
            check(sqlite3_reset(stmt));
        }
        std::string bytes(int col) const {
            const int n = sqlite3_column_bytes(stmt, col);
            if (!n) return {};
            const auto* p = static_cast<const char*>(sqlite3_column_blob(stmt, col));
            if (!p) throw std::runtime_error("Invalid plugin data");
            return {p, static_cast<size_t>(n)};
        }
    };
public:
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    explicit Store(const std::filesystem::path& workspace) {
        namespace fs = std::filesystem;
        const auto root = fs::canonical(workspace);
        const auto local = root / L".local";
        fs::create_directory(local);
        if (fs::canonical(local) != local) throw std::runtime_error("Invalid plugin data folder");
        const auto file = local / L"plugins.sqlite3";
        for (const auto* suffix : {L"", L"-journal", L"-wal", L"-shm"}) {
            const auto attrs = GetFileAttributesW((file.wstring() + suffix).c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
                throw std::runtime_error("Invalid plugin data file");
        }
        try {
            check(sqlite3_open16(file.c_str(), &db_));
            sqlite3_busy_timeout(db_, 150);
            sqlite3_limit(db_, SQLITE_LIMIT_LENGTH, 128 * 1024);
            exec("PRAGMA trusted_schema=OFF; PRAGMA temp_store=MEMORY;"
                 "CREATE TABLE IF NOT EXISTS plugin_values_v1("
                 "owner TEXT NOT NULL,k BLOB NOT NULL,v BLOB NOT NULL, PRIMARY KEY(owner,k)) WITHOUT ROWID;");
        } catch (...) { sqlite3_close(db_); throw; }
    }
    ~Store() { sqlite3_close(db_); }

    Values load(const std::wstring& id) const {
        Statement q(db_, "SELECT k,v FROM plugin_values_v1 WHERE owner=?1");
        q.owner(id);
        Values out;
        size_t total = 0;
        for (;;) {
            const int rc = sqlite3_step(q.stmt);
            if (rc == SQLITE_DONE) break;
            if (rc != SQLITE_ROW) throw std::runtime_error("Cannot read plugin data");
            auto key = q.bytes(0), value = q.bytes(1);
            total += key.size() + value.size();
            if (key.size() > maxKey || value.size() > maxValue || out.size() >= maxEntries || total > maxBytes)
                throw std::runtime_error("Plugin data exceeds limits");
            out.emplace(std::move(key), std::move(value));
        }
        return out;
    }

    // A failed group activation must never persist only part of the graph.
    void setSwitches(const std::vector<std::wstring>& owners, bool enabled) {
        if (owners.empty()) return;
        exec("BEGIN IMMEDIATE");
        try {
            Statement put(db_, "INSERT OR REPLACE INTO plugin_values_v1(owner,k,v) VALUES(?1,?2,?3)");
            put.bind(2, "enabled");
            put.bind(3, enabled ? "1" : "0");
            for (const auto& owner : owners) {
                put.owner(owner);
                put.run();
            }
            exec("COMMIT");
        } catch (...) {
            sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
            throw;
        }
    }

    // Only dirty keys are written. Concurrent changes to unrelated keys survive.
    bool save(const std::wstring& id, const Values& before, const Values& after) {
        if (before == after) return true;
        try {
            exec("BEGIN IMMEDIATE");
            auto current = load(id);
            Statement erase(db_, "DELETE FROM plugin_values_v1 WHERE owner=?1 AND k=?2");
            Statement put(db_, "INSERT OR REPLACE INTO plugin_values_v1(owner,k,v) VALUES(?1,?2,?3)");
            put.owner(id);
            erase.owner(id);
            for (const auto& [k, v] : before) {
                if (after.contains(k)) continue;
                erase.bind(2, k); erase.run();
                current.erase(k);
            }
            for (const auto& [k, v] : after) {
                if (before.contains(k) && before.at(k) == v) continue;
                if (k.size() > maxKey || v.size() > maxValue) throw std::runtime_error("Plugin key or value too large");
                put.bind(2, k); put.bind(3, v); put.run();
                current[k] = v;
            }
            size_t total = 0;
            for (const auto& [k, v] : current) total += k.size() + v.size();
            if (current.size() > maxEntries || total > maxBytes) throw std::runtime_error("Plugin data exceeds limits");
            exec("COMMIT");
            return true;
        } catch (...) {
            sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
    }
};
} // namespace bp::addon
