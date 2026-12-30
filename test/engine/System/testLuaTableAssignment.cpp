/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "LuaInclude.h"

#include <catch_amalgamated.hpp>

#include <string>

using Catch::Matchers::EndsWith;

static int RawSetI(lua_State* L)
{
	lua_settop(L, 3);
	lua_rawseti(L, 1, lua_tointeger(L, 2));
	return 0;
}

struct LuaState {
	lua_State* L = luaL_newstate();

	LuaState()
	{
		lua_pushcfunction(L, luaopen_base);
		lua_call(L, 0, 0);
		lua_register(L, "rawseti", RawSetI);
	}
	~LuaState() { lua_close(L); }

	std::string Error(const std::string& code)
	{
		std::string message;
		if (luaL_loadstring(L, code.c_str()) != 0 || lua_pcall(L, 0, 0, 0) != 0)
			message = luaL_tosstring(L, -1);
		lua_settop(L, 0);
		return message;
	}

	void Run(const std::string& code) { REQUIRE(Error(code) == ""); }

	bool Eval(const std::string& expression)
	{
		Run("result = " + expression);
		lua_getglobal(L, "result");
		const bool result = lua_toboolean(L, -1);
		lua_settop(L, 0);
		return result;
	}
};

TEST_CASE("Inserted keys are kept across table regrowth")
{
	LuaState lua;
	lua.Run(R"lua(
		keys, count = {true, false}, 2
		for i = 1, 200 do
			for _, key in ipairs({"key" .. i, i, i + 0.5, {}}) do
				count = count + 1
				keys[count] = key
			end
		end
	)lua");

	lua.Run("t = {}; for i = 1, count do t[keys[i]] = i end");
	lua.Run("wrong = 0; for i = 1, count do if t[keys[i]] ~= i then wrong = wrong + 1 end end");
	CHECK(lua.Eval("wrong == 0"));
	lua.Run("visited = 0; for _ in pairs(t) do visited = visited + 1 end");
	CHECK(lua.Eval("visited == count"));
}

TEST_CASE("Assigning to a nil or NaN key raises an error")
{
	const auto [key, message] = GENERATE(table<std::string, std::string>({
		{"nil", "table index is nil"},
		{"0/0", "table index is NaN"},
	}));
	const std::string value = GENERATE("1", "false", "nil");
	const std::string assignment = "[" + key + "] = " + value;
	const std::string arguments = ", " + key + ", " + value + ")";
	CAPTURE(key, value);

	LuaState lua;
	lua.Run("t = {}");
	CHECK_THAT(lua.Error("t" + assignment), EndsWith(message));
	CHECK_THAT(lua.Error("setmetatable({}, {})" + assignment), EndsWith(message));
	CHECK_THAT(lua.Error("setmetatable({}, {__newindex = {}})" + assignment), EndsWith(message));
	CHECK_THAT(lua.Error("setmetatable({}, {__newindex = rawset})" + assignment), EndsWith(message));
	CHECK_THAT(lua.Error("rawset({}" + arguments), EndsWith(message));
	CHECK_THAT(lua.Error("rawset(setmetatable({}, {__newindex = function() end})" + arguments), EndsWith(message));

	// The table and the VM are still usable after the errors.
	CHECK(lua.Eval("next(t) == nil"));
	lua.Run("t.key = 1; collectgarbage()");
	CHECK(lua.Eval("t.key == 1"));
}

