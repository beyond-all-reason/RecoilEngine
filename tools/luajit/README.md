# Optional LuaJIT library for LuaUI

Recoil builds without LuaJIT unless `LUAUI_LUAJIT_LIBRARY` is set. This folder builds the static library for that option from a pinned LuaJIT 2.1 source archive:
<https://codeload.github.com/LuaJIT/LuaJIT/tar.gz/b82d612fe6d4d9901e63cb9fb9d7ddd201b03180>

`runtime.sh` checks the archive's SHA-256 before unpacking it. It needs Linux x86-64 with GCC and GNU make, and for a Windows target the MinGW x86-64 POSIX toolchain. For a Linux target, `CC` picks the compiler, for example `CC=gcc-13` in the Linux build container.

```sh
bash tools/luajit/runtime.sh lua.tar.gz /tmp/luajit windows   # or: linux
```

Then pass `-DLUAUI_LUAJIT_LIBRARY=/tmp/luajit/src/libluajit.a` to CMake. With the build container, give the path as seen inside the container. The library is linked statically, so no DLL or download is needed at run time. Include LuaJIT's `COPYRIGHT` file when you package such a build.

The library is built for x86-64 with GC64, without FFI, with Lua 5.2 compatibility on, and with a 200-byte debug source field to match Recoil's `lua_Debug`. `tracecount.c` checks these settings at compile time and adds a small trace counter for the engine log. When you update the pinned version, check the thread header, GC flags, debug record, pseudo-indices and number widths again. Do not point this option at a system LuaJIT.

## Using it

Set `LuaUIRuntime` in springsettings before starting the engine. It is read once.

* `0`: the bundled Lua (default).
* `1`: the LuaJIT interpreter, with the trace compiler off.
* `2`: LuaJIT with the trace compiler on (experimental).

With `1` or `2` the log says `[LuaUI] LuaJIT runtime=...` at start and how many compiled traces were left at shutdown. A build without the library logs a warning and uses the bundled Lua.

Only LuaUI changes. Synced and unsynced LuaRules, LuaGaia, LuaMenu, LuaIntro and the def parsers stay on the bundled Lua, and saves and replays are not affected. Under LuaJIT, LuaUI gets LuaJIT's base, coroutine, table, string and math libraries; `io`, `os`, `debug`, file access, VFS and the source loaders are still the engine's, and only text chunks load. Widgets can notice some differences: numbers are doubles instead of floats, `pairs` order and `string.format` output can differ, and debug information is LuaJIT's.

To test a change here, run the same game or replay with `0` and `1`, compare the widget list and console errors, and compare replay checksums with a build without the library.
