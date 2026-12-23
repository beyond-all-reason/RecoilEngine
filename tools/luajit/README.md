# Optional LuaJIT library for LuaUI

Recoil builds without LuaJIT unless `LUAUI_LUAJIT_LIBRARY` is set. This folder builds the static library for that option from a pinned LuaJIT 2.1 source archive:
<https://codeload.github.com/LuaJIT/LuaJIT/tar.gz/b82d612fe6d4d9901e63cb9fb9d7ddd201b03180>

`runtime.sh` checks the archive's SHA-256 before unpacking it. It needs Linux x86-64 with GCC and GNU make, and for a Windows target the MinGW x86-64 POSIX toolchain. For a Linux target, `CC` picks the compiler, for example `CC=gcc-13` in the Linux build container.

```sh
bash tools/luajit/runtime.sh lua.tar.gz /tmp/luajit windows   # or: linux
```

Then pass `-DLUAUI_LUAJIT_LIBRARY=/tmp/luajit/src/libluajit.a` to CMake. With the build container, give the path as seen inside the container. The library is linked statically, so no DLL or download is needed at run time. Include LuaJIT's `COPYRIGHT` file when you package such a build.

The library is built for x86-64 with GC64, without FFI, with Lua 5.2 compatibility on, and with a 200-byte debug source field to match Recoil's `lua_Debug`. `tracecount.c` checks these settings at compile time and adds a small trace counter for the engine log. When you update the pinned version, check the thread header, GC flags, debug record, pseudo-indices and number widths again. Do not point this option at a system LuaJIT.
