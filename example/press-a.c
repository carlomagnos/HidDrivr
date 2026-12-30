// The smallest program that uses the driver: plugs a controller in, presses A five times, and unplugs it.
#include <windows.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include "../driver/hiddrivr.h"

int main(void)
{
    static WCHAR path[1024];
    HIDDRIVR_PAD pad = { 0 };
    DWORD n;
    HANDLE feed;

    if (CM_Get_Device_Interface_ListW((GUID *)&HIDDRIVR_FEED, NULL, path, 1024, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) || !path[0]) {
        puts("HidDrivr isn't installed.");
        return 1;
    }
    // The controller is plugged in for as long as this is open.
    feed = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (feed == INVALID_HANDLE_VALUE) {
        printf("Can't open it: error %lu\n", GetLastError()); // 5: installed by another user; 170: another program has it
        return 1;
    }
    Sleep(1000);
    for (int i = 0; i < 10; i++) {
        pad.buttons ^= 0x1000; // XINPUT_GAMEPAD_A
        if (!DeviceIoControl(feed, (DWORD)IOCTL_HIDDRIVR_FEED, &pad, sizeof pad, NULL, 0, &n, NULL)) {
            printf("Feeding failed: error %lu\n", GetLastError());
            return 1;
        }
        Sleep(200);
    }
    CloseHandle(feed);
    puts("Pressed A five times.");
    return 0;
}
