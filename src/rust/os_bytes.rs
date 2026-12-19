// Unix byte strings at the Windows std boundary. Reserve lone DC80..DCFF
// for malformed Unix bytes. Never construct unchecked WTF-8.
use std::borrow::Cow;
use std::ffi::{OsStr, OsString};
use std::os::windows::ffi::{OsStrExt, OsStringExt};

pub fn from_bytes(bytes: Vec<u8>) -> OsString {
    if let Ok(s) = std::str::from_utf8(&bytes) {
        return s.into();
    }
    let mut wide = Vec::with_capacity(bytes.len());
    for chunk in bytes.utf8_chunks() {
        wide.extend(chunk.valid().encode_utf16());
        wide.extend(chunk.invalid().iter().map(|&b| 0xdc00 + u16::from(b)));
    }
    OsString::from_wide(&wide)
}

pub fn to_bytes(s: &OsStr) -> Cow<'_, [u8]> {
    if let Some(text) = s.to_str() {
        return Cow::Borrowed(text.as_bytes());
    }
    let mut out = Vec::with_capacity(s.len());
    for unit in char::decode_utf16(s.encode_wide()) {
        match unit {
            Ok(ch) => out.extend_from_slice(ch.encode_utf8(&mut [0; 4]).as_bytes()),
            Err(err) => {
                let u = err.unpaired_surrogate();
                if (0xdc80..=0xdcff).contains(&u) {
                    out.push(u as u8);
                } else {
                    // Preserve the encoded bytes of other lone Windows surrogates.
                    out.extend_from_slice(OsString::from_wide(&[u]).as_encoded_bytes());
                }
            }
        }
    }
    Cow::Owned(out)
}
