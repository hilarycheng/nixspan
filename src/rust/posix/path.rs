//! Unix /c/... drive names plus a private /bin mapped next to fish.exe.
//! No UNC, device namespace, alternate streams or implicit PATH search.
use crate::{Error, Result, errno::from_io};
use std::{
    ffi::OsStr,
    path::{Path, PathBuf},
};

type Mapping = (String, PathBuf);
static MOUNTS: std::sync::OnceLock<Vec<Mapping>> = std::sync::OnceLock::new();

pub unsafe fn init_mounts(get: unsafe extern "C" fn(usize, bool) -> *const u16) -> Result<()> {
    let mut table = Vec::new();
    for i in 0..16 {
        let read = |target| -> Result<String> {
            let p = unsafe { get(i, target) };
            if p.is_null() {
                return Ok(String::new());
            }
            let len = (0..260).find(|&j| unsafe { *p.add(j) == 0 }).ok_or(Error::EINVAL)?;
            String::from_utf16(unsafe { std::slice::from_raw_parts(p, len) }).map_err(|_| Error::EILSEQ)
        };
        let prefix = read(false)?;
        if prefix.is_empty() {
            break;
        }
        table.push((prefix, PathBuf::from(read(true)?)));
    }
    MOUNTS.set(table).map_err(|_| Error::EINVAL)
}

fn mounts() -> &'static [Mapping] {
    MOUNTS.get().map(Vec::as_slice).unwrap_or_default()
}

fn mapped(s: &str) -> Option<(&Path, &str)> {
    mounts().iter().filter_map(|(key, base)| {
        let tail = s.strip_prefix(key)?;
        let tail = if key == "/" || tail.is_empty() { tail } else { tail.strip_prefix('/')? };
        Some((base.as_path(), tail))
    }).min_by_key(|(_, tail)| tail.len())
}

pub fn bin() -> Result<PathBuf> {
    if let Some((root, _)) = mapped("/bin") {
        return Ok(root.to_owned());
    }
    let exe = std::env::current_exe().map_err(from_io)?;
    Ok(exe.parent().ok_or(Error::ENOENT)?.join("utils"))
}

pub fn command(s: &str) -> Result<&str> {
    let name = s.strip_prefix("/bin/").or_else(|| {
        if mounts().is_empty() { None } else { s.strip_prefix("/usr/bin/") }
    }).ok_or(Error::EACCES)?;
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
// Only mounted installations can supply scripts. A directory, broken link,
// access failure or rejected PE at the preferred .exe must still win.
pub(crate) fn installed_script(name: &str) -> Option<(PathBuf, crate::fs::Script)> {
    if mounts().is_empty() || crate::interop::CONSOLE_TOOLS.contains(&name) {
        return None;
    }
    let dir = bin().ok()?;
    let err = std::fs::symlink_metadata(dir.join(format!("{name}.exe"))).err()?;
    if err.kind() != std::io::ErrorKind::NotFound {
        return None;
    }
    let path = dir.join(name);
    let script = crate::fs::probe_script(&path, true)?;
    Some((path, script))
}
pub fn unix(path: &Path) -> Result<PathBuf> {
    let text = path.to_str().ok_or(Error::EILSEQ)?;
    let s = text.strip_prefix(r"\\?\").unwrap_or(text);
    let p = Path::new(s);
    if let Some((key, tail)) = mounts().iter().filter_map(|(key, base)| {
        p.strip_prefix(base).ok().map(|tail| (key, tail))
    }).min_by_key(|(_, tail)| tail.as_os_str().len()) {
        let tail = tail.to_str().ok_or(Error::EILSEQ)?.replace('\\', "/");
        return Ok(if tail.is_empty() { key.clone() } else { format!("{}/{tail}", key.trim_end_matches('/')) }.into());
    }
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
    resolve(path.as_ref(), true)
}

// Run metadata and access checks on the preferred image first. The common
// case needs no extra attributes query. Recheck a miss without following
// links so a dangling .exe cannot silently select a different command.
pub(crate) fn lookup<T>(path: &Path, check: impl Fn(&Path) -> std::io::Result<T>) -> std::io::Result<T> {
    let image = resolve(path, false)?;
    match check(&image) {
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => {
            let command = path.to_str().and_then(|s| command(s).ok());
            match command.and_then(installed_script) {
                Some((script, _)) => check(&script),
                None => Err(e),
            }
        }
        result => result,
    }
}

fn resolve(path: &Path, scripts: bool) -> Result<PathBuf> {
    let s = path.to_str().ok_or(Error::EILSEQ)?;
    if s.is_empty() {
        return Err(Error::ENOENT);
    }
    if s.len() > 32766 || s.contains('\0') {
        return Err(Error::EINVAL);
    }
    let s = if !mounts().is_empty() && (s == "/usr/bin" || s.starts_with("/usr/bin/")) {
        &s[4..]
    } else { s };
    match s {
        "/bin" | "/bin/" => return bin(),
        "/dev/null" => return Ok("NUL".into()),
        "/tmp" | "/tmp/" if mounts().is_empty() => return Ok(std::env::temp_dir()),
        _ => {}
    }
    if s.starts_with("/bin/") {
        let name = command(s)?;
        if let Some(image) = crate::interop::image(name)? {
            return Ok(image);
        }
        if scripts {
            if let Some((path, _)) = installed_script(name) {
                return Ok(path);
            }
        }
        return Ok(bin()?.join(format!("{name}.exe")));
    }
    let drive = |b: u8| b.is_ascii_alphabetic();
    let b = s.as_bytes();
    let absolute_drive = b[0] == b'/' && b.get(1).is_some_and(|&c| drive(c))
        && b.get(2).is_none_or(|&c| c == b'/');
    let (base, tail) = if let Some((base, tail)) = mapped(s).filter(|_| !absolute_drive) {
        if tail.split(['/', '\\']).any(|part| part == "..") || s.starts_with("//") {
            return Err(Error::EACCES);
        }
        (base.to_owned(), tail)
    } else if let Some(tail) = s.strip_prefix("/tmp/") {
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
