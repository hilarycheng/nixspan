// Windows std integration test. The separate Native image exercises PCRE2 on Nixspan.
use fish_widestring::{bytes2wcstring, osstr2wcstring, wcs2bytes, wcs2osstring};
use std::{fs, io};

fn check() -> io::Result<()> {
    assert!(fish_build_helper::env_var("SystemRoot").is_some());
    for bytes in ["\u{9999}\u{6e2f} 😀".as_bytes(), b"\xff\xef\x98\x80\xe2\x82", b"a\0b"] {
        let os = wcs2osstring(&bytes2wcstring(bytes));
        assert_eq!(wcs2bytes(&osstr2wcstring(&os)), bytes);
    }
    assert!(fish_util::wcsfilecmp(&bytes2wcstring(b"a2"), &bytes2wcstring(b"a10")).is_lt());
    let regex = pcre2::utf32::RegexBuilder::new()
        .ucp(true)
        .build(r"^\p{Han}+$".chars().collect::<Box<[_]>>())
        .unwrap();
    assert!(regex.is_match(&['\u{9999}', '\u{6e2f}']).unwrap());
    assert!(!regex.is_match(&['\u{9999}', 'a']).unwrap());
    let first = fish_tempfile::new_dir()?;
    let second = fish_tempfile::new_dir()?;
    assert_ne!(first.path(), second.path());
    let path = first.path().clone();
    let file = path.join("\u{9999}\u{6e2f} test.txt");
    fs::write(&file, b"fish")?;
    assert_eq!(fs::read(&file)?, b"fish");
    drop(first);
    assert!(!path.try_exists()? && second.path().is_dir());
    let path = second.path().clone();
    drop(second);
    assert!(!path.try_exists()?);
    Ok(())
}

#[unsafe(no_mangle)]
pub extern "C" fn main() -> i32 {
    match check() {
        Ok(()) => {
            println!("Windows std Fish crates OK");
            0
        }
        Err(e) => {
            eprintln!("Fish Cargo check failed {e:?}");
            1
        }
    }
}
