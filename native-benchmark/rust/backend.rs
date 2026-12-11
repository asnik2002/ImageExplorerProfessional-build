#![allow(non_snake_case)]
use std::ffi::{CString, c_char, c_int, c_void};
use std::fs;
use std::os::windows::ffi::{OsStrExt, OsStringExt};
use std::os::raw::c_longlong;
use std::path::{Path, PathBuf};
use std::ptr;

type Db = c_void;
type Stmt = c_void;
type SqliteCallback = Option<unsafe extern "C" fn(*mut c_void, c_int, *mut *mut c_char, *mut *mut c_char) -> c_int>;
type SqliteDestructor = Option<unsafe extern "C" fn(*mut c_void)>;

extern "C" {
    fn iep_platform_start() -> c_int;
    fn iep_platform_stop();
    fn iep_is_image_file_w(path: *const u16) -> c_int;
    fn iep_sha256_file_w(path: *const u16, digest: *mut u8) -> c_int;
    fn iep_image_dimensions_w(path: *const u16, width: *mut u32, height: *mut u32) -> c_int;
    fn iep_now_ms() -> u64;

    fn sqlite3_open(filename: *const c_char, db: *mut *mut Db) -> c_int;
    fn sqlite3_exec(db: *mut Db, sql: *const c_char, callback: SqliteCallback,
                    arg: *mut c_void, errmsg: *mut *mut c_char) -> c_int;
    fn sqlite3_prepare_v2(db: *mut Db, sql: *const c_char, n: c_int,
                          stmt: *mut *mut Stmt, tail: *mut *const c_char) -> c_int;
    fn sqlite3_bind_text(stmt: *mut Stmt, index: c_int, value: *const c_char,
                         n: c_int, destructor: SqliteDestructor) -> c_int;
    fn sqlite3_bind_int(stmt: *mut Stmt, index: c_int, value: c_int) -> c_int;
    fn sqlite3_bind_int64(stmt: *mut Stmt, index: c_int, value: c_longlong) -> c_int;
    fn sqlite3_step(stmt: *mut Stmt) -> c_int;
    fn sqlite3_reset(stmt: *mut Stmt) -> c_int;
    fn sqlite3_clear_bindings(stmt: *mut Stmt) -> c_int;
    fn sqlite3_column_int64(stmt: *mut Stmt, column: c_int) -> c_longlong;
    fn sqlite3_finalize(stmt: *mut Stmt) -> c_int;
    fn sqlite3_close(db: *mut Db) -> c_int;
}

struct Context {
    insert: *mut Stmt,
    files: u64,
    pixels: u64,
    errors: u64,
}

fn wide_path(path: &Path) -> Vec<u16> {
    path.as_os_str().encode_wide().chain(std::iter::once(0)).collect()
}

unsafe fn scan_directory(directory: &Path, ctx: &mut Context) {
    let entries = match fs::read_dir(directory) {
        Ok(v) => v,
        Err(_) => { ctx.errors += 1; return; }
    };
    for item in entries {
        let entry = match item {
            Ok(v) => v,
            Err(_) => { ctx.errors += 1; continue; }
        };
        let path = entry.path();
        let kind = match entry.file_type() {
            Ok(v) => v,
            Err(_) => { ctx.errors += 1; continue; }
        };
        if kind.is_dir() {
            scan_directory(&path, ctx);
            continue;
        }
        if !kind.is_file() { continue; }

        let wide = wide_path(&path);
        if iep_is_image_file_w(wide.as_ptr()) == 0 { continue; }

        let mut width = 0u32;
        let mut height = 0u32;
        let mut digest = [0u8; 32];
        if iep_image_dimensions_w(wide.as_ptr(), &mut width, &mut height) == 0 ||
           iep_sha256_file_w(wide.as_ptr(), digest.as_mut_ptr()) == 0 {
            ctx.errors += 1;
            continue;
        }

        let size = match entry.metadata() {
            Ok(m) => m.len() as c_longlong,
            Err(_) => { ctx.errors += 1; continue; }
        };
        let path_text = path.to_string_lossy();
        let path_c = match CString::new(path_text.as_bytes()) {
            Ok(v) => v,
            Err(_) => { ctx.errors += 1; continue; }
        };
        let mut hex = [0u8; 64];
        const ALPHABET: &[u8; 16] = b"0123456789abcdef";
        for i in 0..32 {
            hex[i * 2] = ALPHABET[(digest[i] >> 4) as usize];
            hex[i * 2 + 1] = ALPHABET[(digest[i] & 15) as usize];
        }
        let hex_c = CString::new(&hex[..]).unwrap();

        if sqlite3_bind_text(ctx.insert, 1, path_c.as_ptr(), -1, None) != 0 ||
           sqlite3_bind_int64(ctx.insert, 2, size) != 0 ||
           sqlite3_bind_int(ctx.insert, 3, width as c_int) != 0 ||
           sqlite3_bind_int(ctx.insert, 4, height as c_int) != 0 ||
           sqlite3_bind_text(ctx.insert, 5, hex_c.as_ptr(), -1, None) != 0 ||
           sqlite3_step(ctx.insert) != 101 {
            ctx.errors += 1;
        } else {
            ctx.files += 1;
            ctx.pixels += (width as u64) * (height as u64);
        }
        sqlite3_reset(ctx.insert);
        sqlite3_clear_bindings(ctx.insert);
    }
}

