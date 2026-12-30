# How it works

    your program --HIDDRIVR_PAD-->   hiddrivr.dll   <--XInputGetState-- game
                 <--rumble--------  in WUDFHost.exe <--XInputSetState--

XInput looks for devices with the interface `{EC87F1E3-C13B-4100-B5F7-8B84D54260CB}` and sends them control
requests. A user-mode driver can offer that interface too, so one small device is enough. Microsoft doesn't
document these requests.

| Request | Code | Answer |
|---|---|---|
| Information | 0x80006000 | one Xbox 360 controller |
| Capabilities | 0x8000E004 | every button, trigger, stick and motor |
| Light | 0x8000E008 | the last one set |
| State | 0x8000E00C | what your program sent last |
| Set state | 0x8000A010 | passes rumble on to your program |
| Battery | 0x8000E018 | wired |
| Guide button | 0x8000E014 | refused |

The driver keeps the latest state and answers when a game asks. Requests run one after another, so it needs
no locks.

## Plugging in

The XInput interface is on only while your program has the feeding side open. Closing it, or crashing, clears
the state and the rumble and switches the interface off.

`tools/device.c` makes the device once, during installation, with `SwDeviceCreate`. The device has its own
container ID, because XInput skips the first slot for a device that belongs to the computer itself.

## Who may do what

- **Any program outside a sandbox** may open the XInput side, as with a real controller.
- **Only the user who installed it** may send input. The driver checks who opens the feeding side: the user
  must match, the program can't be in an app container, and its integrity level must be at least medium.
- **One program at a time** may send input.
- Every request's length is checked.

## Signing

The catalog in a release isn't signed. `install.ps1` signs it on the PC with a new certificate that is limited
to code signing and can't issue other certificates. Only administrators can use the certificate's key, it can't
be exported, and it is deleted right after signing. The installer checks that it is gone, and works from a copy that only administrators can
change.

## Thanks

[HIDMaestro](https://github.com/hifihedgehog/HIDMaestro) showed that a user-mode driver can serve XInput, and
documents its interface. HidDrivr shares no code with it.
