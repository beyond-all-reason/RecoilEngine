/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include "lua.h"

// Optional LuaUI implementation. The engine always uses the Recoil API.
lua_State* LuaJitOpen(lua_Alloc alloc, void* data, bool trace);
int LuaJitTraceCount(lua_State* L);
bool LuaJitState(const lua_State* L);
void* LuaContextUserData(const lua_State* L);
bool LuaHasErrorHandler(lua_State* L);

struct LuaJitIO {
	lua_Func_fopen fopen_func = nullptr;
	lua_Func_popen popen_func = nullptr;
	lua_Func_pclose pclose_func = nullptr;
	lua_Func_system system_func = nullptr;
	lua_Func_remove remove_func = nullptr;
	lua_Func_rename rename_func = nullptr;
};

LuaJitIO& LuaJitGetIO(lua_State* L);
