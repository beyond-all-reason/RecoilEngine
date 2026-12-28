/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <catch_amalgamated.hpp>
#include <cstdint>
#include <limits>

#include "System/SaturatingArithmetic.h"

template<typename T, typename U>
concept CanSaturate = requires(T x, U y) {
	{ spring::SaturatingAdd(x, y) } -> std::same_as<T>;
	{ spring::SaturatingMultiply(x, y) } -> std::same_as<T>;
};

static_assert(CanSaturate<signed char, signed char>);
static_assert(CanSaturate<unsigned char, unsigned char>);
static_assert(!CanSaturate<bool, bool>);
static_assert(!CanSaturate<char, char>);
static_assert(!CanSaturate<float, float>);
static_assert(!CanSaturate<int, unsigned>);
static_assert(!CanSaturate<short, int>);
static_assert(spring::SaturatingAdd<std::int8_t>(120, 10) == 127);
static_assert(spring::SaturatingMultiply<std::uint8_t>(16, 16) == 255);

TEMPLATE_TEST_CASE("Saturating integer arithmetic", "", int, std::int64_t, unsigned, std::uint64_t)
{
	using T = TestType;
	constexpr T MAX_VALUE = std::numeric_limits<T>::max();
	CHECK(spring::SaturatingAdd(T(100), T(25)) == 125);
	CHECK(spring::SaturatingAdd(MAX_VALUE, T(0)) == MAX_VALUE);
	CHECK(spring::SaturatingAdd(MAX_VALUE, T(1)) == MAX_VALUE);
	CHECK(spring::SaturatingMultiply(MAX_VALUE, T(0)) == 0);
	CHECK(spring::SaturatingMultiply(MAX_VALUE, T(1)) == MAX_VALUE);
	CHECK(spring::SaturatingMultiply(MAX_VALUE, T(2)) == MAX_VALUE);

	if constexpr (std::signed_integral<T>) {
		constexpr T MIN_VALUE = std::numeric_limits<T>::min();
		CHECK(spring::SaturatingAdd(MIN_VALUE, T(-1)) == MIN_VALUE);
		CHECK(spring::SaturatingAdd(MIN_VALUE, MAX_VALUE) == -1);
		CHECK(spring::SaturatingMultiply(MIN_VALUE, T(-1)) == MAX_VALUE);
		CHECK(spring::SaturatingMultiply(T(-1), MIN_VALUE) == MAX_VALUE);
		CHECK(spring::SaturatingMultiply(MIN_VALUE, T(2)) == MIN_VALUE);
		CHECK(spring::SaturatingMultiply(T(2), MIN_VALUE) == MIN_VALUE);
		CHECK(spring::SaturatingMultiply(T(-2), T(-3)) == 6);
	}
}
