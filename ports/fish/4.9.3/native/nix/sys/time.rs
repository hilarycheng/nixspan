use std::time::Duration;
#[derive(Clone, Copy, Debug)]
pub struct TimeVal(pub(crate) Duration);
impl TimeVal {
    pub const fn tv_sec(self) -> i64 {
        self.0.as_secs() as i64
    }
    pub const fn tv_usec(self) -> i32 {
        self.0.subsec_micros() as i32
    }
}
pub struct TimeSpec(pub(crate) Duration);
impl TimeSpec {
    pub fn from_duration(d: Duration) -> Self {
        Self(d)
    }
}
