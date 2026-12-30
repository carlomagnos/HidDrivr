// HidDrivr: one virtual Xbox controller for XInput, as a user-mode driver. It keeps the latest state
// and answers when a game asks, so it needs no threads and no timers.
//
// Everything runs one after another (WdfSynchronizationScopeDevice), so nothing here is locked.
#include <windows.h>
#include <sddl.h>
#include <wdf.h>
#include "hiddrivr.h"

// What xinput1_4.dll looks for. Not documented; see docs/HOW-IT-WORKS.md.
// {EC87F1E3-C13B-4100-B5F7-8B84D54260CB}
static const GUID XUSB = { 0xec87f1e3, 0xc13b, 0x4100, { 0xb5, 0xf7, 0x8b, 0x84, 0xd5, 0x42, 0x60, 0xcb } };
#define GET_INFORMATION  0x80006000
#define SET_STATE        0x8000A010
#define GET_CAPABILITIES 0x8000E004
#define GET_LED          0x8000E008
#define GET_STATE        0x8000E00C
#define GET_BATTERY      0x8000E018
#define VERSION          0x0101
#define MAX_ANSWER       29

typedef struct {
    WDFFILEOBJECT feeder;
    WDFQUEUE waiting; // the feeder's request for the next rumble
    BOOLEAN registered;
    BOOLEAN shaken; // the feeder doesn't know the latest rumble yet
    HIDDRIVR_RUMBLE rumble;
    BYTE light;
    ULONG packet;
    HIDDRIVR_PAD pad;
} PAD_DEVICE;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(PAD_DEVICE, Pad)

typedef struct { WCHAR allowed[SECURITY_MAX_SID_STRING_CHARACTERS]; BOOLEAN ok; } CALLER;

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD DeviceAdd;
static EVT_WDF_DEVICE_FILE_CREATE FileCreate;
static EVT_WDF_FILE_CLEANUP FileCleanup;
static EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL Control;
static EVT_WDF_REQUEST_IMPERSONATE CheckCaller;

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, DeviceAdd);
    return WdfDriverCreate(driver, path, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}

static NTSTATUS DeviceAdd(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    WDF_FILEOBJECT_CONFIG files;
    WDF_OBJECT_ATTRIBUTES a;
    WDF_IO_QUEUE_CONFIG queue;
    WDFDEVICE device;
    DECLARE_CONST_UNICODE_STRING(feed, L"feed");
    NTSTATUS s;
    UNREFERENCED_PARAMETER(driver);

    WDF_FILEOBJECT_CONFIG_INIT(&files, FileCreate, WDF_NO_EVENT_CALLBACK, FileCleanup);
    WdfDeviceInitSetFileObjectConfig(init, &files, WDF_NO_OBJECT_ATTRIBUTES);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&a, PAD_DEVICE);
    a.SynchronizationScope = WdfSynchronizationScopeDevice;
    a.ExecutionLevel = WdfExecutionLevelPassive;
    s = WdfDeviceCreate(&init, &a, &device);
    if (!NT_SUCCESS(s)) return s;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
    queue.EvtIoDeviceControl = Control;
    s = WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (!NT_SUCCESS(s)) return s;
    WDF_IO_QUEUE_CONFIG_INIT(&queue, WdfIoQueueDispatchManual);
    s = WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, &Pad(device)->waiting);
    if (!NT_SUCCESS(s)) return s;
    return WdfDeviceCreateDeviceInterface(device, &HIDDRIVR_FEED, &feed);
}

// Shows or hides the pad to XInput.
static NTSTATUS Plug(WDFDEVICE device, BOOLEAN in)
{
    PAD_DEVICE *p = Pad(device);
    if (in && !p->registered) {
        // Registering it now, and not at the start, is what keeps it hidden until then.
        NTSTATUS s = WdfDeviceCreateDeviceInterface(device, &XUSB, NULL);
        if (!NT_SUCCESS(s)) return s;
        p->registered = TRUE;
    }
    if (p->registered) WdfDeviceSetDeviceInterfaceState(device, &XUSB, NULL, in);
    return STATUS_SUCCESS;
}

