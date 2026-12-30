@echo off
rem Builds everything into out\. Needs Visual Studio with C++, the Windows SDK 10.0.26100, and tools\get-wdk.ps1 run once.
setlocal
cd /d %~dp0
if not exist wdk\c\Include\wdf (
  echo Run this first: powershell -ExecutionPolicy Bypass -File tools\get-wdk.ps1
  exit /b 1
)
set "VS="
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (
  echo Visual Studio with C++ was not found.
  exit /b 1
)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" 10.0.26100.0 >nul || exit /b 1
if exist out\package rmdir /s /q out\package
if not exist out mkdir out
mkdir out\package
set C=cl /nologo /W4 /WX /O2 /GS /guard:cf /MT /DUNICODE /D_UNICODE /Foout\
%C% /LD /DUMDF_VERSION_MAJOR=2 /DUMDF_VERSION_MINOR=15 /external:W0 /external:I wdk\c\Include\wdf\umdf\2.15 ^
  driver\hiddrivr.c /Feout\package\hiddrivr.dll ^
  /link /guard:cf /CETCOMPAT wdk\c\Lib\wdf\umdf\x64\2.15\WdfDriverStubUm.lib ntdll.lib advapi32.lib /IMPLIB:out\hiddrivr.lib || exit /b 1
copy /y driver\hiddrivr.inf out\package >nul
wdk\c\tools\10.0.26100.0\x64\infverif.exe /w out\package\hiddrivr.inf || exit /b 1
wdk\c\bin\10.0.26100.0\x86\Inf2Cat.exe /driver:out\package /os:10_CO_X64,10_NI_X64,10_GE_X64 /uselocaltime || exit /b 1
%C% tools\device.c /Feout\device.exe /link swdevice.lib || exit /b 1
%C% tests\full.c /Feout\full.exe /link xinput.lib cfgmgr32.lib advapi32.lib || exit /b 1
%C% example\press-a.c /Feout\press-a.exe /link cfgmgr32.lib || exit /b 1

rem The setup. The uninstaller goes inside it, so it is built first. Paths of this PC stay out of both.
where cargo >nul 2>nul || (echo Built without the setup, which needs Rust. install.ps1 installs it. & exit /b 0)
set "CARGO_TARGET_DIR=%~dp0out\setup"
set "RUSTFLAGS=-Ctarget-feature=+crt-static -Ccontrol-flow-guard=yes --remap-path-prefix=%USERPROFILE%=home --remap-path-prefix=%CD%=src"
cargo build --locked --release --manifest-path setup\Cargo.toml --bin HidDrivr-Uninstall || exit /b 1
copy /y out\setup\release\HidDrivr-Uninstall.exe out >nul
cargo build --locked --release --manifest-path setup\Cargo.toml --features setup --bin HidDrivr-Setup || exit /b 1
copy /y out\setup\release\HidDrivr-Setup.exe out >nul
echo Built out\HidDrivr-Setup.exe
