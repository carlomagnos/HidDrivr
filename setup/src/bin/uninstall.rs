//! The uninstaller, which Windows starts from its installed apps.
#![windows_subsystem = "windows"]
use common::*;

fn uninstall() -> Res<bool> {
    let home = home()?;
    let (code, said) = script(&home, "uninstall.ps1")?;
    if code != 0 && code != RESTART {
        return Err(said);
    }
    unregister()?;
    Ok(code == RESTART)
}

/// A program can't delete itself, so this waits for it to end, and then removes our folder.
fn sweep() -> Res<()> {
    let home = home()?.display().to_string().replace('\'', "''");
    let me = std::process::id();
    let what = format!("Wait-Process -Id {me} -Timeout 600 -ErrorAction SilentlyContinue; Remove-Item -LiteralPath '{home}' -Recurse -Force");
    powershell()?.args(["-Command", &what]).spawn().map(|_| ()).map_err(|e| e.to_string())
}

fn main() {
    let first = Page {
        title: "Uninstall HidDrivr?",
        text: "This removes the driver, its virtual controller and its certificate from this PC.",
        act: Some("Uninstall"),
        ..Default::default()
    };
    let code = run(&first, "Uninstalling HidDrivr…", "HidDrivr is uninstalled", "HidDrivr wasn't uninstalled completely", uninstall);
    if code == 0 || code == RESTART {
        let _ = sweep(); // at worst an empty shell of it stays behind
    }
    std::process::exit(code);
}
