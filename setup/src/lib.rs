//! What the setup and the uninstaller share. Both run as administrator, so they trust nothing that a
//! normal program can change: not the environment, not the current folder, not the folder they are in.
use std::ffi::{OsString, c_void};
use std::os::windows::{ffi::OsStringExt, process::CommandExt};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::ptr::{null, null_mut};
use std::sync::atomic::{AtomicBool, Ordering};
use windows_sys::Win32::Foundation::{ERROR_ALREADY_EXISTS, ERROR_FILE_NOT_FOUND, GetLastError, HWND, LPARAM, S_FALSE, S_OK, WPARAM};
use windows_sys::Win32::System::Com::CoTaskMemFree;
use windows_sys::Win32::System::Registry::*;
use windows_sys::Win32::System::SystemInformation::{GetSystemDirectoryW, GetSystemWindowsDirectoryW};
use windows_sys::Win32::System::Threading::{CREATE_NO_WINDOW, CreateMutexW};
use windows_sys::Win32::UI::Controls::*;
use windows_sys::Win32::UI::Shell::{FOLDERID_ProgramFiles, SHGetKnownFolderPath};
use windows_sys::Win32::UI::WindowsAndMessaging::SendMessageW;
use windows_sys::core::HRESULT;

pub type Res<T> = Result<T, String>;
pub const NAME: &str = "HidDrivr";
/// What uninstall.ps1 answers when a program still has the controller open.
pub const RESTART: i32 = 3010;
const KEY: &str = r"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\HidDrivr";

pub fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain([0]).collect()
}

/// A folder that Windows itself names, not the environment.
fn folder(ask: unsafe extern "system" fn(*mut u16, u32) -> u32) -> Res<PathBuf> {
    let mut b = [0u16; 260];
    let n = unsafe { ask(b.as_mut_ptr(), b.len() as u32) } as usize;
    if n == 0 || n >= b.len() {
        return Err("Windows didn't say where its folder is".into());
    }
    Ok(OsString::from_wide(&b[..n]).into())
}

/// Where it is installed: only administrators can change what is in Program Files.
pub fn home() -> Res<PathBuf> {
    let mut p = null_mut();
    let r = unsafe { SHGetKnownFolderPath(&FOLDERID_ProgramFiles, 0, null_mut(), &mut p) };
    let path = (r == S_OK && !p.is_null()).then(|| {
        let n = (0..).take_while(|i| unsafe { *p.add(*i) } != 0).count();
        PathBuf::from(OsString::from_wide(unsafe { std::slice::from_raw_parts(p, n) })).join(NAME)
    });
    unsafe { CoTaskMemFree(p as *const c_void) };
    path.ok_or_else(|| "Windows didn't say where Program Files is".into())
}

/// Windows PowerShell, with an environment that nobody else had a say in.
pub fn powershell() -> Res<Command> {
    let (system, windows) = (folder(GetSystemDirectoryW)?, folder(GetSystemWindowsDirectoryW)?);
    let mut c = Command::new(system.join(r"WindowsPowerShell\v1.0\powershell.exe"));
    c.env_clear()
        .env("SystemRoot", &windows)
        .env("windir", &windows)
        .env("PATH", &system)
        .env("PATHEXT", ".EXE")
        .env("TEMP", windows.join("Temp"))
        .env("TMP", windows.join("Temp"))
        .current_dir(&system)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .creation_flags(CREATE_NO_WINDOW)
        .args(["-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass"]);
    Ok(c)
}

/// Runs a script of ours in `dir`, and returns its exit code and what it said.
pub fn script(dir: &Path, name: &str) -> Res<(i32, String)> {
    let log = dir.join("setup.log");
    let _ = std::fs::remove_file(&log);
    let status = powershell()?.arg("-File").arg(dir.join(name)).arg("-Log").arg(&log).status();
    let said = std::fs::read(&log).map(|b| String::from_utf8_lossy(&b).trim_start_matches('\u{feff}').trim().to_string());
    let _ = std::fs::remove_file(&log);
    let code = status.map_err(|e| format!("Windows PowerShell didn't start: {e}"))?.code().unwrap_or(-1);
    Ok((code, said.unwrap_or_else(|_| format!("Windows PowerShell ended with {code}."))))
}

