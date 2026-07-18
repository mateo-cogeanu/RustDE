use std::{ffi::CString, os::raw::c_char};

unsafe extern "C" {
    fn rustde_qt_main(argc: i32, argv: *mut *mut c_char) -> i32;
}

fn main() {
    let arguments = std::env::args()
        .filter_map(|argument| CString::new(argument).ok())
        .collect::<Vec<_>>();
    let mut pointers = arguments
        .iter()
        .map(|argument| argument.as_ptr().cast_mut())
        .collect::<Vec<_>>();

    // Qt keeps argv for the duration of its event loop; `arguments` owns the
    // backing strings until the call returns.
    let exit_code = unsafe { rustde_qt_main(pointers.len() as i32, pointers.as_mut_ptr()) };
    std::process::exit(exit_code);
}
