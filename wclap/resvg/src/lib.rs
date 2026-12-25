//! resvg for ui.wasm. Emscripten's linker takes the library as it is: the target wasm32-unknown-unknown has the same C ABI and
//! needs no Emscripten of a certain version. Its own allocator would fight with Emscripten's over the memory, so it uses malloc.

use std::alloc::{GlobalAlloc, Layout};
use std::ffi::c_void;

#[path = "../../../Ext/Resvg4JUCE/Ext/resvg/crates/c-api/lib.rs"]
mod capi;

unsafe extern "C" {
    fn aligned_alloc(alignment: usize, size: usize) -> *mut c_void;
    fn free(pointer: *mut c_void);
}

struct Malloc;

unsafe impl GlobalAlloc for Malloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let alignment = layout.align().max(16);
        // C wants a multiple of the alignment
        match layout.size().checked_next_multiple_of(alignment) {
            Some(size) => unsafe { aligned_alloc(alignment, size).cast() },
            None => std::ptr::null_mut(),
        }
    }

    unsafe fn dealloc(&self, pointer: *mut u8, _: Layout) {
        unsafe { free(pointer.cast()) }
    }
}

#[global_allocator]
static ALLOCATOR: Malloc = Malloc;