// Runs as the program that opens the device: is it the user this driver was installed for?
static VOID CheckCaller(WDFREQUEST request, PVOID context)
{
    CALLER *c = context;
    HANDLE token = GetCurrentThreadEffectiveToken();
    union { TOKEN_USER user; TOKEN_MANDATORY_LABEL label; BYTE room[256]; } t;
    DWORD n, container = 1;
    PWSTR sid;
    UNREFERENCED_PARAMETER(request);
    if (!GetTokenInformation(token, TokenIsAppContainer, &container, sizeof container, &n) || container) return;
    if (!GetTokenInformation(token, TokenIntegrityLevel, &t, sizeof t, &n)
        || *GetSidSubAuthority(t.label.Label.Sid, 0) < SECURITY_MANDATORY_MEDIUM_RID) return;
    if (!GetTokenInformation(token, TokenUser, &t, sizeof t, &n) || !ConvertSidToStringSidW(t.user.User.Sid, &sid)) return;
    c->ok = c->allowed[0] && wcscmp(sid, c->allowed) == 0;
    LocalFree(sid);
}

static BOOLEAN MayFeed(WDFDEVICE device, WDFREQUEST request)
{
    CALLER c = { 0 };
    WDFKEY key;
    ULONG size = 0, type = 0;
    DECLARE_CONST_UNICODE_STRING(name, L"Feeder"); // written by the installer, as administrator
    if (!NT_SUCCESS(WdfDeviceOpenRegistryKey(device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) return FALSE;
    if (!NT_SUCCESS(WdfRegistryQueryValue(key, &name, sizeof c.allowed - sizeof(WCHAR), c.allowed, &size, &type)) || type != REG_SZ) c.allowed[0] = 0;
    WdfRegistryClose(key);
    return NT_SUCCESS(WdfRequestImpersonate(request, SecurityIdentification, CheckCaller, &c)) && c.ok;
}

static VOID FileCreate(WDFDEVICE device, WDFREQUEST request, WDFFILEOBJECT file)
{
    PAD_DEVICE *p = Pad(device);
    PUNICODE_STRING name = WdfFileObjectGetFileName(file);
    NTSTATUS s = STATUS_SUCCESS;
    if (name && name->Length) {
        DECLARE_CONST_UNICODE_STRING(feed, L"\\feed");
        if (name->Length != feed.Length || _wcsnicmp(name->Buffer, feed.Buffer, feed.Length / sizeof(WCHAR))) s = STATUS_OBJECT_NAME_NOT_FOUND;
        else if (!MayFeed(device, request)) s = STATUS_ACCESS_DENIED;
        else if (p->feeder) s = STATUS_DEVICE_BUSY;
        else if (NT_SUCCESS(s = Plug(device, TRUE))) p->feeder = file;
    }
    WdfRequestComplete(request, s);
}

static VOID FileCleanup(WDFFILEOBJECT file)
{
    WDFDEVICE device = WdfFileObjectGetDevice(file);
    PAD_DEVICE *p = Pad(device);
    if (p->feeder != file) return;
    // The feeder ended, perhaps by a crash. Nothing may stay pressed.
    p->feeder = NULL;
    p->pad = (HIDDRIVR_PAD){ 0 };
    p->rumble = (HIDDRIVR_RUMBLE){ 0 };
    p->shaken = FALSE;
    p->packet++;
    Plug(device, FALSE);
}

static void Put(BYTE *to, const void *from, size_t n) { memcpy(to, from, n); }

// Fills in the answer, and returns its length.
static size_t Answer(const PAD_DEVICE *p, ULONG code, BYTE *a)
{
    static const USHORT version = VERSION, vendor = 0x045E, product = 0x028E; // Xbox 360 Controller for Windows
    static const HIDDRIVR_PAD all = { 0xF3FF, 0xFF, 0xFF, -64, -64, -64, -64 }; // what a wired one reports
    Put(a, &version, 2);
    switch (code) {
    case GET_INFORMATION:
        a[2] = 1; // pads
        Put(a + 8, &vendor, 2);
        Put(a + 10, &product, 2);
        return 12;
    case GET_CAPABILITIES:
        a[2] = 1; // gamepad
        a[3] = 1; // gamepad
        Put(a + 4, &all, sizeof all);
        a[22] = a[23] = 0xFF; // both motors
        return 24;
    case GET_LED:
        a[2] = p->light;
        return 3;
    case GET_STATE:
        a[2] = p->feeder != NULL;
        Put(a + 5, &p->packet, 4);
        a[10] = 0x14;
        Put(a + 11, &p->pad, sizeof p->pad);
        return 29;
    default: // GET_BATTERY
        a[0] = a[1] = 0;
        a[2] = 1; // wired
        a[3] = 3; // full
        return 4;
    }
}

// Tells the feeder about the latest rumble, if it is asking and doesn't know it yet.
static void TellRumble(PAD_DEVICE *p)
{
    WDFREQUEST r;
    HIDDRIVR_RUMBLE *out;
    NTSTATUS s;
    if (!p->shaken || !NT_SUCCESS(WdfIoQueueRetrieveNextRequest(p->waiting, &r))) return;
    s = WdfRequestRetrieveOutputBuffer(r, sizeof *out, &out, NULL);
    if (NT_SUCCESS(s)) { *out = p->rumble; p->shaken = FALSE; }
    WdfRequestCompleteWithInformation(r, s, NT_SUCCESS(s) ? sizeof *out : 0);
}

static VOID Control(WDFQUEUE queue, WDFREQUEST request, size_t outLength, size_t inLength, ULONG code)
{
    PAD_DEVICE *p = Pad(WdfIoQueueGetDevice(queue));
    BYTE answer[MAX_ANSWER] = { 0 };
    void *buffer;
    size_t n = 0;
    NTSTATUS s;
    UNREFERENCED_PARAMETER(outLength);
    UNREFERENCED_PARAMETER(inLength);

    switch (code) {
    case IOCTL_HIDDRIVR_FEED:
        if (!p->feeder || WdfRequestGetFileObject(request) != p->feeder) { s = STATUS_ACCESS_DENIED; break; }
        s = WdfRequestRetrieveInputBuffer(request, sizeof(HIDDRIVR_PAD), &buffer, NULL);
        if (!NT_SUCCESS(s) || !memcmp(&p->pad, buffer, sizeof p->pad)) break;
        p->pad = *(HIDDRIVR_PAD *)buffer;
        p->packet++;
        break;
    case SET_STATE: // pad, light, strong motor, weak motor, what to change
        s = WdfRequestRetrieveInputBuffer(request, 5, &buffer, NULL);
        if (!NT_SUCCESS(s)) break;
        if (((BYTE *)buffer)[4] & 1) p->light = ((BYTE *)buffer)[1];
        if ((((BYTE *)buffer)[4] & 2) && p->feeder && memcmp(&p->rumble, (BYTE *)buffer + 2, sizeof p->rumble)) {
            memcpy(&p->rumble, (BYTE *)buffer + 2, sizeof p->rumble);
            p->shaken = TRUE;
            TellRumble(p);
        }
        break;
    case IOCTL_HIDDRIVR_RUMBLE:
        if (!p->feeder || WdfRequestGetFileObject(request) != p->feeder) { s = STATUS_ACCESS_DENIED; break; }
        s = WdfRequestRetrieveOutputBuffer(request, sizeof(HIDDRIVR_RUMBLE), &buffer, NULL);
        if (NT_SUCCESS(s)) s = WdfRequestForwardToIoQueue(request, p->waiting);
        if (!NT_SUCCESS(s)) break;
        TellRumble(p);
        return; // it waits
    case GET_INFORMATION:
    case GET_CAPABILITIES:
    case GET_LED:
    case GET_STATE:
    case GET_BATTERY:
        n = Answer(p, code, answer);
        s = WdfRequestRetrieveOutputBuffer(request, n, &buffer, NULL);
        if (NT_SUCCESS(s)) memcpy(buffer, answer, n); else n = 0;
        break;
    default:
        s = STATUS_INVALID_DEVICE_REQUEST;
    }
    WdfRequestCompleteWithInformation(request, s, n);
}
