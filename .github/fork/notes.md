Blood @VERSION@ with what this fork adds: a Blood package can use a Rust library as if it were a package of Blood.

Linux:

```sh
curl -fsSL https://github.com/chris-husse-official/blood-rustc/releases/latest/download/install.sh | sh
```

Windows, in PowerShell:

```powershell
irm https://github.com/chris-husse-official/blood-rustc/releases/latest/download/install.ps1 | iex
```

It stands beside an official Blood and does not replace it: `~/.blood-rust`, on Windows `%LOCALAPPDATA%\Programs\Blood-rust`.
Like the official one it needs clang and lld.

Rust libraries have been tested on x86-64 Linux and wasm32 only. On Windows the compiler is built, and builds and runs a
small program. The Windows programs are not signed.
