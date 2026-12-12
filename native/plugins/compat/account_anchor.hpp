// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <windows.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <condition_variable>
#include <mutex>
#include <thread>

#pragma comment(lib, "uiautomationcore.lib")

namespace bp::compat::panel {
// Resolve the semantic account group on the external client's UIA provider.
// Query only button names in plausible bottom-left groups. No process-wide
// scans, content reads, fixed sidebar offsets or input automation.
class AccountAnchor {
    using Element = Microsoft::WRL::ComPtr<IUIAutomationElement>;
    using Collection = Microsoft::WRL::ComPtr<IUIAutomationElementArray>;
    using Condition = Microsoft::WRL::ComPtr<IUIAutomationCondition>;
    HWND client_;
    DWORD pid_{};
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_{};
    RECT bounds_{}, viewport_{};
    ULONGLONG sampled_{};
    std::thread thread_;

    static Condition control(IUIAutomation* api, LONG type) {
        VARIANT id{};
        id.vt = VT_I4;
        id.lVal = type;
        Condition result;
        api->CreatePropertyCondition(UIA_ControlTypePropertyId, id, &result);
        return result;
    }

    static bool matches(IUIAutomation* api, IUIAutomationElement* group) {
        auto button = control(api, UIA_ButtonControlTypeId);
        Collection buttons;
        int count{};
        if (!button || FAILED(group->FindAll(TreeScope_Descendants, button.Get(), &buttons)) || !buttons ||
            FAILED(buttons->get_Length(&count)) || count > 24) return false;
        bool settings = false, microphone = false, sound = false;
        for (int j = 0; j < count; ++j) {
            Element entry;
            BSTR name{};
            if (FAILED(buttons->GetElement(j, &entry)) || !entry ||
                FAILED(entry->get_CurrentName(&name)) || !name) continue;
            settings |= wcscmp(name, L"User Settings") == 0;
            microphone |= wcscmp(name, L"Mute") == 0 || wcscmp(name, L"Unmute") == 0;
            sound |= wcscmp(name, L"Deafen") == 0 || wcscmp(name, L"Undeafen") == 0;
            SysFreeString(name);
        }
        return settings && microphone && sound;
    }

    bool measure(IUIAutomationElement* group, RECT view, RECT& area) const {
        POINT origin{};
        RECT screen{};
        if (!ClientToScreen(client_, &origin) || FAILED(group->get_CurrentBoundingRectangle(&screen))) return false;
        OffsetRect(&screen, -origin.x, -origin.y);
        const LONG width = screen.right - screen.left;
        const LONG height = screen.bottom - screen.top;
        if (screen.left < 0 || screen.top < view.bottom / 2 || screen.left > view.right / 3 ||
            screen.right > view.right || screen.bottom > view.bottom ||
            width < 210 || width > 850 || height < 28 || height > 190) return false;
        area = screen;
        return true;
    }

    Element locate(IUIAutomation* api, RECT view, RECT& area) const {
        Element root;
        auto group = control(api, UIA_GroupControlTypeId);
        Collection groups;
        int count{};
        if (!group || FAILED(api->ElementFromHandle(client_, &root)) || !root ||
            FAILED(root->FindAll(TreeScope_Descendants, group.Get(), &groups)) || !groups ||
            FAILED(groups->get_Length(&count)) || count > 1024) return {};
        Element found;
        for (int i = 0; i < count; ++i) {
            Element item;
            RECT candidate{};
            if (FAILED(groups->GetElement(i, &item)) || !item ||
                !measure(item.Get(), view, candidate) || !matches(api, item.Get())) continue;
            if (found) return {};
            found = item;
            area = candidate;
        }
        return found;
    }

    void sample() {
        Microsoft::WRL::ComPtr<IUIAutomation> api;
        if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&api)))) return;
        Element cached;
        unsigned polls{};
        for (;;) {
            DWORD pid{};
            RECT view{}, area{};
            if (!GetWindowThreadProcessId(client_, &pid) || pid != pid_) return;
            if (IsWindowVisible(client_) && !IsIconic(client_) && GetClientRect(client_, &view)) {
                if (cached && (!measure(cached.Get(), view, area) ||
                    (++polls % 10 == 0 && !matches(api.Get(), cached.Get())))) cached.Reset();
                if (!cached) cached = locate(api.Get(), view, area);
            } else cached.Reset();
            std::unique_lock lock(mutex_);
            bounds_ = cached ? area : RECT{};
            viewport_ = view;
            sampled_ = GetTickCount64();
            if (wake_.wait_for(lock, std::chrono::milliseconds(cached ? 600 : 2500), [&]{ return stopping_; })) return;
        }
    }

public:
    AccountAnchor(HWND client, DWORD pid) : client_(client), pid_(pid), thread_([this] {
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
            sample();
            CoUninitialize();
        }
    }) {}
    ~AccountAnchor() {
        { std::lock_guard lock(mutex_); stopping_ = true; }
        wake_.notify_one();
        thread_.join();
    }
    bool owns(HWND w, DWORD pid) const { return w == client_ && pid == pid_; }
    bool read(RECT view, RECT& result) {
        std::lock_guard lock(mutex_);
        if (GetTickCount64() - sampled_ > 2000 || IsRectEmpty(&bounds_) || !EqualRect(&view, &viewport_)) return false;
        result = bounds_;
        return true;
    }
};
} // namespace bp::compat::panel
