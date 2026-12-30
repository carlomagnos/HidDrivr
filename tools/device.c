// Makes the one HidDrivr device, or removes it. Run by install.ps1 and never by itself: needs an administrator.
// The device stays by itself after this program ends. It has a container of its own, because XInput
// skips its first slot for a device that belongs to the computer itself.
#include <windows.h>
#include <swdevice.h>
#include <stdio.h>

static HRESULT result;
static void WINAPI Made(HSWDEVICE d, HRESULT hr, PVOID done, PCWSTR id)
{
    (void)d;
    result = hr;
    wprintf(L"device %ls, result 0x%08lX\n", id ? id : L"-", hr);
    SetEvent(done);
}

int wmain(int argc, wchar_t **argv)
{
    static const GUID container = { 0x2f6b1d57, 0x90c4, 0x4c0b, { 0x8e, 0x33, 0x6a, 0x1d, 0xb7, 0x45, 0x0c, 0x92 } };
    SW_DEVICE_CREATE_INFO i = { sizeof i };
    HSWDEVICE d;
    HANDLE done = CreateEventW(NULL, TRUE, FALSE, NULL);
    HRESULT hr;
    int removing = argc > 1 && !wcscmp(argv[1], L"remove");
    i.pszInstanceId = L"pad";
    i.pszzHardwareIds = L"HidDrivr\\Pad\0";
    i.pContainerId = &container;
    i.CapabilityFlags = SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesDriverRequired;
    i.pszDeviceDescription = L"HidDrivr virtual controller";
    hr = SwDeviceCreate(L"HidDrivr", L"HTREE\\ROOT\\0", &i, 0, NULL, Made, done, &d);
    if (FAILED(hr)) { wprintf(L"SwDeviceCreate 0x%08lX\n", hr); return 1; }
    if (WaitForSingleObject(done, 60000)) { puts("no answer from Windows"); SwDeviceClose(d); return 1; }
    if (FAILED(result)) { SwDeviceClose(d); return 1; }
    hr = SwDeviceSetLifetime(d, removing ? SWDeviceLifetimeHandle : SWDeviceLifetimeParentPresent);
    if (FAILED(hr)) wprintf(L"SwDeviceSetLifetime 0x%08lX\n", hr);
    SwDeviceClose(d);
    return FAILED(hr);
}