/// Puts it among Windows' installed apps.
pub fn register(uninstaller: &Path, kilobytes: u32) -> Res<()> {
    let quoted = format!("\"{}\"", uninstaller.display());
    let quiet = format!("{quoted} /S");
    let place = uninstaller.parent().unwrap_or(uninstaller).display().to_string();
    let texts = [
        ("DisplayName", NAME),
        ("DisplayVersion", env!("CARGO_PKG_VERSION")),
        ("Publisher", "carlomagnos"),
        ("URLInfoAbout", "https://github.com/carlomagnos/HidDrivr"),
        ("InstallLocation", &place),
        ("UninstallString", &quoted),
        ("QuietUninstallString", &quiet),
    ];
    let mut key = null_mut();
    let r = unsafe { RegCreateKeyExW(HKEY_LOCAL_MACHINE, wide(KEY).as_ptr(), 0, null(), REG_OPTION_NON_VOLATILE, KEY_WRITE, null(), &mut key, null_mut()) };
    if r != 0 {
        return Err(format!("it couldn't be added to the installed apps: error {r}"));
    }
    let mut bad = 0;
    for (name, text) in texts {
        let v = wide(text);
        bad |= unsafe { RegSetValueExW(key, wide(name).as_ptr(), 0, REG_SZ, v.as_ptr().cast(), v.len() as u32 * 2) };
    }
    for (name, number) in [("NoModify", 1), ("NoRepair", 1), ("EstimatedSize", kilobytes)] {
        bad |= unsafe { RegSetValueExW(key, wide(name).as_ptr(), 0, REG_DWORD, (&raw const number).cast(), 4) };
    }
    unsafe { RegCloseKey(key) };
    if bad == 0 { Ok(()) } else { Err("it couldn't be added to the installed apps".into()) }
}

pub fn registered() -> bool {
    let mut key = null_mut();
    let there = unsafe { RegOpenKeyExW(HKEY_LOCAL_MACHINE, wide(KEY).as_ptr(), 0, KEY_READ, &mut key) } == 0;
    if there {
        unsafe { RegCloseKey(key) };
    }
    there
}

pub fn unregister() -> Res<()> {
    match unsafe { RegDeleteTreeW(HKEY_LOCAL_MACHINE, wide(KEY).as_ptr()) } {
        0 | ERROR_FILE_NOT_FOUND => Ok(()),
        e => Err(format!("it couldn't be taken off the installed apps: error {e}")),
    }
}

/// Is this the only setup or uninstaller running? Holds on to that until the program ends.
pub fn alone() -> bool {
    let h = unsafe { CreateMutexW(null(), 0, wide(r"Global\HidDrivrSetup").as_ptr()) };
    !h.is_null() && unsafe { GetLastError() } != ERROR_ALREADY_EXISTS
}

const ACT: i32 = 100;

#[derive(Default)]
pub struct Page<'a> {
    pub title: &'a str,
    pub text: &'a str,
    /// Hidden until it is asked for.
    pub more: Option<(&'a str, &'a str)>,
    /// The button that goes on, besides Cancel. Without one there is only Close.
    pub act: Option<&'a str>,
    /// Has to be ticked first.
    pub accept: Option<&'a str>,
    pub error: bool,
}

unsafe extern "system" fn on_page(w: HWND, what: u32, value: WPARAM, _: LPARAM, _: isize) -> HRESULT {
    match what as TASKDIALOG_NOTIFICATIONS {
        TDN_CREATED => _ = unsafe { SendMessageW(w, TDM_ENABLE_BUTTON as u32, ACT as usize, 0) },
        TDN_VERIFICATION_CLICKED => _ = unsafe { SendMessageW(w, TDM_ENABLE_BUTTON as u32, ACT as usize, value as isize) },
        _ => {}
    }
    S_OK
}

/// Shows a page, and returns whether to go on.
pub fn show(p: &Page) -> bool {
    let (window, title, text) = (wide(NAME), wide(p.title), wide(p.text));
    let [act, accept, open, more] = [p.act, p.accept, p.more.map(|m| m.0), p.more.map(|m| m.1)].map(|t| t.map(wide));
    let or_null = |t: &Option<Vec<u16>>| t.as_ref().map_or(null(), |t| t.as_ptr());
    let button = TASKDIALOG_BUTTON { nButtonID: ACT, pszButtonText: or_null(&act) };
    let mut c = TASKDIALOGCONFIG {
        cbSize: size_of::<TASKDIALOGCONFIG>() as u32,
        dwFlags: TDF_ALLOW_DIALOG_CANCELLATION | TDF_EXPAND_FOOTER_AREA,
        dwCommonButtons: if act.is_some() { TDCBF_CANCEL_BUTTON } else { TDCBF_CLOSE_BUTTON },
        pszWindowTitle: window.as_ptr(),
        pszMainInstruction: title.as_ptr(),
        pszContent: text.as_ptr(),
        pszVerificationText: or_null(&accept),
        pszExpandedInformation: or_null(&more),
        pszCollapsedControlText: or_null(&open),
        cxWidth: 280,
        ..Default::default()
    };
    if act.is_some() {
        (c.cButtons, c.pButtons, c.nDefaultButton) = (1, &button, ACT);
    }
    if accept.is_some() {
        c.pfCallback = Some(on_page);
    }
    if p.error {
        c.Anonymous1.pszMainIcon = TD_ERROR_ICON;
    }
    let mut pressed = 0;
    let r = unsafe { TaskDialogIndirect(&c, &mut pressed, null_mut(), null_mut()) };
    r == S_OK && pressed == ACT
}

