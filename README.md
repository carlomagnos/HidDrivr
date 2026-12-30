# HidDrivr

A virtual Xbox controller for Windows 11. Your program sends the buttons and sticks, and games that use
XInput see a controller in the first free slot. Rumble comes back to your program.

- **No kernel driver.** It runs in user mode (UMDF 2), in a Windows process of its own.
- **Fast.** From sending a press to a game reading it through XInput: 0.14 ms median, 0.36 ms for 99% of
  10,000 presses, on a Ryzen 5 3400G.
- **Idle when nothing asks.** No threads and no timers.
- **Nothing stays pressed.** When your program closes or crashes, the controller is unplugged.
- **Closed to others.** Only the user who installed it can send input. Sandboxed programs can't.
- **Windows protections stay on.** It works with Secure Boot and memory integrity on, without test mode.

## Install

You need Windows 11 on an x64 PC, and administrator rights once.

Download **HidDrivr-Setup.exe** from [Releases](../../releases/latest) and open it. If Windows says it
protected your PC, choose **More info**, then **Run anyway**: the setup isn't signed by a company Windows knows.

To remove it, open Windows Settings, **Apps**, **Installed apps**, and uninstall HidDrivr. That removes the
driver, its device and its certificate.

### Without the setup

Download the zip instead, extract it, open PowerShell in that folder and run:

```powershell
powershell -ExecutionPolicy Bypass -File install.ps1
```

`uninstall.ps1` removes it the same way.

### What the installer trusts

Windows only installs signed drivers. The installer makes a certificate on your PC that can only sign code,
adds it to the PC's trusted certificates, signs this driver with it, and destroys its private key at once.
No key is shared between PCs, and nothing else can be signed with yours. Uninstalling removes the certificate.

## Use it

Copy [`driver/hiddrivr.h`](driver/hiddrivr.h) into your project. Then:

1. Find the device with `CM_Get_Device_Interface_List` and `HIDDRIVR_FEED`.
2. Open it. The controller is plugged in for as long as the handle is open.
3. Send a `HIDDRIVR_PAD` with `IOCTL_HIDDRIVR_FEED` whenever something changes. The values are those of
   `XINPUT_GAMEPAD`.
4. For rumble, open it for overlapped use and keep one `IOCTL_HIDDRIVR_RUMBLE` waiting. It answers when a
   game changes the motors.

```c
HIDDRIVR_PAD pad = { 0 };
pad.buttons = XINPUT_GAMEPAD_A;
DeviceIoControl(feed, (DWORD)IOCTL_HIDDRIVR_FEED, &pad, sizeof pad, NULL, 0, &n, NULL);
```

[`example/press-a.c`](example/press-a.c) is a complete program. Your program doesn't need administrator rights.

| Error when opening | Meaning |
|---|---|
| 5, access denied | another user installed the driver, or your program is sandboxed |
| 170, busy | another program is already sending input |

## Limits

- One controller.
- XInput only. Programs that use DirectInput, Windows.Gaming.Input or a browser's Gamepad API don't see it.
- No Guide button.

## Use at your own risk

Some games, apps and other software don't allow virtual controllers, and may block them or ban your account.
Check their rules first. If you use HidDrivr where it isn't allowed, you do so at your own risk.

HidDrivr comes without any warranty. You use it at your own risk, and its authors aren't responsible for bans,
lost accounts, damage or any other consequence of using it. See the [license](LICENSE).

## Build

You need Visual Studio with C++ and the Windows SDK 10.0.26100. The first command downloads Microsoft's
driver kit into `wdk\`, without installing it.

```powershell
powershell -ExecutionPolicy Bypass -File tools\get-wdk.ps1
```

```powershell
.\build.cmd
```

With [Rust](https://rustup.rs) installed, it also makes `out\HidDrivr-Setup.exe`. Without it, `install.ps1`
installs what you built. `out\full.exe` checks everything the controller does, and
measures it. [How it works](docs/HOW-IT-WORKS.md) explains the driver.

## License

[MIT](LICENSE). Xbox is a trademark of Microsoft. This project isn't affiliated with Microsoft.
