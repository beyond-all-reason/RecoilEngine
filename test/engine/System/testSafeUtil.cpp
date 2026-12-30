/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <catch_amalgamated.hpp>
#include <cstdint>
#include <limits>

#include "System/SafeUtil.h"

TEMPLATE_TEST_CASE("spring::abs preserves the signed minimum", "", std::int8_t, int, std::int64_t)
{
	using T = TestType;
	constexpr T MIN_VALUE = std::numeric_limits<T>::min();
	constexpr T MAX_VALUE = std::numeric_limits<T>::max();
	static_assert(std::same_as<decltype(spring::abs(T{})), T>);
	CHECK(spring::abs(MIN_VALUE) == MIN_VALUE);
	CHECK(spring::abs(T(MIN_VALUE + 1)) == MAX_VALUE);
	CHECK(spring::abs(T(-1)) == 1);
	CHECK(spring::abs(T(0)) == 0);
	CHECK(spring::abs(MAX_VALUE) == MAX_VALUE);
}

TEST_CASE("ClampFloatToInt")
{
	constexpr int MIN_VALUE = std::numeric_limits<int>::min();
	constexpr int MAX_VALUE = std::numeric_limits<int>::max();
	CHECK(spring::ClampFloatToInt(12.75f, 0, 1024) == 12);
	CHECK(spring::ClampFloatToInt(-3.75f, -10, 0) == -3);
	CHECK(spring::ClampFloatToInt(-1.0f, 0, 1024) == 0);
	CHECK(spring::ClampFloatToInt(16777216.0f, 0, 16777217) == 16777216);
	CHECK(spring::ClampFloatToInt(-16777216.0f, -16777217, 0) == -16777216);
	CHECK(spring::ClampFloatToInt(2048.0f, 0, 1024) == 1024);
	CHECK(spring::ClampFloatToInt(spring::FLOAT_TO_INT_EXCLUSIVE_LIMIT, 0, 1024) == 1024);
	CHECK(spring::ClampFloatToInt(spring::FLOAT_TO_INT_EXCLUSIVE_LIMIT, 1, MAX_VALUE) == MAX_VALUE);
	CHECK(spring::ClampFloatToInt(-spring::FLOAT_TO_INT_EXCLUSIVE_LIMIT, -128, 0) == -128);
	CHECK(spring::ClampFloatToInt(-spring::FLOAT_TO_INT_EXCLUSIVE_LIMIT, MIN_VALUE, MAX_VALUE) == MIN_VALUE);
	CHECK(spring::ClampFloatToInt(2147483520.0f, MIN_VALUE, MAX_VALUE) == 2147483520);
	CHECK(spring::ClampFloatToInt(-2147483520.0f, MIN_VALUE, MAX_VALUE) == -2147483520);
	CHECK(spring::ClampFloatToInt(std::numeric_limits<float>::infinity(), 1, 128) == 128);
	CHECK(spring::ClampFloatToInt(-std::numeric_limits<float>::infinity(), 1, 128) == 1);
	CHECK(spring::ClampFloatToInt(std::numeric_limits<float>::quiet_NaN(), 1, 128) == 1);
}

TEST_CASE("Synced integer conversion truncates and uses INT_MIN for invalid values")
{
	constexpr int MIN_VALUE = std::numeric_limits<int>::min();
	CHECK(spring::SyncedFloatToInt(-3.75f) == -3);
	CHECK(spring::SyncedFloatToInt(-2147483520.0f) == -2147483520);
	CHECK(spring::SyncedFloatToInt(2147483520.0f) == 2147483520);
	CHECK(spring::SyncedFloatToInt(spring::FLOAT_TO_INT_EXCLUSIVE_LIMIT) == MIN_VALUE);
	CHECK(spring::SyncedFloatToInt(-spring::FLOAT_TO_INT_EXCLUSIVE_LIMIT) == MIN_VALUE);
	CHECK(spring::SyncedFloatToInt(-2147483904.0f) == MIN_VALUE);
	CHECK(spring::SyncedFloatToInt(-std::numeric_limits<float>::infinity()) == MIN_VALUE);
	CHECK(spring::SyncedFloatToInt(std::numeric_limits<float>::infinity()) == MIN_VALUE);
	CHECK(spring::SyncedFloatToInt(std::numeric_limits<float>::quiet_NaN()) == MIN_VALUE);
}

TEST_CASE("Synced headings wrap after conversion to int")
{
	CHECK(spring::SyncedFloatToShort(32768.0f) == -32768);
	CHECK(spring::SyncedFloatToShort(-32769.0f) == 32767);
	CHECK(spring::SyncedFloatToShort(65535.75f) == -1);
	CHECK(spring::SyncedFloatToShort(65536.0f) == 0);
	CHECK(spring::SyncedFloatToShort(spring::FLOAT_TO_INT_EXCLUSIVE_LIMIT) == 0);
	CHECK(spring::SyncedFloatToShort(std::numeric_limits<float>::quiet_NaN()) == 0);
}
