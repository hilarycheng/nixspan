//! Unix /c/... drive names plus a private /bin mapped next to fish.exe.
//! No UNC, device namespace, alternate streams or implicit PATH search.
use crate::{Error, Result, errno::from_io};
use std::{
    ffi::OsStr,
    path::{Path, PathBuf},
};

pub fn bin() -> Result<PathBuf> {
    let exe = std::env::current_exe().map_err(from_io)?;
    Ok(exe.parent().ok_or(Error::ENOENT)?.join("sbase"))
}

pub fn command(s: &str) -> Result<&str> {
    let name = s.strip_prefix("/bin/").ok_or(Error::EACCES)?;
    if name.is_empty()
        || name.len() > 64
        || !name
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"-_".contains(&b))
    {
        return Err(Error::ENOENT);
    }
    Ok(name)
}
pub fn unix(path: &Path) -> Result<PathBuf> {
    let text = path.to_str().ok_or(Error::EILSEQ)?;
    let s = text.strip_prefix(r"\\?\").unwrap_or(text);
    let Some((drive, rest)) = s.split_once(':') else {
        return Err(Error::EINVAL);
    };
    if drive.len() != 1
        || !drive.as_bytes()[0].is_ascii_alphabetic()
        || !rest.starts_with(['\\', '/'])
    {
        return Err(Error::EINVAL);
    }
    Ok(format!("/{}{}", drive.to_ascii_lowercase(), rest.replace('\\', "/")).into())
}
pub fn host<P: AsRef<Path>>(path: P) -> Result<PathBuf> {
    let s = path.as_ref().to_str().ok_or(Error::EILSEQ)?;
    if s.is_empty() {
        return Err(Error::ENOENT);
    }
    if s.len() > 32766 || s.contains('\0') {
        return Err(Error::EINVAL);
    }
    match s {
        "/bin" | "/bin/" => return bin(),
        "/dev/null" => return Ok("NUL".into()),
        "/tmp" | "/tmp/" => return Ok(std::env::temp_dir()),
        _ => {}
    }
    if s.starts_with("/bin/") {
        let name = command(s)?;
        if let Some(image) = crate::interop::image(name)? {
            return Ok(image);
        }
        return Ok(bin()?.join(format!("{name}.exe")));
    }
    let drive = |b: u8| b.is_ascii_alphabetic();
    let b = s.as_bytes();
    let (base, tail) = if let Some(tail) = s.strip_prefix("/tmp/") {
        (std::env::temp_dir(), tail)
    } else if b[0] == b'/' {
        if b.len() < 2 || !drive(b[1]) || b.get(2).is_some_and(|&b| b != b'/') {
            return Err(Error::ENOENT);
        }
        (
            PathBuf::from(format!("{}:\\", b[1] as char)),
            s.get(3..).unwrap_or_default(),
        )
    } else if b.len() >= 3 && drive(b[0]) && b[1] == b':' && matches!(b[2], b'\\' | b'/') {
        (PathBuf::from(&s[..3]), &s[3..])
    } else {
        (PathBuf::new(), s)
    };
    if tail.contains(':') || tail.starts_with(['\\', '/']) {
        return Err(Error::EACCES);
    }
    for part in tail.split(['\\', '/']) {
        if matches!(part, "." | ".." | "") {
            continue;
        }
        if part.ends_with([' ', '.']) {
            return Err(Error::EINVAL);
        }
        let name = part
            .split('.')
            .next()
            .unwrap()
            .trim_end()
            .to_ascii_uppercase();
        if matches!(&*name, "NUL" | "PRN" | "CON" | "AUX" | "CONIN$" | "CONOUT$")
            || ["COM", "LPT"].iter().any(|p| {
                name.strip_prefix(p).is_some_and(|suffix| {
                    matches!(
                        suffix,
                        "0" | "1" | "2" | "3" | "4" | "5" | "6" | "7" | "8" | "9" | "¹" | "²" | "³"
                    )
                })
            })
        {
            return Err(Error::EACCES);
        }
    }
    Ok(base.join(OsStr::new(tail)))
}
pub mod env {
    use super::*;
    pub use std::env::*;
    pub fn vars_os() -> impl Iterator<Item = (std::ffi::OsString, std::ffi::OsString)> {
        // Windows injects hidden drive cwd keys such as "=C:". They cannot
        // be represented as name=value pairs in a POSIX environment.
        std::env::vars_os().filter(|(name, _)| !name.as_encoded_bytes().starts_with(b"="))
    }
    pub fn current_dir() -> std::io::Result<PathBuf> {
        Ok(unix(&std::env::current_dir()?)?)
    }
    pub fn set_current_dir<P: AsRef<Path>>(p: P) -> std::io::Result<()> {
        std::env::set_current_dir(host(p)?)
    }
}
