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
	constexpr T max = std::numeric_limits<T>::max();
	CHECK(spring::SaturatingAdd(T(100), T(25)) == 125);
	CHECK(spring::SaturatingAdd(max, T(0)) == max);
	CHECK(spring::SaturatingAdd(max, T(1)) == max);
	CHECK(spring::SaturatingMultiply(max, T(0)) == 0);
	CHECK(spring::SaturatingMultiply(max, T(1)) == max);
	CHECK(spring::SaturatingMultiply(max, T(2)) == max);

	if constexpr (std::signed_integral<T>) {
		constexpr T min = std::numeric_limits<T>::min();
		CHECK(spring::SaturatingAdd(min, T(-1)) == min);
		CHECK(spring::SaturatingAdd(min, max) == -1);
		CHECK(spring::SaturatingMultiply(min, T(-1)) == max);
		CHECK(spring::SaturatingMultiply(T(-1), min) == max);
		CHECK(spring::SaturatingMultiply(min, T(2)) == min);
		CHECK(spring::SaturatingMultiply(T(2), min) == min);
		CHECK(spring::SaturatingMultiply(T(-2), T(-3)) == 6);
	}
}