static DONE: AtomicBool = AtomicBool::new(false);

unsafe extern "system" fn on_wait(w: HWND, what: u32, _: WPARAM, _: LPARAM, _: isize) -> HRESULT {
    let done = DONE.load(Ordering::Acquire);
    match what as TASKDIALOG_NOTIFICATIONS {
        TDN_CREATED => unsafe {
            SendMessageW(w, TDM_ENABLE_BUTTON as u32, ACT as usize, 0);
            SendMessageW(w, TDM_SET_PROGRESS_BAR_MARQUEE as u32, 1, 0);
        },
        TDN_TIMER if done => unsafe {
            SendMessageW(w, TDM_ENABLE_BUTTON as u32, ACT as usize, 1);
            SendMessageW(w, TDM_CLICK_BUTTON as u32, ACT as usize, 0);
        },
        TDN_BUTTON_CLICKED if !done => return S_FALSE, // stays open
        _ => {}
    }
    S_OK
}

/// Does the work while a window says so. It can't be stopped halfway.
pub fn wait<T: Send>(title: &str, work: impl FnOnce() -> T + Send) -> Option<T> {
    DONE.store(false, Ordering::Release);
    std::thread::scope(|s| {
        let t = s.spawn(|| {
            let r = work();
            DONE.store(true, Ordering::Release);
            r
        });
        let (window, title, text, name) = (wide(NAME), wide(title), wide("This takes a few seconds."), wide("Close"));
        let button = TASKDIALOG_BUTTON { nButtonID: ACT, pszButtonText: name.as_ptr() };
        let c = TASKDIALOGCONFIG {
            cbSize: size_of::<TASKDIALOGCONFIG>() as u32,
            dwFlags: TDF_SHOW_MARQUEE_PROGRESS_BAR | TDF_CALLBACK_TIMER,
            pszWindowTitle: window.as_ptr(),
            pszMainInstruction: title.as_ptr(),
            pszContent: text.as_ptr(),
            cButtons: 1,
            pButtons: &button,
            pfCallback: Some(on_wait),
            cxWidth: 280,
            ..Default::default()
        };
        // If the window can't be shown, the work still gets done.
        unsafe { TaskDialogIndirect(&c, null_mut(), null_mut(), null_mut()) };
        t.join().ok()
    })
}

/// The whole program: a page to agree with, the work, and how it went. Returns the exit code.
/// `/S` does the work without asking, for administrators' tools.
pub fn run(first: &Page, doing: &str, done: &str, failed: &str, work: fn() -> Res<bool>) -> i32 {
    let quiet = std::env::args_os().skip(1).any(|a| a.eq_ignore_ascii_case("/S"));
    if !alone() {
        if !quiet {
            show(&Page { title: "HidDrivr's setup is already open", text: "Finish that one first.", error: true, ..Default::default() });
        }
        return 1;
    }
    if !quiet && !show(first) {
        return 2; // they changed their mind
    }
    let r = if quiet { work() } else { wait(doing, work).unwrap_or_else(|| Err("It stopped unexpectedly.".into())) };
    if quiet {
        if let Err(e) = &r {
            eprintln!("{e}");
        }
    } else {
        match &r {
            Ok(false) => _ = show(&Page { title: done, ..Default::default() }),
            Ok(true) => _ = show(&Page { title: done, text: "A program still had it open. Restart Windows to finish.", ..Default::default() }),
            Err(e) => _ = show(&Page { title: failed, text: e, error: true, ..Default::default() }),
        }
    }
    match r {
        Ok(false) => 0,
        Ok(true) => RESTART,
        Err(_) => 1,
    }
}
