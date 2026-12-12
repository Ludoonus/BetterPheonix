// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <winrt/base.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace bp::music {
struct Mixer {
    winrt::com_ptr<ISimpleAudioVolume> channel;
    std::wstring instance;
    int value = -1;

    static bool matches(IAudioSessionControl2* session, const wchar_t* executable) {
        DWORD pid{};
        // A shared session may return a successful status with only its first PID.
        if (session->GetProcessId(&pid) != S_OK || !pid) return false;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return false;
        wchar_t name[4096]{};
        DWORD size = static_cast<DWORD>(std::size(name));
        const bool read = QueryFullProcessImageNameW(process, 0, name, &size) != FALSE;
        CloseHandle(process);
        const auto* base = read ? wcsrchr(name, L'\\') : nullptr;
        return base && !_wcsicmp(base + 1, executable);
    }

    // Read the per-application mixer only, never the endpoint or system volume.
    static Mixer find(const wchar_t* executable = L"Spotify.exe") {
        Mixer unique;
        winrt::com_ptr<IMMDeviceEnumerator> devices;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(devices.put())))) return {};
        winrt::com_ptr<IMMDeviceCollection> outputs;
        if (FAILED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, outputs.put()))) return {};
        UINT count{};
        if (FAILED(outputs->GetCount(&count))) return {};
        for (UINT i = 0; i < count; ++i) {
            winrt::com_ptr<IMMDevice> output;
            winrt::com_ptr<IAudioSessionManager2> manager;
            if (FAILED(outputs->Item(i, output.put())) ||
                FAILED(output->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, manager.put_void()))) continue;
            winrt::com_ptr<IAudioSessionEnumerator> sessions;
            if (FAILED(manager->GetSessionEnumerator(sessions.put()))) continue;
            int n{};
            if (FAILED(sessions->GetCount(&n))) continue;
            for (int j = 0; j < n; ++j) {
                winrt::com_ptr<IAudioSessionControl> raw;
                if (FAILED(sessions->GetSession(j, raw.put()))) continue;
                auto session = raw.try_as<IAudioSessionControl2>();
                AudioSessionState state{};
                if (!session || FAILED(session->GetState(&state)) || state == AudioSessionStateExpired ||
                    !matches(session.get(), executable)) continue;
                if (unique.channel) return {};
                unique.channel = raw.try_as<ISimpleAudioVolume>();
                float level{};
                LPWSTR token{};
                if (!unique.channel || FAILED(unique.channel->GetMasterVolume(&level)) || !std::isfinite(level) ||
                    FAILED(session->GetSessionInstanceIdentifier(&token)) || !token) return {};
                unique.instance = token;
                CoTaskMemFree(token);
                unique.value = std::clamp(static_cast<int>(std::lround(level * 100)), 0, 100);
            }
        }
        return unique;
    }

    bool set(const std::wstring& expected, int percent) const {
        if (!channel || expected.empty() || expected != instance || percent < 0 || percent > 100) return false;
        float level{};
        return SUCCEEDED(channel->SetMasterVolume(static_cast<float>(percent) / 100.f, nullptr)) &&
               SUCCEEDED(channel->GetMasterVolume(&level)) && std::lround(level * 100) == percent;
    }
};
} // namespace bp::music
