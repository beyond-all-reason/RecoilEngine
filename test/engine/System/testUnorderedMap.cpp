/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "System/UnorderedMap.hpp"

#include <map>
#include <random>
#include <string>
#include <string_view>

#include <catch_amalgamated.hpp>

using StringMap = spring::unordered_map<std::string, int>;

TEST_CASE("String keys can be looked up by string_view")
{
	StringMap map;
	map["speed"] = 1;
	map["a key that is too long for the small string buffer"] = 2;
	const StringMap& constMap = map;

	// not null-terminated behind the key
	const std::string_view speed = std::string_view("speed limit").substr(0, 5);

	SECTION("find") {
		REQUIRE(map.find(speed) != map.end());
		CHECK(map.find(speed)->first == "speed");
		CHECK(constMap.find(speed)->second == 1);
		CHECK(map.find("a key that is too long for the small string buffer")->second == 2);
		CHECK(map.find(std::string("speed"))->second == 1);
		CHECK(map.find(std::string_view("speed limit")) == map.end());
		CHECK(map.find(std::string_view()) == map.end());
	}

	SECTION("contains, count, try_get") {
		CHECK(constMap.contains(speed));
		CHECK_FALSE(constMap.contains("spee"));
		CHECK(constMap.count(speed) == 1);
		REQUIRE(map.try_get(speed) != nullptr);
		CHECK(*map.try_get(speed) == 1);
		CHECK(constMap.try_get("spee") == nullptr);
	}

	SECTION("operator[] and erase") {
		map[speed] = 3;
		CHECK(map.size() == 2);
		CHECK(map.find("speed")->second == 3);

		{
			// the map must keep its own copy of a new key
			std::string key = "another key that is too long for the small string buffer";
			map[std::string_view(key)] = 4;
			key.assign(key.size(), 'x');
		}
		CHECK(map.size() == 3);
		CHECK(map.find("another key that is too long for the small string buffer")->second == 4);

		CHECK(map.erase(speed));
		CHECK_FALSE(map.erase(speed));
		CHECK(map.find("speed") == map.end());
		CHECK(map.size() == 2);
	}
}

TEST_CASE("Lookups by string and by string_view agree with std::map")
{
	StringMap map;
	std::map<std::string, int> reference;
	std::mt19937 rng(1);

	for (int i = 0; i < 20000; ++i) {
		const std::string key = std::string(rng() % 30, 'k') + std::to_string(rng() % 20);
		const std::string_view view = key;

		switch (rng() % 4) {
			case 0: { map[view] = i; reference[key] = i; } break;
			case 1: { map[key] = i; reference[key] = i; } break;
			case 2: { REQUIRE(map.erase(view) == (reference.erase(key) == 1)); } break;
			case 3: {
				const auto it = map.find(view);
				const auto refIt = reference.find(key);
				REQUIRE((it == map.end()) == (refIt == reference.end()));
				if (refIt != reference.end())
					REQUIRE(it->second == refIt->second);
			} break;
		}
	}

	REQUIRE(map.size() == reference.size());
	for (const auto& [key, value]: map)
		REQUIRE(reference.at(key) == value);
}

TEST_CASE("Maps with other keys or hashes take the key type")
{
	spring::unordered_map<int, int> intMap;
	intMap[7] = 8;
	CHECK(intMap.find(7)->second == 8);

	// std::hash<std::string> does not accept a string_view
	spring::unsynced_map<std::string, int> unsyncedMap;
	unsyncedMap["speed"] = 1;
	CHECK(unsyncedMap.find("speed")->second == 1);
}
