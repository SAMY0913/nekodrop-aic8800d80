#![windows_subsystem = "windows"]

use std::fs;
use std::io;
use std::os::windows::process::CommandExt;
use std::path::Path;
use std::process::{Command, ExitCode, Stdio};

fn launch() -> io::Result<()> {
    let invalid = || io::Error::from(io::ErrorKind::InvalidInput);
    let mut args = std::env::args_os().skip(1);
    let mode = args.next().ok_or_else(invalid)?;
    if !matches!(mode.to_str(), Some("149" | "6" | "release")) {
        return Err(invalid());
    }
    let pid = args.next().and_then(|arg| arg.to_str()?.parse::<i32>().ok())
        .filter(|pid| *pid > 0).ok_or_else(invalid)?;
    if args.next().is_some() {
        return Err(invalid());
    }
    let exe = std::env::current_exe()?;
    let root = exe.parent().ok_or_else(invalid)?;
    let location = fs::read_to_string(root.join("pwsh.path"))?;
    let pwsh = Path::new(location.trim_start_matches('\u{feff}').trim());
    if !pwsh.is_absolute() || !pwsh.file_name().is_some_and(|n| n.eq_ignore_ascii_case("pwsh.exe")) {
        return Err(invalid());
    }
    let script = root.join("control.ps1");
    if !script.is_file() {
        return Err(io::ErrorKind::NotFound.into());
    }
    Command::new(pwsh)
        .current_dir(root)
        .args(["-NoLogo", "-NoProfile", "-NonInteractive", "-WindowStyle", "Hidden", "-File"])
        .arg(script)
        .arg(mode)
        .arg(pid.to_string())
        .creation_flags(0x08000000) // CREATE_NO_WINDOW
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .spawn()?;
    Ok(())
}

fn main() -> ExitCode {
    match launch() {
        Ok(()) => ExitCode::SUCCESS,
        Err(_) => ExitCode::FAILURE,
    }
}
