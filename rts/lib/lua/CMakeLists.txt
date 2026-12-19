# Spring supplied CMake build file

# deactivate signaling-NANs for this library
remove_flag("-fsignaling-nans")

INCLUDE_DIRECTORIES(BEFORE ../streflop include)

SET(luaSources
		"src/lapi.cpp"
		"src/lauxlib.cpp"
		"src/lbaselib.cpp"
		"src/lcode.cpp"
		"src/ldblib.cpp"
		"src/ldebug.cpp"
		"src/ldo.cpp"
		"src/ldump.cpp"
		"src/lfunc.cpp"
		"src/lgc.cpp"
		"src/linit.cpp"
		"src/liolib.cpp"
		"src/llex.cpp"
		"src/lmathlib.cpp"
		"src/lmem.cpp"
		"src/loadlib.cpp"
		"src/lobject.cpp"
		"src/lopcodes.cpp"
		"src/loslib.cpp"
		"src/lparser.cpp"
		"src/lstate.cpp"
		"src/lstring.cpp"
		"src/lstrlib.cpp"
		"src/ltable.cpp"
		"src/ltablib.cpp"
		"src/ltm.cpp"
		"src/lundump.cpp"
		"src/lvm.cpp"
		"src/lzio.cpp"
		"src/print.cpp"
		"src/lua_privileges.cpp"
		"include/LuaUser.cpp"
	)

ADD_LIBRARY(lua STATIC EXCLUDE_FROM_ALL ${luaSources})
# Keep string.format integer fields 64-bit on both LLP64 and LP64.
target_compile_definitions(lua PRIVATE LUA_USELONGLONG)

if (ENABLE_STREFLOP)
TARGET_LINK_LIBRARIES(lua streflop)
else ()
TARGET_LINK_LIBRARIES(lua)
endif ()

target_include_directories(lua PUBLIC include)

if (UNIX)
	SET_TARGET_PROPERTIES(lua PROPERTIES COMPILE_FLAGS "-DLUA_USE_MKSTEMP ${PIC_FLAG}")
else (UNIX)
	SET_TARGET_PROPERTIES(lua PROPERTIES COMPILE_FLAGS "${PIC_FLAG}")
endif (UNIX)

# Vendored lua has an intentional empty-body loop (lauxlib.cpp shebang skip).
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	target_compile_options(lua PRIVATE
		-Wno-empty-body
	)
endif()

# Optional pinned static LuaJIT for LuaUI (x86-64, GC64, no FFI), see tools/luajit.
# Only this target sees LuaJIT's C API. Never swap include paths for engine bindings.
target_sources(lua PRIVATE src/LuaJit.cpp)
set(LUAUI_LUAJIT_LIBRARY "" CACHE FILEPATH "Path to the LuaJIT static library for LuaUI (empty: build without LuaJIT)")
if (LUAUI_LUAJIT_LIBRARY)
	if (NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT EXISTS "${LUAUI_LUAJIT_LIBRARY}")
		message(FATAL_ERROR "LUAUI_LUAJIT_LIBRARY needs a 64-bit build and an existing LuaJIT library")
	endif ()
	target_compile_definitions(lua PRIVATE RECOIL_LUAUI_JIT)
	target_link_libraries(lua "${LUAUI_LUAJIT_LIBRARY}")
endif ()
