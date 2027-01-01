// SPDX-License-Identifier: MIT
// ash dispatches to local entries. The C side owns all ICD callbacks.
use ash::vk;
use core::ffi::{c_char, c_int};
use std::ffi::CString;
use std::os::unix::ffi::OsStrExt;
use std::path::Path;

unsafe extern "C" {
    fn plz_vk_open(path: *const c_char) -> c_int;
    fn plz_vk_resolve(instance: vk::Instance, device: vk::Device, name: *const c_char) -> u32;
}

unsafe extern "system" fn instance_proc(instance: vk::Instance, name: *const c_char)
    -> vk::PFN_vkVoidFunction {
    address(unsafe { plz_vk_resolve(instance, vk::Device::null(), name) })
}

unsafe extern "system" fn device_proc(device: vk::Device, name: *const c_char)
    -> vk::PFN_vkVoidFunction {
    address(unsafe { plz_vk_resolve(vk::Instance::null(), device, name) })
}

pub(super) unsafe fn load(path: Option<&Path>) -> Result<ash::Entry, ash::LoadingError> {
    let path = path.and_then(|p| CString::new(p.as_os_str().as_bytes()).ok());
    // Keep ash's missing-symbol error and its function-table lifetime rules.
    let static_fn = ash::StaticFn::load_checked(|name| {
        if name == c"vkGetInstanceProcAddr"
            && path.as_ref().is_some_and(|p| unsafe { plz_vk_open(p.as_ptr()) } == 1) {
            instance_proc as *const () as *const core::ffi::c_void
        } else {
            core::ptr::null()
        }
    })?;
    Ok(unsafe { ash::Entry::from_static_fn(static_fn) })
}
