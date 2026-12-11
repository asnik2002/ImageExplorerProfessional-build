use std::ffi::{CStr, CString, c_char, c_int};
use std::fs;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::time::Instant;

extern "C" {
    fn iep_thumb_worker_start() -> c_int;
    fn iep_thumb_worker_stop();
    fn iep_thumb_file_utf8(input: *const c_char, output: *const c_char, max_side: u32) -> c_int;
    fn iep_thumb_peak_working_set_bytes() -> u64;
}

unsafe fn write_out(out: *mut c_char, cap: usize, text: &str) {
    if out.is_null() || cap == 0 { return; }
    let bytes = text.as_bytes();
    let n = bytes.len().min(cap - 1);
    std::ptr::copy_nonoverlapping(bytes.as_ptr(), out.cast::<u8>(), n);
    *out.add(n) = 0;
}

#[no_mangle]
pub unsafe extern "C" fn benchmark_thumbnails(list_file: *const c_char, out_dir: *const c_char,
    requested_workers: u32, out: *mut c_char, out_cap: usize) -> c_int {
    if list_file.is_null() || out_dir.is_null() || out.is_null() || out_cap == 0 { return 1; }
    *out = 0;
    let list_path = CStr::from_ptr(list_file).to_string_lossy().into_owned();
    let output_dir = CStr::from_ptr(out_dir).to_string_lossy().into_owned();
    let text = match fs::read_to_string(&list_path) {
        Ok(v) => v,
        Err(_) => { write_out(out, out_cap, "language=Rust;status=FAIL;error=list-open"); return 1; }
    };
    let paths: Vec<String> = text.lines().map(|s| s.trim_end_matches('\r')).filter(|s| !s.is_empty()).map(str::to_owned).collect();
    if paths.is_empty() { write_out(out, out_cap, "language=Rust;status=FAIL;error=empty-list"); return 1; }
    if fs::create_dir_all(&output_dir).is_err() { write_out(out, out_cap, "language=Rust;status=FAIL;error=output-dir"); return 1; }
    let workers = requested_workers.clamp(1, 32) as usize;
    let next = AtomicUsize::new(0);
    let completed = AtomicUsize::new(0);
    let failed = AtomicUsize::new(0);
    let started = Instant::now();
    std::thread::scope(|scope| {
        for _ in 0..workers {
            scope.spawn(|| {
                if unsafe { iep_thumb_worker_start() } == 0 { failed.fetch_add(1, Ordering::Relaxed); return; }
                loop {
                    let index = next.fetch_add(1, Ordering::Relaxed);
                    if index >= paths.len() { break; }
                    let input = match CString::new(paths[index].as_bytes()) { Ok(v) => v, Err(_) => { failed.fetch_add(1, Ordering::Relaxed); continue; } };
                    let target = format!("{}/thumb_{:06}.jpg", output_dir, index);
                    let output = match CString::new(target) { Ok(v) => v, Err(_) => { failed.fetch_add(1, Ordering::Relaxed); continue; } };
                    if unsafe { iep_thumb_file_utf8(input.as_ptr(), output.as_ptr(), 128) } != 0 {
                        completed.fetch_add(1, Ordering::Relaxed);
                    } else { failed.fetch_add(1, Ordering::Relaxed); }
                }
                unsafe { iep_thumb_worker_stop(); }
            });
        }
    });
    let elapsed = started.elapsed().as_millis();
    let done = completed.load(Ordering::Relaxed);
    let errors = failed.load(Ordering::Relaxed);
    let peak = iep_thumb_peak_working_set_bytes();
    let pass = done == paths.len() && errors == 0;
    let result = format!("language=Rust;processed={};failed={};total={};workers={};elapsed_ms={};peak_ws_bytes={};status={}",
        done, errors, paths.len(), workers, elapsed, peak, if pass {"PASS"} else {"FAIL"});
    write_out(out, out_cap, &result);
    if pass { 0 } else { 1 }
}
