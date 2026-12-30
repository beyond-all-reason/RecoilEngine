/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "LuaInclude.h"

#include <catch_amalgamated.hpp>

#include <memory>

TEST_CASE("Lua integer formatting and parsing use the same width on all platforms")
{
	std::unique_ptr<lua_State, decltype(&lua_close)> state(luaL_newstate(), lua_close);
	lua_State* L = state.get();
	REQUIRE(L != nullptr);
	for (auto lib: {luaopen_base, luaopen_string}) {
		lua_pushcfunction(L, lib);
		lua_call(L, 0, 0);
	}

	const char* code = R"lua(
		local fmt = string.format
		assert(fmt("%d", 2^31) == "2147483648")
		assert(fmt("%u", 2^32) == "4294967296")
		assert(fmt("%i", -1.75) == "-1")
		assert(fmt("%x", -1) == "ffffffffffffffff")
		assert(fmt("%X", -1.75) == "FFFFFFFFFFFFFFFF")
		assert(fmt("%o", 15) == "17")
		assert(fmt("%u", -0.75) == "0")

		-- Single-precision neighbors of the signed and unsigned limits.
		assert(fmt("%d", -2^63) == "-9223372036854775808")
		assert(fmt("%d", 2^63 - 2^39) == "9223371487098961920")
		assert(fmt("%u", -2^63) == "9223372036854775808")
		assert(fmt("%u", 2^63) == "9223372036854775808")
		assert(fmt("%x", 2^64 - 2^40) == "ffffff0000000000")
		assert(fmt("%d", 2^63) == "9223372036854775807")
		assert(fmt("%i", -2^63 - 2^40) == "-9223372036854775808")
		assert(fmt("%u", 2^64) == "18446744073709551615")
		assert(fmt("%x", -2^63 - 2^40) == "8000000000000000")
		assert(fmt("%+022d", 1e30) == "+009223372036854775807")
		assert(fmt("%d", -1e30) == "-9223372036854775808")
		assert(fmt("%X", 1e30) == "FFFFFFFFFFFFFFFF")
		assert(fmt("%o", 1e30) == "1777777777777777777777")

		assert(0x1FFFFFFFF == 2^33)
		assert("0x1FFFFFFFF" + 0 == 2^33)
		assert(tonumber("1FFFFFFFF", 16) == 2^33)
		assert(tonumber("-1", 16) == 2^64)
		assert(fmt("%u", tonumber("-1", 16)) == "18446744073709551615")
	)lua";

	REQUIRE(luaL_loadstring(L, code) == 0);
	const int result = lua_pcall(L, 0, 0, 0);
	if (result != 0)
		FAIL(lua_tostring(L, -1));
}
