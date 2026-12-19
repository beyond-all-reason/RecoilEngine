/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
/* Count resident traces in the pinned LuaJIT without opening a Lua module. */
#include <stddef.h>
#include "lj_dispatch.h"
#include "lj_gc.h"

#if !LJ_TARGET_X64 || !LJ_GC64 || LJ_HASFFI || !LJ_HASJIT || !LJ_52
#error Expected the x64 GC64 compiler with 5.2 compatibility and FFI disabled
#endif
_Static_assert(offsetof(lua_State, marked) == 8, "GC header changed");
_Static_assert(LJ_GC_FINALIZED == 8 && LJ_GC_WEAKKEY == 8, "mark flags changed");
_Static_assert(sizeof(lua_Number) == 8 && sizeof(lua_Integer) == 8, "number ABI");
_Static_assert(LUA_IDSIZE == 200, "debug ABI");

int luaJIT_live_traces(lua_State* L)
{
	const jit_State* J = L2J(L);
	int active = 0;
	for (MSize i = 1; i < J->sizetrace; ++i) {
		if (gcref(J->trace[i]) != NULL)
			++active;
	}
	return active;
}
