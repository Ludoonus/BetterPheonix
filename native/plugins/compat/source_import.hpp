// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "../../../vendor/quickjs-ng/quickjs.h"
#include "vencord_runtime.hpp"
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <windows.h>

namespace bp::vencord {
namespace fs = std::filesystem;

struct Output {
    std::string name;
    std::string script;
    bool media{}, control{};
};

inline bool entry(const fs::path& file) {
    const auto name = file.filename().wstring();
    for (auto allowed : {L"index.tsx", L"index.ts", L"index.jsx", L"index.js"})
        if (name == allowed) return true;
    return false;
}

inline bool generated(const fs::path& file) {
    return file.filename().wstring().ends_with(L".vencord.js");
}

struct Source {
    fs::path root;
    size_t remaining = 4u * 1024 * 1024;
    unsigned requests{};
    ULONGLONG deadline = GetTickCount64() + 1800;

    static JSValue read(JSContext* ctx, JSValueConst, int argc, JSValueConst* args) {
        auto& source = *static_cast<Source*>(JS_GetContextOpaque(ctx));
        if (argc != 1 || !JS_IsString(args[0]) || ++source.requests > 1024)
            return JS_ThrowRangeError(ctx, "Too many module lookups.");
        size_t bytes{};
        const char* raw = JS_ToCStringLen(ctx, &bytes, args[0]);
        if (!raw) return JS_EXCEPTION;
        const std::string name(raw, bytes);
        JS_FreeCString(ctx, raw);
        if (name.empty() || name.size() > 512 || name.front() == '/' ||
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-") != std::string::npos)
            return JS_ThrowTypeError(ctx, "Invalid module path.");
        try {
            fs::path path = source.root;
            const fs::path relative(name);
            const auto ext = relative.extension();
            if (ext != L".ts" && ext != L".tsx" && ext != L".js" && ext != L".jsx" && ext != L".css")
                return JS_ThrowTypeError(ctx, "Unsupported module type.");
            for (const auto& part : relative) {
                if (part.empty() || part.native().back() == L'.')
                    return JS_ThrowTypeError(ctx, "Import must stay inside the selected folder.");
                path /= part;
                const auto attrs = GetFileAttributesW(path.c_str());
                if (attrs == INVALID_FILE_ATTRIBUTES) return JS_UNDEFINED;
                if (attrs & FILE_ATTRIBUTE_REPARSE_POINT)
                    return JS_ThrowTypeError(ctx, "Linked files and folders cannot be imported.");
            }
            if (!fs::is_regular_file(path)) return JS_UNDEFINED;
            if (fs::canonical(path) != path || fs::hard_link_count(path) != 1)
                return JS_ThrowTypeError(ctx, "Choose regular source files inside the plugin folder.");
            const auto length = fs::file_size(path);
            if (length > source.remaining || length > 1024*1024)
                return JS_ThrowRangeError(ctx, "Source exceeds 1 MiB per module or 4 MiB total.");
            std::string text(static_cast<size_t>(length), '\0');
            if (!std::ifstream(path, std::ios::binary).read(text.data(), static_cast<std::streamsize>(length)))
                return JS_ThrowTypeError(ctx, "Could not read module %s", name.c_str());
            source.remaining -= text.size();
            return JS_NewStringLen(ctx, text.data(), text.size());
        } catch (...) {
            return JS_ThrowTypeError(ctx, "Could not open module %s", name.c_str());
        }
    }
};

struct Value {
    JSContext* ctx;
    JSValue v;
    Value(JSContext* context, JSValue value) : ctx(context), v(value) {}
    Value(const Value&) = delete;
    ~Value() { JS_FreeValue(ctx, v); }
    Value get(const char* key) const { return {ctx, JS_GetPropertyStr(ctx, v, key)}; }
    std::string string() const {
        size_t n{};
        const char* s = JS_ToCStringLen(ctx, &n, v);
        if (!s) throw std::runtime_error("Could not read compiler output.");
        const std::string result(s,n);
        JS_FreeCString(ctx,s);
        return result;
    }
    void check() const {
        if (!JS_IsException(v)) return;
        Value error(ctx, JS_GetException(ctx));
        throw std::runtime_error("Vencord import failed. " + error.string().substr(0, 320));
    }
};

// Use a disposable compiler context. Only static imports are followed.
// Compile-only validation below cannot invoke the plugin's entry point.
inline Output compile(fs::path selected) {
    selected = fs::absolute(selected).lexically_normal();
    if (GetFileAttributesW(selected.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
        throw std::runtime_error("Choose an existing, unlinked plugin folder or entry file.");
    if (fs::is_directory(selected)) {
        for (const auto name : {L"index.tsx", L"index.ts", L"index.jsx", L"index.js"})
            if (fs::is_regular_file(selected / name)) { selected /= name; break; }
    }
    if (!entry(selected) || !fs::is_regular_file(selected))
        throw std::runtime_error("Choose a Vencord plugin folder containing index.ts or index.tsx.");
    Source source{fs::canonical(selected.parent_path())};
    if (source.root != selected.parent_path())
        throw std::runtime_error("Choose an unlinked plugin folder.");
    std::unique_ptr<JSRuntime, decltype(&JS_FreeRuntime)> runtime(JS_NewRuntime(), JS_FreeRuntime);
    if (!runtime) throw std::runtime_error("Could not start the local compiler.");
    JS_SetMemoryLimit(runtime.get(), 96u * 1024 * 1024);
    JS_SetMaxStackSize(runtime.get(), 512u * 1024);
    JS_SetInterruptHandler(runtime.get(), [](JSContext*, void* data) -> int {
        return GetTickCount64() >= static_cast<Source*>(data)->deadline;
    }, &source);
    std::unique_ptr<JSContext, decltype(&JS_FreeContext)> realm(JS_NewContext(runtime.get()), JS_FreeContext);
    auto* ctx = realm.get();
    if (!ctx) throw std::runtime_error("Could not create the local compiler context.");
    JS_SetContextOpaque(ctx, &source);
    Value global(ctx, JS_GetGlobalObject(ctx));
    JS_SetPropertyStr(ctx, global.v, "readSource", JS_NewCFunction(ctx, Source::read, "readSource", 1));
    const auto compiler = compilerCode();
    Value ready(ctx, JS_Eval(ctx, compiler.c_str(), compiler.size(), "<importer>", JS_EVAL_TYPE_GLOBAL));
    ready.check();
    auto fn = global.get("compilePlugin");
    Value file(ctx, JS_NewString(ctx, selected.filename().string().c_str()));
    Value output(ctx, JS_Call(ctx, fn.v, JS_UNDEFINED, 1, &file.v));
    output.check();
    Output package;
    package.name = output.get("name").string();
    package.media = JS_ToBool(ctx, output.get("media").v) == 1;
    package.control = JS_ToBool(ctx, output.get("control").v) == 1;
    package.script = "/**\n * @name " + package.name + "\n * @source Vencord\n";
    const auto dependencies = output.get("dependencies").string();
    if (!dependencies.empty()) package.script += " * @dependencies " + dependencies + "\n";
    const auto sprite = output.get("sprite").string();
    if (!sprite.empty()) package.script += " * @sprite " + sprite + "\n";
    if (package.media) package.script += package.control ? " * @media playback\n" : " * @media read\n";
    package.script += hostMarker;
    package.script += " */\n" + output.get("body").string();
    if (package.script.size() > 8*1024*1024) throw std::runtime_error("Compiled plugin exceeds 8 MiB.");
    auto checkSource = package.script;
    if (!attachHost(checkSource)) throw std::runtime_error("Unsupported plugin host version.");
    Value check(ctx, JS_Eval(ctx, checkSource.c_str(), checkSource.size(), "<source>",
        JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY));
    check.check();
    return package;
}

inline void publish(const fs::path& path, const std::string& data) {
    const auto partial = path.parent_path() / (L"import-" + std::to_wstring(GetCurrentProcessId()) +
        L"-" + std::to_wstring(GetTickCount64()) + L".tmp");
    const HANDLE file = CreateFileW(partial.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Could not stage this plugin.");
    DWORD written{};
    const bool ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
    CloseHandle(file);
    if (!ok || !MoveFileW(partial.c_str(), path.c_str())) {
        DeleteFileW(partial.c_str());
        throw std::runtime_error("Could not save the plugin. Check for a file with the same name.");
    }
}
} // namespace bp::vencord