TEST_CASE("Assigning a nil value removes present keys and ignores absent keys")
{
	const std::string set = GENERATE("function(t, k, v) t[k] = v end", "rawset", "rawseti");
	CAPTURE(set);

	LuaState lua;
	lua.Run("set = " + set);

	SECTION("present keys") {
		lua.Run("t = {1, 2, 3, [100] = 4}");
		lua.Run("set(t, 3, nil); set(t, 100, nil)");
		CHECK(lua.Eval("t[1] == 1 and t[2] == 2"));
		CHECK(lua.Eval("t[3] == nil"));
		CHECK(lua.Eval("t[100] == nil"));
	}

	SECTION("absent keys, inside a pairs loop") {
		// The hash part has a length of a power of two, so any insertion rehashes the table.
		lua.Run("t = {}; for i = 1, 16 do t['key' .. i] = i end");
		lua.Run(R"lua(
			visited, distinct, seen = 0, 0, {}
			for key, i in pairs(t) do
				visited = visited + 1
				if not seen[i] then distinct = distinct + 1 end
				seen[i] = true
				t[key] = nil
				set(t, 1000 + i, nil)
			end
		)lua");
		CHECK(lua.Eval("visited == 16"));
		CHECK(lua.Eval("distinct == 16"));
		CHECK(lua.Eval("next(t) == nil"));
	}
}

TEST_CASE("__newindex is called only given absent keys")
{
	LuaState lua;
	lua.Run("calls = 0");
	lua.Run("t = setmetatable({key = 1}, {__newindex = function() calls = calls + 1 end})");

	lua.Run("t.key = 2");
	CHECK(lua.Eval("calls == 0 and t.key == 2"));
	lua.Run("t.key = nil");
	CHECK(lua.Eval("calls == 0 and t.key == nil"));
	lua.Run("t.key = 3");
	CHECK(lua.Eval("calls == 1 and t.key == nil"));
	lua.Run("t.absent = nil");
	CHECK(lua.Eval("calls == 2 and next(t) == nil"));
}

TEST_CASE("A table as __newindex stores the assignments")
{
	LuaState lua;
	lua.Run("target = {}; t = setmetatable({}, {__newindex = target})");

	lua.Run("t.key = 1");
	CHECK(lua.Eval("target.key == 1 and next(t) == nil"));
	lua.Run("t.key = nil");
	CHECK(lua.Eval("next(target) == nil and next(t) == nil"));
}

TEST_CASE("rawset as __newindex stores the assignments")
{
	LuaState lua;
	lua.Run("t = setmetatable({}, {__newindex = rawset})");

	lua.Run("t.key = 1");
	CHECK(lua.Eval("t.key == 1"));
	lua.Run("t.key = nil");
	CHECK(lua.Eval("next(t) == nil"));
	lua.Run("t.key = 2");
	CHECK(lua.Eval("t.key == 2"));
}

TEST_CASE("__newindex is called when added to an existing metatable")
{
	const std::string set = GENERATE("function(t, k, v) t[k] = v end", "rawset");
	CAPTURE(set);

	LuaState lua;
	lua.Run("set = " + set);
	lua.Run("calls = 0; mt = {}; t = setmetatable({}, mt)");

	// Lua caches the lack of a metamethod on the metatable
	// so must update correctly when the metatable receives new assignments
	lua.Run("t.before = 1");
	lua.Run("set(mt, '__newindex', function() calls = calls + 1 end)");
	lua.Run("t.after = 1");
	CHECK(lua.Eval("calls == 1"));
	CHECK(lua.Eval("t.before == 1 and t.after == nil"));
}

TEST_CASE("__newindex is passed, and can handle, nil and NaN keys")
{
	LuaState lua;
	lua.Run("t = setmetatable({}, {__newindex = function(_, k, v) key, value = k, v end})");

	lua.Run("key = 'unset'; t[nil] = 1");
	CHECK(lua.Eval("key == nil and value == 1"));
	lua.Run("key = 'unset'; t[nil] = nil");
	CHECK(lua.Eval("key == nil and value == nil"));
	lua.Run("key = 'unset'; t[0/0] = 1");
	CHECK(lua.Eval("key ~= key and value == 1"));
	lua.Run("key = 'unset'; t[0/0] = nil");
	CHECK(lua.Eval("key ~= key and value == nil"));

	CHECK(lua.Eval("next(t) == nil"));
}
