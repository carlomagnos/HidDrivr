// Everything the pad has to do, through Windows' own XInput. Needs no administrator.
// The first plug-in after installing has to be seen, so run this first.
#include <windows.h>
#include <cfgmgr32.h>
#include <sddl.h>
#include <xinput.h>
#include <stdio.h>
#include <stdlib.h>
#include "../driver/hiddrivr.h"

static int bad;
static LARGE_INTEGER freq;
static LONGLONG Now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static double Us(LONGLONG t) { return t * 1e6 / freq.QuadPart; }
static void Check(int ok, const char *what) { printf("%s %s\n", ok ? "ok    " : "FAILED", what); bad += !ok; }
static int Seen(void) { XINPUT_STATE s; return !XInputGetState(0, &s); }
static double Until(int want) { LONGLONG a = Now(); while (Seen() != want) { if (Us(Now() - a) > 3e6) return -1; Sleep(1); } return Us(Now() - a) / 1000; }

static HANDLE Open(DWORD flags)
{
    static WCHAR list[1024];
    CM_Get_Device_Interface_ListW((GUID *)&HIDDRIVR_FEED, NULL, list, 1024, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    return CreateFileW(list, GENERIC_READ | GENERIC_WRITE, 3, NULL, OPEN_EXISTING, flags, NULL);
}

static BOOL Io(HANDLE h, DWORD code, void *in, DWORD n, void *out, DWORD m)
{
    DWORD got; OVERLAPPED o = { 0 }; BOOL ok;
    o.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok = DeviceIoControl(h, code, in, n, out, m, &got, &o) || (GetLastError() == ERROR_IO_PENDING && GetOverlappedResult(h, &o, &got, TRUE));
    n = GetLastError(); CloseHandle(o.hEvent); SetLastError(n);
    return ok;
}
static BOOL Feed(HANDLE h, HIDDRIVR_PAD *p) { return Io(h, (DWORD)IOCTL_HIDDRIVR_FEED, p, sizeof *p, NULL, 0); }
static int Same(HANDLE h, HIDDRIVR_PAD *p) { XINPUT_STATE s; return Feed(h, p) && !XInputGetState(0, &s) && !memcmp(&s.Gamepad, p, sizeof *p); }

// Rumble comes back within a second, or -1.
static double Rumble(HANDLE h, WORD strong, WORD weak, HIDDRIVR_RUMBLE *r)
{
    OVERLAPPED o = { 0 }; DWORD got; LONGLONG a; double us = -1;
    XINPUT_VIBRATION v = { strong, weak };
    o.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    DeviceIoControl(h, (DWORD)IOCTL_HIDDRIVR_RUMBLE, NULL, 0, r, sizeof *r, &got, &o);
    a = Now();
    XInputSetState(0, &v);
    if (!WaitForSingleObject(o.hEvent, 1000)) us = Us(Now() - a); else CancelIo(h);
    GetOverlappedResult(h, &o, &got, TRUE);
    CloseHandle(o.hEvent);
    return us;
}

static int Order(const void *a, const void *b) { double d = *(double *)a - *(double *)b; return (d > 0) - (d < 0); }
static void Show(const char *what, double *v, int n) { qsort(v, n, sizeof *v, Order); printf("       %-28s median %6.1f  99%% %6.1f  worst %7.1f us  (%d)\n", what, v[n / 2], v[n * 99 / 100], v[n - 1], n); }

#define N 10000
static double took[N], call[N];
static volatile LONGLONG sent, arrived;
static volatile LONG stop;
static DWORD WINAPI Game(void *x)
{
    XINPUT_STATE s; WORD last = 0; (void)x;
    while (!stop) if (!XInputGetState(0, &s) && s.Gamepad.wButtons != last) { last = s.Gamepad.wButtons; InterlockedExchange64(&arrived, Now()); }
    return 0;
}

int main(int argc, char **argv)
{
    HIDDRIVR_PAD p = { 0 }, zero = { 0 };
    HIDDRIVR_RUMBLE r = { 0 };
    HANDLE h, t;
    double ms, us;
    int ok, i;
    (void)argv;
    QueryPerformanceFrequency(&freq);
    if (argc > 1) { h = Open(FILE_FLAG_OVERLAPPED); p.buttons = XINPUT_GAMEPAD_A; Feed(h, &p); Sleep(60000); return 0; } // the feeder that crashes

    Check(!Seen(), "no pad before it is plugged in");
    h = Open(FILE_FLAG_OVERLAPPED);
    if (h == INVALID_HANDLE_VALUE) { printf("can't open it: error %lu\n", GetLastError()); return 1; }
    ms = Until(1);
    printf("       first plug-in seen after %.1f ms\n", ms);
    Check(ms >= 0, "a program that already looked sees the first plug-in");
    if (ms < 0) return 1;
    for (i = 1, ok = 1; i < XUSER_MAX_COUNT; i++) { XINPUT_STATE s; ok &= XInputGetState(i, &s) == ERROR_DEVICE_NOT_CONNECTED; }
    Check(ok, "it is one pad, in the first slot");

    for (i = 0, ok = 1; i < 16; i++) if (i != 10 && i != 11) { p = zero; p.buttons = (USHORT)(1 << i); if (!Same(h, &p)) { ok = 0; printf("       button bit %d\n", i); } }
    p = zero; p.buttons = 0xF3FF; ok &= Same(h, &p);
    Check(ok, "each of the 14 buttons, and all together");
    for (i = 0, ok = 1, p = zero; i < 256; i++) { p.leftTrigger = (BYTE)i; p.rightTrigger = (BYTE)(255 - i); ok &= Same(h, &p); }
    Check(ok, "every value of both triggers");
    for (int axis = 0; axis < 4; axis++) for (i = -32768, p = zero; i <= 32767; i += i == 32640 ? 127 : 64) { (&p.leftX)[axis] = (SHORT)i; ok &= Same(h, &p); }
    Check(ok, "each stick direction, from end to end");

    us = Rumble(h, 65535, 0x4000, &r);
    printf("       rumble back after %.0f us: strong %u weak %u\n", us, r.strong, r.weak);
    Check(us >= 0 && r.strong == 255 && r.weak == 0x40, "rumble comes back, both motors");
    { XINPUT_VIBRATION v = { 0x1200, 0x3400 }; XInputSetState(0, &v); v.wLeftMotorSpeed = 0; XInputSetState(0, &v); }
    Io(h, (DWORD)IOCTL_HIDDRIVR_RUMBLE, NULL, 0, &r, sizeof r);
    Check(r.strong == 0 && r.weak == 0x34, "asking late gets the latest rumble");
    us = Rumble(h, 0, 0, &r);
    Check(us >= 0 && !r.strong && !r.weak, "and it stops");

    { BYTE few[4] = { 1, 1, 0, 0 }, out[64]; HANDLE g; WCHAR path[512]; static const GUID x = { 0xec87f1e3, 0xc13b, 0x4100, { 0xb5, 0xf7, 0x8b, 0x84, 0xd5, 0x42, 0x60, 0xcb } };
      ok = !Io(h, (DWORD)IOCTL_HIDDRIVR_FEED, few, 4, NULL, 0) && !Io(h, (DWORD)IOCTL_HIDDRIVR_RUMBLE, NULL, 0, out, 1);
      CM_Get_Device_Interface_ListW((GUID *)&x, NULL, path, 512, 0);
      g = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 3, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
      ok &= g != INVALID_HANDLE_VALUE && !Feed(g, &p) && !Io(g, (DWORD)IOCTL_HIDDRIVR_RUMBLE, NULL, 0, out, 64);
      ok &= !Io(g, 0x8000E00C, few, 3, out, 28) && !Io(g, 0x8000A010, few, 4, NULL, 0) && !Io(g, 0x8000E0FC, few, 3, out, 64) && !Io(g, 0x8000E014, few, 3, out, 29);
      ok &= Io(g, 0x8000E00C, few, 3, out, 29);
      CloseHandle(g);
      Check(ok, "short and unknown requests, and feeding from a game's side, are refused"); }
    Check(Open(0) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_BUSY, "a second feeder is refused");
    p = zero; p.buttons = XINPUT_GAMEPAD_B; Feed(h, &p);
    CloseHandle(h);
    ms = Until(0);
    printf("       gone after %.1f ms\n", ms);
    Check(ms >= 0, "closing the feeder unplugs it");

    { HANDLE me, low; PSID sid; TOKEN_MANDATORY_LABEL l;
      OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &me);
      DuplicateTokenEx(me, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &low);
      ConvertStringSidToSidW(L"S-1-16-4096", &sid);
      l.Label.Sid = sid; l.Label.Attributes = SE_GROUP_INTEGRITY;
      ok = SetTokenInformation(low, TokenIntegrityLevel, &l, sizeof l + GetLengthSid(sid)) && SetThreadToken(NULL, low);
      h = Open(0); i = (int)GetLastError(); RevertToSelf();
      printf("       a sandboxed program: error %d\n", i);
      Check(ok && h == INVALID_HANDLE_VALUE && i == ERROR_ACCESS_DENIED, "a sandboxed program can't feed it"); }

    { WCHAR me[MAX_PATH + 8]; STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi; XINPUT_STATE s = { 0 };
      GetModuleFileNameW(NULL, me, MAX_PATH); wcscat_s(me, MAX_PATH + 8, L" crash");
      CreateProcessW(NULL, me, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
      ok = Until(1) >= 0; Sleep(100); XInputGetState(0, &s); ok &= s.Gamepad.wButtons == XINPUT_GAMEPAD_A;
      TerminateProcess(pi.hProcess, 1); ms = Until(0);
      printf("       gone %.1f ms after the crash\n", ms);
      Check(ok && ms >= 0, "a feeder that crashes unplugs it");
      h = Open(FILE_FLAG_OVERLAPPED); ok = Until(1) >= 0; XInputGetState(0, &s);
      Check(ok && !s.Gamepad.wButtons, "and nothing stays pressed for the next one"); }

    // From just before feeding until another thread, asking all the time, has it from XInput.
    t = CreateThread(NULL, 0, Game, NULL, 0, NULL);
    p = zero; Sleep(100);
    for (i = 0, ok = 0; i < N; i++) {
        LONGLONG a, end;
        a = Now(); while (Us(Now() - a) < 200 + rand() % 800) YieldProcessor();
        arrived = 0; p.buttons ^= XINPUT_GAMEPAD_A; sent = Now();
        Feed(h, &p); call[i] = Us(Now() - sent);
        end = Now(); while (!arrived && Us(Now() - end) < 1e6) YieldProcessor();
        if (arrived) took[ok++] = Us(arrived - sent);
    }
    stop = 1; WaitForSingleObject(t, 2000);
    Check(ok == N, "all 10,000 presses arrive");
    if (ok) Show("press until XInput has it", took, ok);
    Show("feeding alone", call, N);
    for (i = 0; i < N; i++) { XINPUT_STATE s; LONGLONG a = Now(); XInputGetState(0, &s); call[i] = Us(Now() - a); }
    Show("one XInputGetState", call, N);
    CloseHandle(h);
    Check(Until(0) >= 0, "unplugged at the end");
    printf(bad ? "%d FAILED\n" : "all passed\n", bad);
    return bad;
}
