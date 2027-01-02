# FFI, C ABI and WebAssembly

`extern service`, `@export`/`@c_fn`, `std.os.Libc` need `ffi: Ffi { symbols: [...] }` (exact/trailing `*`; `Libc` alone: `Ffi {}`). List Obj-C selectors/classes, `"_Block_copy"` (`@objc_block`), `"@indirect"` (not matched by `*`). External FFI deps need `Dep { allow_ffi: true }` or root `Grant { via, source, allow_ffi: true }`; callbacks in `allow_callbacks`. With `allow_ffi`, `main`/tests `provide` a direct dep's service without `ffi`.

`Ffi.{common,macos,linux,windows}` `Link`s: `c_sources`, `include_dirs`, `c_flags`, `libs`, `lib_dirs`, `frameworks`, `ld_flags`. Prebuilt: `Ffi.archives: [Archive { target, url, sha256 }]` (canonical target: short name or Linux musl triple; `https://` `.tar.gz`/`.zip`, no userinfo/query/frag/`\`/space/ctrl; lowercase 64-hex SHA-256; non-empty fails link if target missing). Fetched lazily (or `blood pkg fetch`: host only, needs `package.lock`; downloads blocked by `--offline`/`--frozen`/`BLOOD_OFFLINE=1`) into `v1/pkgs/native/<sha256>/` (`BLOOD_PKG_CACHE` replaces `v1/pkgs`), verified, no symlinks/`..`, wires `include/`, `lib/`. Native `ld_flags`: `-pthread`, `-L<dir>` (no space; in-pkg `vendor/lib`/system), `-Wl,-rpath,<dir>` (system only: `/usr/lib`, `/usr/local/lib`, `/opt/homebrew/lib`); `windows`: `-Wl,/SUBSYSTEM:WINDOWS`, `-Wl,/DELAYLOAD:<name>.dll` (bare ASCII, <=64 B; links `delayimp`). macOS: `-Wl,-rpath,@loader_path/lib` loads sibling `lib/`; Linux `$ORIGIN` refused.

`Ffi.rust: Rust { crates: [Crate { name: "jiff", version: "0.2" }, Crate { name: "mylib", path: "../mylib" }] }` imports Rust crates, each as a package of its name that only the packages naming it see: `jiff.civil.Date`, `needs { jiff.Rust }`, `provide { jiff.Rust } { ... }`. `Crate` also has `features`, `default_features`, `as` (another name), `require` (items without which the import fails), `exact` (whole-number types such as `"u64"`, for which its generic types are compiled as they are, for speed). Every command that reads what the packages mean (`check`, `lint`, `build`, `test`, `run`, ...) imports them first when the list, `Cargo.lock` (beside `package.lock`; commit it), a local source or the tools have changed; no Rust tool starts otherwise. Needs Linux x86-64 and the Rust toolchain that the error names. `blood rust` lists the crates, `blood rust jiff` what was left out and why; the use of such an item says it too. A store that is read only, and an editor, never import: `run blood check first`.

`Ffi.rust: Rust { dir: "rust-out" }` links the library `cargo blood build` left in `dir` and imports the crate as a package of its name: `geom.Polygon`, `needs { geom.Rust }`, `provide { geom.Rust }`; no `symbols` entry. A module of the crate is a namespace: `geom.flat.Point`. A library of several crates has the view of each in `dir/<crate>/`. `targets: [RustTarget { target: "wasm32-wasi", dir: "rust-wasi" }]` (canonical targets) names what `cargo blood build --target` left for others. Refused when stale (library, Rust source, target), in a dependency, for a crate `default`. A crate's type has no trait `impl`s, as these can't call Rust: exposed operations are `a.eq(b)`, `a.cmp(b)`, `a.hash()`, `a.to_string()`, `a.duplicate()`. A generic type or function takes any `Portable`, `Shareable`, `Storable` type of Blood's, with the bounds that Rust asks for (`maps.Table<str, Order>`; `Vec<T>` and slices of it are Blood's lists); one that holds a Rust object needs `@derive(std.Ends)`. A closure that Rust calls during the call is a Blood closure: `list.sort_by_key({ x => x.id })`. One that Rust keeps (`'static`, `Send`, `Box<dyn Fn>`) is a state and a function that captures nothing, `on_click(move state, { mut state, x => .. })`, and reaches `shareable` services only; `on_click_with_end(move state, { move state => state.release() }, ..)` for a linear state. A closure from Rust is an object with `call`. An `async fn` waits: `sock.read(mut buf)?`. `sock.start_read(move buf)` goes on in Rust, a linear operation that has what it changes until `wait` or `cancel` give it back; `geom.Rust.Pending.wait_any([a.pending(), b.pending()], .Some(timeout))` says which has ended first, and ends early in a cancelled task, as `a.wait_cancel(timeout)` does; a call that waits does not. A trap in a closure that Rust calls ends the program, in an `@export` too.

## Imports: `extern service`

`extern service S { fn op(p: T) -> R = "c_symbol" }`. `shareable extern service` for workers (thread-safe C only).

- `x: [T]`/`mut x: [T]`: `(ptr, size_t)`. `@ptr` on either or `Option<[T]>`: flat `T *` (`.None`=`NULL`).
- Flat `@repr(C)` structs/tagged enums: `s: S` `const S *`, `mut s: S` `S *`, `move s: S` by value (`NSRange`); `@repr(transparent)` by value unless `mut`; returns by value (`@export` too).
- Scalar out-params: `mut x: T` passes non-null `T *` (no `std.Unsafe`) for ints, floats, `bool`, and non-generic, non-linear, non-overaligned fieldless `@repr(uN|iN)`/`@repr(C, uN|iN)` enums (`@export` too). Imports lend a stack copy (written back on success); `@export` checks `NULL`, disjointness, enum tags on entry. `Option<T>` refused for scalars/fieldless enums: `Option<MutPtr<T>>` for nullable, `MutPtr<T>` for raw/aliased/C-retained non-null `T *`. Target-width ints (`CSize`): `mut` on imports only, not `MutPtr` pointees.
- Buffers free after last use even if C holds ptr; pin: `defer keep(v)` (`fn keep<T>(_v: T) {}`).
- `std.ffi.CStr`: NUL-terminated `const char *`; `c"..."` static; `from_str`/`from_bytes` need `std.mem.Arena`, fail `std.Malformed` on NUL.
- `fails { std.os.Errno }`: `< 0` fails with errno.
- `std.ffi.{Ptr, MutPtr}`: `from_raw`/`read`/`write`/arith need `std.Unsafe` (local `ffi`); `raw`/`null`/`is_null` don't. `CSize.from_u64`/`to_u64`.
- `@indirect fn op(fp: u64, p: T) -> R`: no `= "sym"` or varargs; calls `fp` (`0` traps; wasm32 also traps if `fp > std.u32.MAX`). Provide beside or inside `std.Unsafe`: `provide { std.Unsafe, S } { ... }` (local `ffi`: root pkg's `main` matching manifest `entry` when set, test, or needs-free non-`signal_safe` export).
- Handles (C ptrs/`@objc`/`@objc_super`; `@objc_class` no `Option`): `@repr(transparent) struct H { priv raw: u64 }` (`priv` required; `pkg/objc`, 1-`priv`-variant `u64` enum). `NULL`/`nil` traps `assertion_failed`; use `Option<H>`.
- `@objc_block("once"|"repeatable") fn mk(f: A -> R) -> objc.ObjcBlock<fn(A) -> R>` (`OnceBlock` for `"once"`, no `fails`): closure param, `fn(...)` type arg. Linear 64-bit Darwin heap block; release: `objc.block_release`/`once_block_release` (`BlockSys`, `DarwinBlockRuntime`); `"once"` traps on reuse. Captures copyable (`"once"` also moves owned; no borrows/`mut`/`linear`/pinned/atomics/align>16); may run off-thread.

## Exports: `@export`, `@c_fn`

`@export("f") pub fn f(s: [u8], mut e: [u8]) -> i32`: non-generic, no `fails`, `needs` only non-`@indirect` `extern service`s. Needs-free (non-fetched pkg) can `provide { L }` (outer `std.Unsafe` if needed). Only same-pkg `main`/tests/needs-free exports can call it; share via plain `fn`.

- `[T]`/`mut [T]`: `(ptr, size_t)`; `(NULL, 0)` empty, `(NULL, n>0)` traps; `mut` disjoint. No slice returns: `Ptr<u8>` + `mut u32`, or pack `u64`.
- Signal handlers: `@c_fn` with `signal_safe: true`.
- `NULL` `CStr`/`Ptr`/`MutPtr`/struct traps on entry (wasm32 too); nullable: `Option<Ptr<T>>` (`MutPtr`, `CStr`). Entry traps on `bool`>1 or bad enum tags in structs/arrays/slices (padding ignored; scalar `mut bool` normalizes), incl. `mut S`/`mut [S]`/`mut E` even if overwritten (zero-init, or return `S`). Native `staticlib`/`cdylib` (not `signal_safe`) return 0 on trap; check `blood_last_trap_code()` at once, same thread (0=ok).
- No mutable globals: pass caller `mut s: S` (flat `@repr(C)`)/`mut [u8]`, or store `std.Storable` in `std.hot` behind opaque `u64` (no `std.Unsafe`): `try_box_new` (thread-pinned)/`try_box_new_shared` (`std.Portable`, cross-thread exclusive) -> `Result<u64, T>`; `try_with_box`/`try_with_box_mut`, or `try_box_take`/`try_box_put` for services (`try_box_claim` splits `Busy`/`Invalid`); free: `try_box_drop` (`try_box_into_inner` for `linear` `T`).
- Host-owned values (bindings; `std.Unsafe`): `std.ffi.held_new(v) -> u64`, `with_held`/`with_held_mut(h, f)` lend it, `held_into_inner` takes it back, `held_drop` frees. The host keeps access exclusive and never uses a freed handle. A trap inside `with_held_mut` leaves the value unusable: later calls trap, `held_drop` leaks it.
- Host memory (`std.Unsafe`): `std.ffi.with_lent<T, R>(address, length, f)` lends the host's values as a `[T]` for one call; `std.ffi.address_of<T>(list)` is where the host reads a value that it holds (`str` as `[u8]`).
- Bindings generators: `blood map --api PKG` prints a package's `pub` types, functions and constants with resolved types, `portable`/`shareable` and docs as JSON (`schema` 1).

## `abi.C`, `bind.Pack`

ABI: `@repr(C)` structs/unions, `@repr(C, uN|iN)` payload enums. Union fields share offset 0; writing inaccessible `priv` fields/variants needs `std.Unsafe`.

```blood
@repr(C) @derive(abi.C, Copy)
pub struct Quad {
    rect: simd<f32, 4>
    color: u32
}
```

- `abi.C.c_decl(Option<Quad>.None)` -> C11; `abi.c_header("TYPES_H", [d1, d2])` joins.
- `@derive(abi.C)` on non-generic `fn`/`extern service` -> `C_for_<name>() -> str` (`@export` name).
- `@derive(bind.Pack)`: `v.pack(mut out)`, `bind.reader(b)?`, `bind.Pack.unpack(b, mut r)?`, `bind.finished(b, r)?`.

## Builds (`blood build`)

- `PKG --emit cdylib --emit-header out.h -o lib.so`: shared lib, hidden rt.
- `PKG --emit staticlib --target ios-arm64 -o lib.a`: Apple arm64/slice, Linux x86-64/arm64 (glibc/musl, no Android).
- `app.tick --dev --emit dylib --state-type app.State -o t.dylib`: hot-reload (`--export-rt` host).
- Apple: `ios`/`tvos`/`visionos`/`watchos` + `-arm64`/`-sim-arm64`, `maccatalyst-arm64`. SDKs: `BLOOD_IOS_SDK`, `BLOOD_XROS_SIMULATOR_SDK`, etc.
- `--emit-header` roots `@export`s; declares `blood_thread_enter`/`leave`, `blood_last_trap_code`/`msg`, `blood_cdylib_last_trap`. `--rt-prefix NAME` renames; non-`blood` hides `staticlib` internals (unique for 2+).

## WebAssembly

`blood build app.main --target wasm32-wasip1 -o app.wasm` (or `wasm32-unknown-unknown --emit cdylib`, adds `--export-memory`). 1 thread (`Tasks.width() == 1`, `PoolTasks` inline). WASI: `std.sys.Stdio` only. SIMD128 on (`BLOOD_CPU=-mno-simd128` off). `ld_flags`: `--allow-undefined`, `--export-memory`, `-L<dir>` (`-pthread`/`-Wl,-rpath,<dir>` native-only); linker: `BLOOD_WASM_LD`.

- Imports: `extern service` + `ffi.symbols`; `common: Link { ld_flags: ["--allow-undefined"] }` (own pkg).
- Buffers: `[T]`/`mut [T]`, `Option<Ptr<T>>`/`MutPtr` + `CSize`. JS: `u32` `x >>> 0`, `u64` `BigInt`; refresh views on `memory.grow`.
- Scratch: `e.blood_alloc(n, 16) >>> 0` (0=fail; unzeroed on reuse), `e.blood_free(p, n)`; run `__wasm_call_ctors()` once if exported.
- Rust: its `malloc` is Blood's. A panic traps the machine (`unreachable`); a `u64` past `usize`'s 32 bits traps before the call.
- Host `bool`: `0`/`1` (`@export`/`@c_fn`, by-val unpadded 1-leaf record: bit 0; import/cb/scalar `mut bool`: low byte != 0; struct/array/slice in memory: `0`/`1` or trap); narrow ints/tags cut to width.
- Traps: after a trap, framed exports, `main`, `blood_alloc`/`blood_free` reject re-entry. Discard instance on escaping trap/exception (no Wasm EH: outer host-import throw stays unlatched).

See also: `blood guide std`, `blood map --sig 'abi.*'`.
