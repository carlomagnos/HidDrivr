fn main() {
    let dir = std::env::var("CARGO_MANIFEST_DIR").unwrap_or_default();
    println!("cargo:rerun-if-changed=setup.manifest");
    for arg in [
        "/MANIFEST:EMBED",
        &format!("/MANIFESTINPUT:{dir}\\setup.manifest"),
        "/MANIFESTUAC:NO", // the manifest has it
        // Windows only looks for DLLs in System32, not next to the setup, where another program could put one.
        "/DEPENDENTLOADFLAG:0x800",
        "/guard:cf",
        "/CETCOMPAT",
    ] {
        println!("cargo:rustc-link-arg-bins={arg}");
    }
}