unsafe fn write_output(out: *mut c_char, cap: usize, value: &str) {
    if out.is_null() || cap == 0 { return; }
    let bytes = value.as_bytes();
    let n = bytes.len().min(cap - 1);
    ptr::copy_nonoverlapping(bytes.as_ptr(), out.cast::<u8>(), n);
    *out.add(n) = 0;
}

#[no_mangle]
pub unsafe extern "C" fn benchmark_scan(root: *const u16, out: *mut c_char, out_cap: usize) -> c_int {
    if root.is_null() || out.is_null() || out_cap == 0 { return 1; }
    *out = 0;
    if iep_platform_start() == 0 {
        write_output(out, out_cap, "language=Rust;status=FAIL;error=platform-init");
        return 1;
    }

    let root_len = (0..).take_while(|i| *root.add(*i) != 0).count();
    let root_slice = std::slice::from_raw_parts(root, root_len);
    let root_path = PathBuf::from(std::ffi::OsString::from_wide(root_slice));

    let mut db: *mut Db = ptr::null_mut();
    let mut insert: *mut Stmt = ptr::null_mut();
    let mut query: *mut Stmt = ptr::null_mut();

    let memory = b":memory:\0";
    let schema = b"CREATE TABLE assets(path TEXT PRIMARY KEY,size INTEGER,width INTEGER,height INTEGER,sha256 TEXT NOT NULL);CREATE INDEX idx_assets_sha256 ON assets(sha256);\0";
    let insert_sql = b"INSERT INTO assets(path,size,width,height,sha256) VALUES(?,?,?,?,?)\0";
    let count_sql = b"SELECT COUNT(*) FROM assets\0";
    let duplicate_sql = b"SELECT COUNT(*) FROM (SELECT sha256 FROM assets GROUP BY sha256 HAVING COUNT(*)>1)\0";

    if sqlite3_open(memory.as_ptr().cast(), &mut db) != 0 ||
       sqlite3_exec(db, schema.as_ptr().cast(), None, ptr::null_mut(), ptr::null_mut()) != 0 ||
       sqlite3_prepare_v2(db, insert_sql.as_ptr().cast(), -1, &mut insert, ptr::null_mut()) != 0 {
        write_output(out, out_cap, "language=Rust;status=FAIL;error=sqlite-init");
        if !insert.is_null() { sqlite3_finalize(insert); }
        if !db.is_null() { sqlite3_close(db); }
        iep_platform_stop();
        return 1;
    }

    let started = iep_now_ms();
    let mut ctx = Context { insert, files: 0, pixels: 0, errors: 0 };
    scan_directory(&root_path, &mut ctx);
    let elapsed = iep_now_ms().saturating_sub(started);

    let mut rows = 0i64;
    if sqlite3_prepare_v2(db, count_sql.as_ptr().cast(), -1, &mut query, ptr::null_mut()) == 0 &&
       sqlite3_step(query) == 100 {
        rows = sqlite3_column_int64(query, 0);
    }
    if !query.is_null() { sqlite3_finalize(query); query = ptr::null_mut(); }

    let mut duplicate_groups = 0i64;
    if sqlite3_prepare_v2(db, duplicate_sql.as_ptr().cast(), -1, &mut query, ptr::null_mut()) == 0 &&
       sqlite3_step(query) == 100 {
        duplicate_groups = sqlite3_column_int64(query, 0);
    }

    let pass = ctx.files == 10000 && rows == 10000 && duplicate_groups == 1000 &&
               ctx.pixels == 40960000 && ctx.errors == 0;
    let text = format!(
        "language=Rust;files={};rows={};duplicate_groups={};source_pixels={};elapsed_ms={};errors={};status={}",
        ctx.files, rows, duplicate_groups, ctx.pixels, elapsed, ctx.errors,
        if pass { "PASS" } else { "FAIL" }
    );
    write_output(out, out_cap, &text);

    if !query.is_null() { sqlite3_finalize(query); }
    if !insert.is_null() { sqlite3_finalize(insert); }
    if !db.is_null() { sqlite3_close(db); }
    iep_platform_stop();
    if pass { 0 } else { 1 }
}
