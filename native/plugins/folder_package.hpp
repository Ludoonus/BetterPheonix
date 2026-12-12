// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "host.hpp"
#include "package_files.hpp"
#include "../../vendor/quickjs-ng/quickjs.h"
#include <memory>
#include <string_view>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <cmath>

namespace bp::package {
inline fs::path localFile(const fs::path& root, const fs::path& relative) {
    if (relative.empty() || relative.has_root_path() || relative.native().find(L':')!=std::wstring::npos)
        throw std::runtime_error("Use a relative file inside the plugin folder.");
    auto file=root;
    for (const auto& part : relative) {
        if (part==L".") continue;
        if (part.empty() || part.native().front()==L'.' || !_wcsicmp(part.c_str(),L"node_modules"))
            throw std::runtime_error("The entry must stay inside the plugin folder.");
        file/=part;
        ordinary(file);
    }
    if (!fs::is_regular_file(file)) throw std::runtime_error("The plugin entry or sprite is missing.");
    return file;
}

inline PluginInfo describe(const fs::path& root) {
    using winrt::Windows::Data::Json::JsonObject;
    ordinary(root);
    const bool classic=!fs::exists(root/L"plugin.json");
    const auto manifest=root/(classic ? L"manifest.json" : L"plugin.json");
    if (!fs::exists(manifest)) throw std::runtime_error("Missing plugin.json or manifest.json.");
    auto json=readFile(manifest,65536);
    if (json.starts_with("\xef\xbb\xbf")) json.erase(0,3);
    JsonObject object{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(json),object))
        throw std::runtime_error("Invalid JSON in the plugin manifest.");
    const auto field=[&](const wchar_t* key) {
        const auto value=object.GetNamedString(key,L"");
        if (value.size()>512 || std::any_of(value.begin(),value.end(),[](auto c){return c<32;}))
            throw std::runtime_error("Invalid text in the plugin manifest.");
        return std::wstring(value.c_str());
    };
    PluginInfo info;
    info.directory=root;
    info.name=field(L"name");
    info.id=classic ? info.name : field(L"id");
    if (info.id.empty() || info.id.size()>128) throw std::runtime_error("A plugin needs a name or ID up to 128 characters.");
    if (info.name.empty()) info.name=info.id;
    info.version=field(L"version");
    info.author=field(L"author");
    info.runtime=classic ? L"js" : field(L"runtime");
    if (info.runtime!=L"js" && !info.runtime.empty() && info.runtime!=L"native" && info.runtime!=L"dll")
        throw std::runtime_error("Unsupported plugin runtime.");
    if (!classic && info.runtime == L"js" && object.HasKey(L"dependencies")) {
        auto entries = object.GetNamedArray(L"dependencies", nullptr);
        if (!entries || entries.Size() > 32)
            throw std::runtime_error("Use an array of up to 32 plugin IDs for dependencies.");
        for (const auto& item : entries) {
            if (item.ValueType() != winrt::Windows::Data::Json::JsonValueType::String)
                throw std::runtime_error("Each dependency must be a plugin ID.");
            const auto name = item.GetString();
            if (name.empty() || name.size() > 128 || std::any_of(name.begin(), name.end(), [](auto c) { return c < 32; }))
                throw std::runtime_error("Invalid dependency ID.");
            info.dependencies.emplace_back(name.c_str());
        }
    }
    if (!classic && object.HasKey(L"api") && object.GetNamedNumber(L"api",-1)!=1)
        throw std::runtime_error("This plugin needs a different BetterPhoenix API version.");
    constexpr uint32_t allowed=BPH_CAP_SETTINGS | BPH_CAP_CLIENT_WINDOW | BPH_CAP_OVERLAY |
        BPH_CAP_MEDIA_READ | BPH_CAP_MEDIA_CONTROL;
    const double caps=classic ? static_cast<double>(BPH_CAP_OVERLAY) :
        object.GetNamedNumber(L"capabilities",object.HasKey(L"capabilities") ? -1.0 : 0.0);
    if (!(caps>=0 && caps<=allowed) || std::floor(caps)!=caps || (static_cast<uint32_t>(caps)&~allowed))
        throw std::runtime_error("Unknown capabilities in the plugin manifest.");
    info.capabilities=static_cast<uint32_t>(caps);
    auto entry=classic ? L"index.js" : field(L"entry");
    if (entry.empty()) entry=info.id+(info.runtime==L"js" ? L".js" : L".dll");
    info.entryFile=localFile(root,entry);
    const auto sprite=classic ? std::wstring{} : field(L"sprite");
    if (!sprite.empty()) info.spriteFile=localFile(root,sprite);
    if (info.runtime==L"js" && info.entryFile.extension()!=L".js" && info.entryFile.extension()!=L".cjs")
        throw std::runtime_error("Expected a JavaScript entry ending in .js or .cjs.");
    info.available=true;
    return info;
}

