/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include "LuaJit.h"
#include "lualib.h"

#ifdef RECOIL_LUAUI_JIT
#include "lstate.h"

// Both runtimes have a pointer followed by a byte. Recoil tags all threads
// with LUA_TTHREAD. In the pinned GC64 build this is the GC colour byte,
// whose bit 3 is reserved for userdata finalization and weak tables, never
// set for threads. Inspect object representation only. This includes
// coroutines created by Lua itself, without a global list or a current VM.
static_assert(offsetof(lua_State, tt) == 8 && LUA_TTHREAD == 8);

static inline bool IsJit(const lua_State* L)
{
	return reinterpret_cast<const unsigned char*>(L)[8] != LUA_TTHREAD;
}

// Recoil exports C++ symbols. LuaJIT exports C symbols. Reuse matching
// signatures and declare the numeric conversions at their actual widths.
namespace lj {
extern "C" {
	int luaJIT_live_traces(lua_State*);
	int luaopen_jit(lua_State*);
	int luaJIT_setmode(lua_State*, int, int);
	int lua_loadx(lua_State*, lua_Reader, void*, const char*, const char*);
	double lua_tonumber(lua_State*, int);
	ptrdiff_t lua_tointeger(lua_State*, int);
	int lua_toboolean(lua_State*, int);
	void lua_pushnumber(lua_State*, double);
	void lua_pushinteger(lua_State*, ptrdiff_t);
	decltype(::lua_atpanic) lua_atpanic;
	decltype(::lua_call) lua_call;
	decltype(::lua_checkstack) lua_checkstack;
	decltype(::lua_close) lua_close;
	decltype(::lua_concat) lua_concat;
	decltype(::lua_cpcall) lua_cpcall;
	decltype(::lua_createtable) lua_createtable;
	decltype(::lua_dump) lua_dump;
	decltype(::lua_equal) lua_equal;
	decltype(::lua_error) lua_error;
	decltype(::lua_gc) lua_gc;
	decltype(::lua_getallocf) lua_getallocf;
	decltype(::lua_getfenv) lua_getfenv;
	decltype(::lua_getfield) lua_getfield;
	decltype(::lua_gethook) lua_gethook;
	decltype(::lua_gethookcount) lua_gethookcount;
	decltype(::lua_gethookmask) lua_gethookmask;
	decltype(::lua_getinfo) lua_getinfo;
	decltype(::lua_getlocal) lua_getlocal;
	decltype(::lua_getmetatable) lua_getmetatable;
	decltype(::lua_getstack) lua_getstack;
	decltype(::lua_gettable) lua_gettable;
	decltype(::lua_gettop) lua_gettop;
	decltype(::lua_getupvalue) lua_getupvalue;
	decltype(::lua_insert) lua_insert;
	decltype(::lua_iscfunction) lua_iscfunction;
	decltype(::lua_isnumber) lua_isnumber;
	decltype(::lua_isstring) lua_isstring;
	decltype(::lua_isuserdata) lua_isuserdata;
	decltype(::lua_lessthan) lua_lessthan;
	decltype(::lua_newstate) lua_newstate;
	decltype(::lua_newthread) lua_newthread;
	decltype(::lua_newuserdata) lua_newuserdata;
	decltype(::lua_next) lua_next;
	decltype(::lua_objlen) lua_objlen;
	decltype(::lua_pcall) lua_pcall;
	decltype(::lua_pushboolean) lua_pushboolean;
	decltype(::lua_pushcclosure) lua_pushcclosure;
	decltype(::lua_pushlightuserdata) lua_pushlightuserdata;
	decltype(::lua_pushlstring) lua_pushlstring;
	decltype(::lua_pushnil) lua_pushnil;
	decltype(::lua_pushstring) lua_pushstring;
	decltype(::lua_pushthread) lua_pushthread;
	decltype(::lua_pushvalue) lua_pushvalue;
	decltype(::lua_pushvfstring) lua_pushvfstring;
	decltype(::lua_rawequal) lua_rawequal;
	decltype(::lua_rawget) lua_rawget;
	decltype(::lua_rawgeti) lua_rawgeti;
	decltype(::lua_rawset) lua_rawset;
	decltype(::lua_rawseti) lua_rawseti;
	decltype(::lua_remove) lua_remove;
	decltype(::lua_replace) lua_replace;
	decltype(::lua_resume) lua_resume;
	decltype(::lua_setallocf) lua_setallocf;
	decltype(::lua_setfenv) lua_setfenv;
	decltype(::lua_setfield) lua_setfield;
	decltype(::lua_sethook) lua_sethook;
	decltype(::lua_setlocal) lua_setlocal;
	decltype(::lua_setmetatable) lua_setmetatable;
	decltype(::lua_settable) lua_settable;
	decltype(::lua_settop) lua_settop;
	decltype(::lua_setupvalue) lua_setupvalue;
	decltype(::lua_status) lua_status;
	decltype(::lua_tocfunction) lua_tocfunction;
	decltype(::lua_tolstring) lua_tolstring;
	decltype(::lua_topointer) lua_topointer;
	decltype(::lua_tothread) lua_tothread;
	decltype(::lua_touserdata) lua_touserdata;
	decltype(::lua_type) lua_type;
	decltype(::lua_xmove) lua_xmove;
	decltype(::lua_yield) lua_yield;
	decltype(::luaopen_base) luaopen_base;
	decltype(::luaopen_math) luaopen_math;
	decltype(::luaopen_string) luaopen_string;
	decltype(::luaopen_table) luaopen_table;
}
}

#define LJ_CALL(fn, state, ...) do { if (IsJit(state)) return lj::fn(state __VA_OPT__(,) __VA_ARGS__); } while (0)
#define LUA_IO_HOOK(L, field) (IsJit(L) ? LuaJitGetIO(L).field : G(L)->field)

#else

static inline bool IsJit(const lua_State*) { return false; }
#define LJ_CALL(...) ((void)0)
#define LUA_IO_HOOK(L, field) G(L)->field

#endif
