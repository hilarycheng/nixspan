// Host tool only. Never linked into Fish.
fn main() -> std::io::Result<()> {
    let script = std::env::current_exe()?.with_extension("orig.sh");
    let status = std::process::Command::new(
        std::env::var_os("NIXSPAN_BASH").unwrap_or_else(|| "bash.exe".into()),
    )
        .args(["--noprofile", "--norc"])
        .arg(script)
        .args(std::env::args_os().skip(1))
        .status()?;
    std::process::exit(status.code().unwrap_or(1));
}
