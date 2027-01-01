// SPDX-License-Identifier: MIT
// Darwin's ordinary pthread-backed storage for Rust targets without
// compiler TLS. The system sees a single, Clang-registered destructor.
// The monomorphized Rust drop glue stays entirely on the Rust side.
use crate::mem::size_of;
use crate::ptr;

pub type Key = usize;
type Dtor = unsafe extern "C" fn(*mut u8);

struct Meta {
    raw: libc::pthread_key_t,
    dropper: Option<Dtor>,
}

struct Value {
    user: *mut u8,
    dropper: Dtor,
}

unsafe extern "C" {
    fn plz_pthread_key_create(key: *mut libc::pthread_key_t) -> libc::c_int;
}

fn allocate<T>(item: T) -> *mut T {
    // Do not recurse into a global allocator which may itself use TLS.
    let p = unsafe { libc::malloc(size_of::<T>()) }.cast::<T>();
    if p.is_null() {
        rtabort!("cannot allocate pthread key metadata");
    }
    unsafe { p.write(item) };
    p
}

pub fn create(dropper: Option<Dtor>) -> Key {
    let mut raw = 0;
    let rc = unsafe {
        if dropper.is_some() { plz_pthread_key_create(&mut raw) }
        else { libc::pthread_key_create(&mut raw, None) }
    };
    if rc != 0 {
        rtabort!("out of pthread keys");
    }
    allocate(Meta { raw, dropper }).expose_provenance()
}

// Registered through a direct C symbol reference. The system has already
// cleared the slot. Free the wrapper before a destructor reuses that key.
#[unsafe(export_name = "plz_std_key_drop")]
unsafe extern "C" fn drop_one(opaque: *mut libc::c_void) {
    if opaque.is_null() { return; }
    let value = unsafe { opaque.cast::<Value>().read() };
    unsafe {
        libc::free(opaque);
        (value.dropper)(value.user);
    }
}

// The caller holds an initialized LazyKey. The only destroy path below is
// for a key lost in compare_exchange before publication to another thread.
unsafe fn meta(key: Key) -> &'static Meta {
    unsafe { &*ptr::with_exposed_provenance::<Meta>(key) }
}

pub unsafe fn get(key: Key) -> *mut u8 {
    let meta = unsafe { meta(key) };
    let p = unsafe { libc::pthread_getspecific(meta.raw) };
    if p.is_null() || meta.dropper.is_none() { return p.cast(); }
    unsafe { (*p.cast::<Value>()).user }
}

pub unsafe fn set(key: Key, user: *mut u8) {
    let meta = unsafe { meta(key) };
    let mut value = user.cast::<libc::c_void>();
    let mut old = ptr::null_mut();
    if let Some(dropper) = meta.dropper {
        old = unsafe { libc::pthread_getspecific(meta.raw) };
        if !user.is_null() {
            if !old.is_null() {
                unsafe { (*old.cast::<Value>()).user = user };
                return;
            }
            value = allocate(Value { user, dropper }).cast();
        }
    }
    if unsafe { libc::pthread_setspecific(meta.raw, value) } != 0 {
        rtabort!("pthread_setspecific failed");
    }
    if !old.is_null() { unsafe { libc::free(old) }; }
}

pub unsafe fn destroy(key: Key) {
    let p = ptr::with_exposed_provenance_mut::<Meta>(key);
    if unsafe { libc::pthread_key_delete((*p).raw) } != 0 {
        rtabort!("pthread_key_delete failed");
    }
    unsafe { libc::free(p.cast()) };
}
