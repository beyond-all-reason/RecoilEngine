#!/bin/bash
# Prepare the pinned plain LuaJIT library. Supply an official archive and a new output directory.
set -euo pipefail
here=$(dirname "$(realpath "$0")")
archive=$(realpath "$1")
dir=$(realpath -m "$2")
target=$3
echo "f3d3ac2702e8fac5e7db30d8ac8092e5180113f769d6f5ae0ac88d1f79c2ae9e  $archive" | sha256sum -c -
mkdir "$dir"
tar -xzf "$archive" -C "$dir" --strip-components=1
cd "$dir/src"
# Match the public lua_Debug layout. GC64 is the default on x86_64.
sed -i '/^#define LUA_IDSIZE/s/60/200/' luaconf.h
grep -E '^#define LUA_IDSIZE[[:space:]]+200' luaconf.h
flags=(-j4 BUILDMODE=static 'XCFLAGS=-DLUAJIT_DISABLE_FFI -DLUAJIT_ENABLE_LUA52COMPAT')
case "$target" in
  windows) flags+=(CROSS=x86_64-w64-mingw32- TARGET_SYS=Windows CC=gcc-posix HOST_CC=gcc libluajit.a);;
  linux) flags+=("CC=${CC:-gcc}" 'TARGET_CFLAGS=-fPIC' all);;
  *) exit 2;;
esac
make "${flags[@]}"
cc=${CC:-gcc}
ar=ar
if [[ $target == windows ]]; then
	cc=x86_64-w64-mingw32-gcc-posix
	ar=x86_64-w64-mingw32-ar
fi
"$cc" -std=c11 -O2 -fPIC -I. -DLUAJIT_DISABLE_FFI -DLUAJIT_ENABLE_LUA52COMPAT -c "$here/tracecount.c" -o tracecount.o
"$ar" rcs libluajit.a tracecount.o
sha256sum libluajit.a
