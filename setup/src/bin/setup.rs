//! The setup: one file with everything in it. install.ps1 does the work, so that installing with or
//! without this setup does the same.
#![windows_subsystem = "windows"]
use common::*;
use std::fs;
use std::path::Path;

macro_rules! built {
    ($p:literal) => {
        include_bytes!(concat!(env!("CARGO_MANIFEST_DIR"), "/../", $p))
    };
}
const UNINSTALLER: &str = "HidDrivr-Uninstall.exe";
/// Only needed while installing.
const PARTS: [(&str, &[u8]); 5] = [
    (r"package\hiddrivr.dll", built!("out/package/hiddrivr.dll")),
    (r"package\hiddrivr.inf", built!("out/package/hiddrivr.inf")),
    (r"package\hiddrivr.cat", built!("out/package/hiddrivr.cat")),
    ("device.exe", built!("out/device.exe")),
    ("install.ps1", built!("install.ps1")),
];
/// These stay.
const FILES: [(&str, &[u8]); 4] = [
    (UNINSTALLER, built!("out/HidDrivr-Uninstall.exe")),
    ("uninstall.ps1", built!("uninstall.ps1")),
    ("hiddrivr.h", built!("driver/hiddrivr.h")),
    ("LICENSE.txt", built!("LICENSE")),
];

fn install_in(home: &Path) -> Res<()> {
    fs::create_dir_all(home.join("package")).map_err(|e| format!("The folder couldn't be made: {e}"))?;
    for (name, bytes) in PARTS.iter().chain(&FILES) {
        fs::write(home.join(name), bytes).map_err(|e| format!("{name} couldn't be written: {e}"))?;
    }
    let (code, said) = script(home, "install.ps1")?;
    if code != 0 {
        return Err(said);
    }
    let size: usize = FILES.iter().map(|f| f.1.len()).sum();
    register(&home.join(UNINSTALLER), size.div_ceil(1024) as u32).inspect_err(|_| _ = script(home, "uninstall.ps1"))
}

fn install() -> Res<bool> {
    let home = home()?;
    let before = registered();
    let r = install_in(&home);
    for (name, _) in PARTS {
        let _ = fs::remove_file(home.join(name));
    }
    let _ = fs::remove_dir(home.join("package"));
    // Someone who had it before keeps the uninstaller, in case something of it is still there.
    if r.is_err() && !before {
        for (name, _) in FILES {
            let _ = fs::remove_file(home.join(name));
        }
        let _ = fs::remove_dir(&home);
    }
    r.map(|()| false)
}

fn main() {
    let first = Page {
        title: "Install HidDrivr?",
        text: "It adds a virtual Xbox controller driver to this PC.\n\n\
            Use it at your own risk. Some games, apps and other software don't allow virtual controllers, and may ban your \
            account. Check their rules first. The authors aren't responsible for any consequence of using it.\n\n\
            Windows only installs signed drivers. So this makes a certificate on this PC, trusts it, signs this driver with \
            it, and destroys its private key. Uninstalling removes the driver and the certificate.\n\n\
            By installing it, you accept this and the license.",
        more: Some(("License", include_str!("../../../LICENSE"))),
        act: Some("Accept and install"),
        ..Default::default()
    };
    let code = run(&first, "Installing HidDrivr…", "HidDrivr is installed", "HidDrivr wasn't installed", install);
    std::process::exit(code);
}
