// SC-A follow-up: enumerate Core Audio render sessions to see whether
// Spotify is actively rendering audio (the GSMTC session may only exist
// while audio plays). Research probe; prints and exits.
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiosessiontypes.h>
#include <audiopolicy.h>
#include <functiondiscoverykeys_devpkey.h>
#include <cstdio>
#include <string>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "mmdevapi.lib")

int wmain() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* enroller = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&enroller))) {
        std::printf("no enumerator\n"); return 1;
    }
    IMMDeviceCollection* devices = nullptr;
    if (FAILED(enroller->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices))) {
        std::printf("no devices\n"); return 1;
    }
    UINT count = 0; devices->GetCount(&count);
    for (UINT d = 0; d < count; ++d) {
        IMMDevice* dev = nullptr; devices->Item(d, &dev);
        IAudioSessionManager2* mgr = nullptr;
        if (FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr))) { dev->Release(); continue; }
        IAudioSessionEnumerator* sessions = nullptr;
        if (SUCCEEDED(mgr->GetSessionEnumerator(&sessions))) {
            int n = 0; sessions->GetCount(&n);
            for (int s = 0; s < n; ++s) {
                IAudioSessionControl* ctl = nullptr;
                if (SUCCEEDED(sessions->GetSession(s, &ctl))) {
                    AudioSessionState state = AudioSessionStateActive;
                    ctl->GetState(&state);
                    // Process id via IAudioSessionControl2
                    IAudioSessionControl2* ctl2 = nullptr;
                    DWORD pid = 0;
                    std::wstring name = L"?";
                    if (SUCCEEDED(ctl->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&ctl2))) {
                        ctl2->GetProcessId(&pid);
                        PWSTR display = nullptr;
                        if (SUCCEEDED(ctl2->GetDisplayName(&display))) { name = display; CoTaskMemFree(display); }
                        ctl2->Release();
                    }
                    std::printf("device %u session %d: pid=%lu state=%d (1 active,2 expired) name=%ls\n",
                        d, s, pid, (int)state, name.c_str());
                    ctl->Release();
                }
            }
            sessions->Release();
        }
        mgr->Release(); dev->Release();
    }
    devices->Release(); enroller->Release();
    CoUninitialize();
    return 0;
}