// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <string>
#include <vector>
#include "core.hpp"

namespace bp::options {

struct Row {
    std::wstring key, title, description, kind, value;
    bool disabled = false;
    std::vector<std::wstring> choices;
    bool toggle() const { return kind == L"toggle"; }
    bool select() const { return kind == L"select"; }
    bool field() const { return kind == L"text" || kind == L"number" || kind == L"bigint"; }
};

struct Reply {
    std::vector<Row> rows;
    std::wstring error;
    bool restart = false;
};

inline Reply parse(const std::string& json) {
    using namespace winrt::Windows::Data::Json;
    const auto root = JsonObject::Parse(wide(json));
    Reply reply;
    reply.error = root.GetNamedString(L"error").c_str();
    reply.restart = root.GetNamedBoolean(L"restart");
    const auto rows = root.GetNamedArray(L"rows");
    for (uint32_t i = 0; i < rows.Size(); ++i) {
        const auto obj = rows.GetObjectAt(i);
        Row row;
        row.key = obj.GetNamedString(L"key").c_str();
        row.title = obj.GetNamedString(L"title").c_str();
        row.description = obj.GetNamedString(L"description").c_str();
        row.kind = obj.GetNamedString(L"kind").c_str();
        row.value = obj.GetNamedString(L"value").c_str();
        row.disabled = obj.GetNamedBoolean(L"disabled");
        const auto choices = obj.GetNamedArray(L"choices");
        for (uint32_t j = 0; j < choices.Size(); ++j)
            row.choices.emplace_back(choices.GetStringAt(j).c_str());
        reply.rows.push_back(std::move(row));
    }
    return reply;
}

inline std::string request(const Row& row, const std::wstring& input) {
    using namespace winrt::Windows::Data::Json;
    JsonObject obj;
    obj.SetNamedValue(L"key", JsonValue::CreateStringValue(row.key));
    obj.SetNamedValue(L"input", JsonValue::CreateStringValue(input));
    return utf8(obj.Stringify().c_str());
}

} // namespace bp::options
