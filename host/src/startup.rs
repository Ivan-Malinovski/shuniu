use anyhow::Result;
const LABEL: &str = "org.shuniu.desktop";
#[cfg(windows)]
fn key() -> winreg::RegKey {
    winreg::RegKey::predef(winreg::enums::HKEY_CURRENT_USER)
}
#[cfg(windows)]
const RUN: &str = r"Software\Microsoft\Windows\CurrentVersion\Run";
#[cfg(windows)]
pub fn enabled() -> bool {
    key()
        .open_subkey(RUN)
        .and_then(|k| k.get_value::<String, _>(LABEL))
        .is_ok()
}
#[cfg(windows)]
pub fn configure(on: bool) -> Result<()> {
    let (k, _) = key().create_subkey(RUN)?;
    if on {
        k.set_value(
            LABEL,
            &format!("\"{}\" --tray", std::env::current_exe()?.display()),
        )?
    } else if enabled() {
        k.delete_value(LABEL)?
    }
    Ok(())
}
#[cfg(unix)]
fn path() -> Result<std::path::PathBuf> {
    let home = std::env::home_dir().ok_or_else(|| anyhow::anyhow!("home unavailable"))?;
    if cfg!(target_os = "macos") {
        Ok(home.join(format!("Library/LaunchAgents/{LABEL}.plist")))
    } else {
        Ok(std::env::var_os("XDG_CONFIG_HOME")
            .map(std::path::PathBuf::from)
            .filter(|p| p.is_absolute())
            .unwrap_or(home.join(".config"))
            .join(format!("autostart/{LABEL}.desktop")))
    }
}
#[cfg(unix)]
pub fn enabled() -> bool {
    path().is_ok_and(|p| p.is_file())
}
#[cfg(unix)]
pub fn configure(on: bool) -> Result<()> {
    let p = path()?;
    if !on {
        if p.exists() {
            std::fs::remove_file(p)?
        }
        return Ok(());
    }
    let exe = std::env::current_exe()?
        .into_os_string()
        .into_string()
        .map_err(|_| anyhow::anyhow!("unsupported path"))?;
    let data = if cfg!(target_os = "macos") {
        let x = exe
            .replace('&', "&amp;")
            .replace('<', "&lt;")
            .replace('>', "&gt;");
        format!(
            r#"<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict><key>Label</key><string>{LABEL}</string><key>ProgramArguments</key><array><string>{x}</string><string>--tray</string></array><key>RunAtLoad</key><true/></dict></plist>"#
        )
    } else {
        anyhow::ensure!(!exe.contains(['\n', '\r', '"', '`', '$', '\\']));
        format!(
            "[Desktop Entry]\nType=Application\nName=Shuniu\nExec=\"{}\" --tray\n",
            exe.replace('%', "%%")
        )
    };
    std::fs::create_dir_all(p.parent().unwrap())?;
    std::fs::write(p, data)?;
    Ok(())
}
