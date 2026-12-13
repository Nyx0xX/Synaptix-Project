//! What the machine offers: display resolutions and graphics adapters (DXGI), used to fill
//! the settings lists. Both calls fail soft (empty list) and never touch the game.
use serde::Serialize;

#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct Adapter {
    /// Value for the `Adapter=` key: spaces written as `%`.
    pub value: String,
    pub label: String,
}

/// `Adapter=` form of a device description.
pub fn ini_name(description: &str) -> String {
    description.trim().replace(' ', "%")
}

#[cfg(windows)]
mod win {
    use std::ffi::c_void;
    use std::ptr::null_mut;

    use windows_sys::core::GUID;
    use windows_sys::Win32::Graphics::Gdi::{EnumDisplaySettingsW, DEVMODEW};

    use super::{ini_name, Adapter};

    // windows-sys has no DXGI bindings, so the one function and one struct used here are declared by hand.
    #[repr(C)]
    struct DxgiAdapterDesc1 {
        description: [u16; 128],
        vendor_id: u32,
        device_id: u32,
        sub_sys_id: u32,
        revision: u32,
        dedicated_video_memory: usize,
        dedicated_system_memory: usize,
        shared_system_memory: usize,
        luid_low: u32,
        luid_high: i32,
        flags: u32,
    }
    const ADAPTER_FLAG_SOFTWARE: u32 = 2;

    #[link(name = "dxgi")]
    extern "system" {
        fn CreateDXGIFactory1(riid: *const GUID, factory: *mut *mut c_void) -> i32;
    }

    // IDXGIFactory1 {770aae78-f26f-4dba-a829-253c83d1b387}
    const IID_FACTORY1: GUID = GUID { data1: 0x770a_ae78, data2: 0xf26f, data3: 0x4dba, data4: [0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87] };
    const RELEASE: usize = 2;
    const ENUM_ADAPTERS1: usize = 12;
    const GET_DESC1: usize = 10;

    type Release = unsafe extern "system" fn(*mut c_void) -> u32;
    type EnumAdapters1 = unsafe extern "system" fn(*mut c_void, u32, *mut *mut c_void) -> i32;
    type GetDesc1 = unsafe extern "system" fn(*mut c_void, *mut DxgiAdapterDesc1) -> i32;

    /// SAFETY contract: `object` is a live COM pointer and `slot` a valid vtable index for its interface.
    unsafe fn method<F: Copy>(object: *mut c_void, slot: usize) -> F {
        let vtable = *(object as *const *const usize);
        std::mem::transmute_copy(&*vtable.add(slot))
    }

    pub fn adapters() -> Vec<Adapter> {
        let mut out = Vec::new();
        // SAFETY: standard DXGI enumeration; every interface pointer obtained is released.
        unsafe {
            let mut factory: *mut c_void = null_mut();
            if CreateDXGIFactory1(&IID_FACTORY1, &mut factory) < 0 || factory.is_null() {
                return out;
            }
            let enum_adapters: EnumAdapters1 = method(factory, ENUM_ADAPTERS1);
            let mut index = 0;
            loop {
                let mut adapter: *mut c_void = null_mut();
                if enum_adapters(factory, index, &mut adapter) < 0 || adapter.is_null() {
                    break;
                }
                let mut desc: DxgiAdapterDesc1 = std::mem::zeroed();
                let get_desc: GetDesc1 = method(adapter, GET_DESC1);
                if get_desc(adapter, &mut desc) >= 0 && desc.flags & ADAPTER_FLAG_SOFTWARE == 0 {
                    let len = desc.description.iter().position(|&c| c == 0).unwrap_or(desc.description.len());
                    let label = String::from_utf16_lossy(&desc.description[..len]);
                    let value = ini_name(&label);
                    if !out.iter().any(|a: &Adapter| a.value == value) {
                        out.push(Adapter { value, label });
                    }
                }
                let release: Release = method(adapter, RELEASE);
                release(adapter);
                index += 1;
            }
            let release: Release = method(factory, RELEASE);
            release(factory);
        }
        out
    }

    /// Distinct `(width, height)` pairs the primary display supports, 32-bit colour, >= 800x600.
    pub fn resolutions() -> Vec<(u32, u32)> {
        let mut modes = Vec::new();
        // SAFETY: DEVMODEW is plain data; `dmSize` is set as the API requires.
        unsafe {
            let mut dm: DEVMODEW = std::mem::zeroed();
            dm.dmSize = std::mem::size_of::<DEVMODEW>() as u16;
            let mut i = 0;
            while EnumDisplaySettingsW(std::ptr::null(), i, &mut dm) != 0 {
                if dm.dmBitsPerPel >= 32 && dm.dmPelsWidth >= 800 && dm.dmPelsHeight >= 600 {
                    modes.push((dm.dmPelsWidth, dm.dmPelsHeight));
                }
                i += 1;
            }
        }
        modes.sort_unstable();
        modes.dedup();
        modes
    }

    pub fn desktop_resolution() -> Option<(u32, u32)> {
        unsafe {
            let mut dm: DEVMODEW = std::mem::zeroed();
            dm.dmSize = std::mem::size_of::<DEVMODEW>() as u16;
            (EnumDisplaySettingsW(std::ptr::null(), u32::MAX, &mut dm) != 0).then_some((dm.dmPelsWidth, dm.dmPelsHeight))
        }
    }
}

#[cfg(windows)]
pub use win::{adapters, desktop_resolution, resolutions};

#[cfg(not(windows))]
pub fn desktop_resolution() -> Option<(u32, u32)> { None }

#[cfg(not(windows))]
pub fn adapters() -> Vec<Adapter> {
    Vec::new()
}

#[cfg(not(windows))]
pub fn resolutions() -> Vec<(u32, u32)> {
    Vec::new()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ini_name_uses_percent_for_spaces() {
        assert_eq!(ini_name("AMD Radeon(TM) Graphics"), "AMD%Radeon(TM)%Graphics");
    }

    #[cfg(windows)]
    #[test]
    fn this_machine_reports_modes_and_adapters_without_crashing() {
        let modes = resolutions();
        assert!(modes.windows(2).all(|w| w[0] < w[1]), "sorted and unique");
        let found = adapters();
        println!("{} mode(s), adapters: {found:?}", modes.len());
        assert!(found.iter().all(|a| !a.value.contains(' ')));
    }
}
