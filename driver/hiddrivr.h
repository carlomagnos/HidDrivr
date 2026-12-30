// What the driver and the program that feeds it agree on.
#pragma once
#include <windows.h>
#include <winioctl.h>

// {7B0E5C1A-3D94-4F6E-A1C7-52D8E90F4B36}
static const GUID HIDDRIVR_FEED = { 0x7b0e5c1a, 0x3d94, 0x4f6e, { 0xa1, 0xc7, 0x52, 0xd8, 0xe9, 0x0f, 0x4b, 0x36 } };

// Takes a HIDDRIVR_PAD. The pad is plugged in from opening HIDDRIVR_FEED until that handle closes.
#define IOCTL_HIDDRIVR_FEED CTL_CODE(0x8D1D, 0x800, METHOD_BUFFERED, FILE_WRITE_ACCESS)

// Answers with a HIDDRIVR_RUMBLE as soon as a game changes it. Needs a handle opened for overlapped use,
// or it would hold up the feeding.
#define IOCTL_HIDDRIVR_RUMBLE CTL_CODE(0x8D1D, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)

#pragma pack(push, 1)
typedef struct {
    USHORT buttons; // as in XINPUT_GAMEPAD
    BYTE leftTrigger, rightTrigger;
    SHORT leftX, leftY, rightX, rightY;
} HIDDRIVR_PAD;
typedef struct { BYTE strong, weak; } HIDDRIVR_RUMBLE;
#pragma pack(pop)
C_ASSERT(sizeof(HIDDRIVR_PAD) == 12);
