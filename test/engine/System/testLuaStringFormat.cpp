/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "LuaInclude.h"

#include <catch_amalgamated.hpp>

#include <memory>
#include <string>

TEST_CASE("Lua string.format float signs and field widths")
{
	std::unique_ptr<lua_State, decltype(&lua_close)> state(luaL_newstate(), lua_close);
	lua_State* L = state.get();
	REQUIRE(L != nullptr);
	lua_pushcfunction(L, luaopen_string);
	lua_call(L, 0, 1);

	const auto check = [L](const char* format, float value, const std::string& expected) {
		CAPTURE(format, value);
		lua_getfield(L, -1, "format");
		lua_pushstring(L, format);
		lua_pushnumber(L, value);
		REQUIRE(lua_pcall(L, 2, 1, 0) == 0);
		CHECK(luaL_tosstring(L, -1) == expected);
		lua_pop(L, 1);
	};

	check("%+.0f/s", 191, "+191/s");
	check("%+8.2f", 1.25f, "   +1.25");
	check("% 6.1f", 2.5f, "   2.5");
	check("% .1f", 2.5f, " 2.5");
	check("%+06.1f", -2.5f, "-002.5");
	check("%0+6.1f", 2.5f, "+002.5");
	check("%-07.1f", 2.5f, "2.5    ");
	check("% +.1f", 0.0f, "+0.0");
	check("%+.1f", -0.0f, "-0.0");
	check("%2.1f", 123.5f, "123.5");
	check("%99.1f", 1.5f, std::string(96, ' ') + "1.5");
	check("%.2f%%", 1.25f, "1.25%");
}