inline fs::path selectedRoot(fs::path source) {
    source=fs::absolute(source).lexically_normal();
    if (source.filename().empty()) source=source.parent_path();
    const bool directory=fs::is_directory(source);
    const auto name=source.filename();
    if (!directory && name!=L"plugin.json" && name!=L"manifest.json" && name!=L"index.js") return {};
    const auto root=directory ? source : source.parent_path();
    if (fs::exists(root/L"plugin.json") ||
        (fs::exists(root/L"manifest.json") && (fs::exists(root/L"index.js") || name==L"manifest.json"))) return root;
    return {};
}

// Parse the entry without evaluating it. Dependencies are resolved lazily
// inside the worker because a CommonJS request can be computed at runtime.
inline void checkEntry(const std::vector<File>& files, const fs::path& name) {
    const auto found=std::find_if(files.begin(),files.end(),[&](const File& f){return f.name==name;});
    if (found==files.end()) throw std::runtime_error("The entry is missing from the package.");
    std::string_view body=found->bytes;
    if (body.starts_with("\xef\xbb\xbf")) body.remove_prefix(3);
    if (body.starts_with("#!")) body=body.substr((std::min)(body.find('\n'),body.size()));
    std::string source="(function(exports,require,module,__filename,__dirname){\n";
    source.append(body);
    source+="\n})";
    auto deadline=GetTickCount64()+1000;
    std::unique_ptr<JSRuntime,decltype(&JS_FreeRuntime)> rt(JS_NewRuntime(),JS_FreeRuntime);
    if (!rt) throw std::runtime_error("Could not check the plugin entry.");
    JS_SetMemoryLimit(rt.get(),64u*1024*1024);
    JS_SetMaxStackSize(rt.get(),512u*1024);
    JS_SetInterruptHandler(rt.get(),[](JSContext*,void* data)->int {
        return GetTickCount64()>=*static_cast<ULONGLONG*>(data);
    },&deadline);
    std::unique_ptr<JSContext,decltype(&JS_FreeContext)> ctx(JS_NewContext(rt.get()),JS_FreeContext);
    if (!ctx) throw std::runtime_error("Could not create the syntax checker.");
    JSValue parsed=JS_Eval(ctx.get(),source.data(),source.size(),"<package entry>",
        JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(parsed)) {
        JS_FreeValue(ctx.get(),JS_GetException(ctx.get()));
        throw std::runtime_error("The entry could not be compiled. Use a built CommonJS .js or .cjs file.");
    }
    JS_FreeValue(ctx.get(),parsed);
}

inline fs::path staging(const fs::path& workspace) {
    const auto local=fs::canonical(workspace)/L".local";
    ordinary(local);
    const auto parent=local/L"package-staging";
    fs::create_directory(parent);
    ordinary(parent);
    for (int i=0;i<16;++i) {
        const auto dir=parent/(std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(i));
        if (fs::create_directory(dir)) return dir;
    }
    throw std::runtime_error("Could not prepare a temporary plugin folder.");
}

inline void publish(const fs::path& workspace,const PluginInfo& installed,const std::vector<File>& files) {
    const auto temp=staging(workspace);
    try {
        for (const auto& file : files) {
            const auto path=temp/file.name;
            fs::create_directories(path.parent_path());
            std::ofstream out(path,std::ios::binary);
            out.write(file.bytes.data(),static_cast<std::streamsize>(file.bytes.size()));
            out.close();
            if (!out) throw std::runtime_error("Could not copy the plugin files.");
        }
        const auto check=describe(temp);
        if (check.runtime!=L"js" || check.id!=installed.id || check.version!=installed.version ||
            check.capabilities!=installed.capabilities ||
            check.entryFile.lexically_relative(temp)!=installed.entryFile.lexically_relative(installed.directory))
            throw std::runtime_error("The manifest changed during installation. Try again.");
        if (!MoveFileW(temp.c_str(),installed.directory.c_str()))
            throw std::runtime_error("Could not install the folder. Check for an existing copy.");
    } catch (...) {
        std::error_code ec;
        fs::remove_all(temp,ec);
        throw;
    }
}
} // namespace bp::package
