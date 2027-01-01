// SPDX-License-Identifier: MIT
// Keep the caller's native function pointer intact until Clang performs
// the typed call. Rust callbacks internal to metal2vulkan are unchanged.
use std::ffi::c_void;

unsafe extern "C" {
    pub fn plz_call_mark(callback: unsafe extern "C" fn(u32), step: u32);
    pub fn plz_call_start(callback: extern "C" fn());
    pub fn plz_call_release(callback: super::objects::NmbRelease, ctx: *mut c_void, data: *mut c_void, size: u64);
    pub fn plz_call_context(callback: unsafe extern "C" fn(*mut c_void), ctx: *mut c_void);
    pub fn plz_call_event(callback: extern "C" fn(*mut c_void, u64), ctx: *mut c_void, value: u64);
    pub fn plz_call_seed(callback: unsafe extern "C" fn(*const c_void) -> u32, ctx: *const c_void) -> u32;
    pub fn plz_call_diagnostic(callback: super::trace::DiagnosticHook, event: u32, id: u64, stage: u64, arg: u64);
}
