//! Native threads, synchronization and thread-local storage.
use super::*;
use core::ptr::null_mut;

pub type pthread_t = *mut c_void;
pub type pthread_key_t = c_uint;
pub type pthread_mutexattr_t = c_int;
pub type pthread_condattr_t = c_int;
pub const PTHREAD_MUTEX_ERRORCHECK: c_int = 1;

#[repr(C)]
pub struct pthread_mutex_t {
    state: *mut c_void,
    owner: *mut c_void,
}
#[repr(C)]
pub struct pthread_cond_t {
    state: *mut c_void,
    clock: c_int,
}
#[repr(C)]
pub struct pthread_once_t {
    state: *mut c_void,
}
pub const PTHREAD_MUTEX_INITIALIZER: pthread_mutex_t = pthread_mutex_t {
    state: null_mut(),
    owner: null_mut(),
};
pub const PTHREAD_COND_INITIALIZER: pthread_cond_t = pthread_cond_t {
    state: null_mut(),
    clock: 0,
};
pub const PTHREAD_ONCE_INIT: pthread_once_t = pthread_once_t { state: null_mut() };

unsafe extern "C" {
    #[link_name = "nx_pthread_self"]
    pub fn pthread_self() -> pthread_t;
    #[link_name = "nx_pthread_setname_np"]
    pub fn pthread_setname_np(thread: pthread_t, name: *const c_char) -> c_int;
    #[link_name = "nx_pthread_equal"]
    pub fn pthread_equal(a: pthread_t, b: pthread_t) -> c_int;
    #[link_name = "nx_pthread_mutexattr_init"]
    pub fn pthread_mutexattr_init(attr: *mut pthread_mutexattr_t) -> c_int;
    #[link_name = "nx_pthread_mutexattr_destroy"]
    pub fn pthread_mutexattr_destroy(attr: *mut pthread_mutexattr_t) -> c_int;
    #[link_name = "nx_pthread_mutexattr_settype"]
    pub fn pthread_mutexattr_settype(attr: *mut pthread_mutexattr_t, kind: c_int) -> c_int;
    #[link_name = "nx_pthread_mutex_init"]
    pub fn pthread_mutex_init(m: *mut pthread_mutex_t, attr: *const pthread_mutexattr_t) -> c_int;
    #[link_name = "nx_pthread_mutex_destroy"]
    pub fn pthread_mutex_destroy(m: *mut pthread_mutex_t) -> c_int;
    #[link_name = "nx_pthread_mutex_lock"]
    pub fn pthread_mutex_lock(m: *mut pthread_mutex_t) -> c_int;
    #[link_name = "nx_pthread_mutex_trylock"]
    pub fn pthread_mutex_trylock(m: *mut pthread_mutex_t) -> c_int;
    #[link_name = "nx_pthread_mutex_unlock"]
    pub fn pthread_mutex_unlock(m: *mut pthread_mutex_t) -> c_int;
    #[link_name = "nx_pthread_cond_init"]
    pub fn pthread_cond_init(cond: *mut pthread_cond_t, attr: *const pthread_condattr_t) -> c_int;
    #[link_name = "nx_pthread_cond_destroy"]
    pub fn pthread_cond_destroy(cond: *mut pthread_cond_t) -> c_int;
    #[link_name = "nx_pthread_cond_wait"]
    pub fn pthread_cond_wait(cond: *mut pthread_cond_t, m: *mut pthread_mutex_t) -> c_int;
    #[link_name = "nx_pthread_cond_signal"]
    pub fn pthread_cond_signal(cond: *mut pthread_cond_t) -> c_int;
    #[link_name = "nx_pthread_cond_broadcast"]
    pub fn pthread_cond_broadcast(cond: *mut pthread_cond_t) -> c_int;
    #[link_name = "nx_pthread_once"]
    pub fn pthread_once(once: *mut pthread_once_t, init: unsafe extern "C" fn()) -> c_int;
    #[link_name = "nx_pthread_key_create"]
    pub fn pthread_key_create(
        key: *mut pthread_key_t,
        destructor: Option<unsafe extern "C" fn(*mut c_void)>,
    ) -> c_int;
    #[link_name = "nx_pthread_key_delete"]
    pub fn pthread_key_delete(key: pthread_key_t) -> c_int;
    #[link_name = "nx_pthread_getspecific"]
    pub fn pthread_getspecific(key: pthread_key_t) -> *mut c_void;
    #[link_name = "nx_pthread_setspecific"]
    pub fn pthread_setspecific(key: pthread_key_t, value: *const c_void) -> c_int;
}

#[repr(C)]
#[derive(Default)]
pub struct pthread_attr_t {
    stack: size_t,
}
pub const PTHREAD_MUTEX_NORMAL: c_int = 0;
pub const PTHREAD_STACK_MIN: size_t = 65536;
unsafe extern "C" {
    pub fn sched_yield() -> c_int;
    #[link_name = "nx_pthread_attr_init"]
    pub fn pthread_attr_init(a: *mut pthread_attr_t) -> c_int;
    #[link_name = "nx_pthread_attr_destroy"]
    pub fn pthread_attr_destroy(a: *mut pthread_attr_t) -> c_int;
    #[link_name = "nx_pthread_attr_setstacksize"]
    pub fn pthread_attr_setstacksize(a: *mut pthread_attr_t, size: size_t) -> c_int;
    #[link_name = "nx_pthread_create"]
    pub fn pthread_create(
        out: *mut pthread_t,
        a: *const pthread_attr_t,
        start: unsafe extern "C" fn(*mut c_void) -> *mut c_void,
        arg: *mut c_void,
    ) -> c_int;
    #[link_name = "nx_pthread_join"]
    pub fn pthread_join(thread: pthread_t, result: *mut *mut c_void) -> c_int;
    #[link_name = "nx_pthread_detach"]
    pub fn pthread_detach(thread: pthread_t) -> c_int;
    #[link_name = "nx_pthread_condattr_init"]
    pub fn pthread_condattr_init(a: *mut pthread_condattr_t) -> c_int;
    #[link_name = "nx_pthread_condattr_destroy"]
    pub fn pthread_condattr_destroy(a: *mut pthread_condattr_t) -> c_int;
    #[link_name = "nx_pthread_condattr_setclock"]
    pub fn pthread_condattr_setclock(a: *mut pthread_condattr_t, clock: clockid_t) -> c_int;
    #[link_name = "nx_pthread_cond_timedwait"]
    pub fn pthread_cond_timedwait(
        c: *mut pthread_cond_t,
        m: *mut pthread_mutex_t,
        t: *const timespec,
    ) -> c_int;
}
