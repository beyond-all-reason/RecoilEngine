/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <catch_amalgamated.hpp>
#include <limits>

#include "Map/MapPosition.h"
#include "System/SafeUtil.h"

TEST_CASE("Map queries allow positions beyond the edges before grid conversion")
{
	CHECK(IsSafeMapPosition({-1.0f, 0.0f, -1.0f}));
	CHECK(IsSafeMapPosition({65544.0f, 0.0f, -8.0f}));
	CHECK_FALSE(IsSafeMapPosition({std::numeric_limits<float>::max(), 0.0f, 0.0f}));
	CHECK_FALSE(IsSafeMapPosition({0.0f, 0.0f, -std::numeric_limits<float>::infinity()}));
	CHECK_FALSE(IsSafeMapPosition({std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}));
}

TEST_CASE("ClampFloatToInt")
{
	CHECK(spring::ClampFloatToInt(12.75f, 0, 1024) == 12);
	CHECK(spring::ClampFloatToInt(-1.0f, 0, 1024) == 0);
	CHECK(spring::ClampFloatToInt(2048.0f, 0, 1024) == 1024);
	CHECK(spring::ClampFloatToInt(0x1p31f, 0, 1024) == 1024);
	CHECK(spring::ClampFloatToInt(0x1p31f, 1, std::numeric_limits<int>::max()) == std::numeric_limits<int>::max());
	CHECK(spring::ClampFloatToInt(std::numeric_limits<float>::infinity(), 1, 128) == 128);
	CHECK(spring::ClampFloatToInt(-std::numeric_limits<float>::infinity(), 1, 128) == 1);
	CHECK(spring::ClampFloatToInt(std::numeric_limits<float>::quiet_NaN(), 1, 128) == 1);
}

TEST_CASE("SaturatingAdd")
{
	const int minInt = std::numeric_limits<int>::min();
	const int maxInt = std::numeric_limits<int>::max();
	CHECK(spring::SaturatingAdd(100, 25) == 125);
	CHECK(spring::SaturatingAdd(100, -25) == 75);
	CHECK(spring::SaturatingAdd(maxInt - 1, 10) == maxInt);
	CHECK(spring::SaturatingAdd(minInt + 1, -10) == minInt);
	CHECK(spring::SaturatingAdd(maxInt, 1) == maxInt);
}
