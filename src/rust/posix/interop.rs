//! Explicit console image bindings. Fish resolves these names in its Unix
//! /bin. Neither Windows PATH nor the working directory selects the image.
use crate::{Error, Result, path};
use std::{borrow::Cow, path::PathBuf};
use windows_sys::Win32::System::SystemInformation::GetSystemDirectoryW;

pub(crate) const CONSOLE_TOOLS: &[&str] = &["git", "ssh", "curl", "awk", "nc", "telnet"];

fn hosted(name: &str) -> bool {
    matches!(name, "awk" | "nc" | "telnet")
}

fn system_dir() -> Result<PathBuf> {
    let mut buf = [0u16; 260];
    // SAFETY: GetSystemDirectoryW writes at most the supplied number of units.
    let n = unsafe { GetSystemDirectoryW(buf.as_mut_ptr(), buf.len() as u32) } as usize;
    if n == 0 || n >= buf.len() {
        return Err(Error::EIO);
    }
    Ok(String::from_utf16(&buf[..n])
        .map_err(|_| Error::EILSEQ)?
        .into())
}

pub(crate) fn image(name: &str) -> Result<Option<PathBuf>> {
    if (matches!(name, "git" | "curl") || hosted(name))
        && path::bin()?.join(format!("{name}.nx.dll")).is_file()
    {
        return Ok(None);
    }
    let file = match name {
        "git" => path::bin()?
            .parent()
            .ok_or(Error::ENOENT)?
            .join(r"interop\git\ucrt64\bin\git.exe"),
        "ssh" => system_dir()?.join(r"OpenSSH\ssh.exe"),
        "curl" => system_dir()?.join("curl.exe"),
        name if hosted(name) => path::bin()?
            .parent()
            .ok_or(Error::ENOENT)?
            .join("ports")
            .join(format!("{name}.exe")),
        _ => return Ok(None),
    };
    Ok(Some(file))
}

fn drive_path(s: &str) -> bool {
    let b = s.as_bytes();
    b.len() >= 2 && b[0] == b'/' && b[1].is_ascii_alphabetic() && (b.len() == 2 || b[2] == b'/')
}
fn windows_path(s: &str) -> Result<String> {
    path::host(s)?
        .into_os_string()
        .into_string()
        .map_err(|_| Error::EILSEQ)
}

pub(crate) struct Client<'a> {
    pub image: String,
    name: &'a str,
    next: Arg,
}

#[derive(Clone, Copy)]
enum Arg {
    Option,
    Path,
    Value,
    Literal,
}

impl<'a> Client<'a> {
    pub fn lookup(name: &'a str) -> Result<Option<Self>> {
        let Some(file) = image(name)? else {
            return Ok(None);
        };
        let image = file
            .into_os_string()
            .into_string()
            .map_err(|_| Error::EILSEQ)?;
        if image.encode_utf16().count() >= 260 {
            return Err(Error::ENAMETOOLONG);
        }
        Ok(Some(Self {
            image,
            name,
            next: Arg::Option,
        }))
    }

    pub fn wants_pager_default(&self) -> bool {
        self.name == "git"
    }

    pub fn posix(&self) -> bool {
        hosted(self.name)
    }

    // Only translate arguments known to be paths. Preserve messages, regexes,
    // remote commands and arbitrary text, including words beginning with "/".
    pub fn argument<'b>(&mut self, s: &'b str) -> Result<Cow<'b, str>> {
        match self.next {
            Arg::Literal => (),
            Arg::Value => self.next = Arg::Option,
            Arg::Path => {
                self.next = Arg::Option;
                if drive_path(s) {
                    return Ok(windows_path(s)?.into());
                }
            }
            Arg::Option => {
                // Stop at a subcommand or remote destination. Later text
                // can look like a global option, e.g. a commit message.
                self.next = match (self.name, s) {
                    (_, "--" | "-") => Arg::Literal,
                    (_, arg) if !arg.starts_with('-') => Arg::Literal,
                    ("git", "-C" | "--git-dir" | "--work-tree") => Arg::Path,
                    ("git", "-c" | "--config-env") => Arg::Value,
                    ("ssh", "-F" | "-i" | "-E") => Arg::Path,
                    (
                        "ssh",
                        "-B" | "-b" | "-c" | "-D" | "-e" | "-I" | "-J" | "-L" | "-l" | "-m" | "-O"
                        | "-o" | "-p" | "-Q" | "-R" | "-S" | "-W" | "-w",
                    ) => Arg::Value,
                    _ => Arg::Option,
                };
                if self.name == "git" {
                    for prefix in ["--git-dir=", "--work-tree="] {
                        if let Some(value) = s.strip_prefix(prefix).filter(|p| drive_path(p)) {
                            return Ok(format!("{prefix}{}", windows_path(value)?).into());
                        }
                    }
                }
            }
        }
        Ok(s.into())
    }

    pub fn environment<'b>(&self, s: &'b str) -> Result<Cow<'b, str>> {
        let (key, value) = s.split_once('=').ok_or(Error::EINVAL)?;
        if key.eq_ignore_ascii_case("PATH") {
            // Keep a narrow path for the client's own helper programs. Never
            // import a relative, empty or arbitrary Win32 search component.
            let dir = std::path::Path::new(&self.image)
                .parent()
                .ok_or(Error::EINVAL)?;
            let system = system_dir()?;
            let path = if dir == system {
                system.into_os_string()
            } else {
                std::env::join_paths([dir, &system]).map_err(|_| Error::EINVAL)?
            };
            return Ok(format!("PATH={}", path.to_str().ok_or(Error::EILSEQ)?).into());
        }
        if (key.eq_ignore_ascii_case("HOME") || key.eq_ignore_ascii_case("JAVA_HOME"))
            && drive_path(value)
        {
            return Ok(format!("{key}={}", windows_path(value)?).into());
        }
        Ok(s.into())
    }
}
