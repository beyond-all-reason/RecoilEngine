/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <catch_amalgamated.hpp>
#include <limits>

#include "Map/MapPosition.h"

TEST_CASE("Map queries allow positions beyond the edges before grid conversion")
{
	CHECK_FALSE(IsSafeMapPosition({-1e6f, 0.0f, 0.0f}));
	CHECK_FALSE(IsSafeMapPosition({0.0f, 0.0f, 1e6f}));
	CHECK(IsSafeMapPosition({-1.0f, 0.0f, -1.0f}));
	CHECK(IsSafeMapPosition({65544.0f, 0.0f, -8.0f}));
	CHECK_FALSE(IsSafeMapPosition({std::numeric_limits<float>::max(), 0.0f, 0.0f}));
	CHECK_FALSE(IsSafeMapPosition({0.0f, 0.0f, -std::numeric_limits<float>::infinity()}));
	CHECK_FALSE(IsSafeMapPosition({std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}));
}
