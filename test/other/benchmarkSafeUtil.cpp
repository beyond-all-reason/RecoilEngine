/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <random>
#include <string>

#include "System/SafeUtil.h"

namespace {
	using spring::FLOAT_TO_INT_EXCLUSIVE_LIMIT;

	int ConvertByRange(float value)
	{
		if (value >= FLOAT_TO_INT_EXCLUSIVE_LIMIT)
			return std::numeric_limits<int>::max();
		if (value <= -FLOAT_TO_INT_EXCLUSIVE_LIMIT)
			return std::numeric_limits<int>::min();
		return std::isnan(value) ? 0 : static_cast<int>(value);
	}

	int ConvertByBits(float value)
	{
		const auto magnitude = std::bit_cast<std::uint32_t>(value) & 0x7fffffffu;
		if (magnitude > std::bit_cast<std::uint32_t>(std::numeric_limits<float>::infinity()))
			return 0;
		if (magnitude < std::bit_cast<std::uint32_t>(FLOAT_TO_INT_EXCLUSIVE_LIMIT))
			return static_cast<int>(value);

		return (value > 0.0f) ? std::numeric_limits<int>::max() : std::numeric_limits<int>::min();
	}

	short ShortByRange(float value)
	{
		constexpr short MIN_VALUE = std::numeric_limits<short>::min();
		constexpr short MAX_VALUE = std::numeric_limits<short>::max();
		if (value >= MAX_VALUE)
			return MAX_VALUE;
		if (value <= MIN_VALUE)
			return MIN_VALUE;
		return std::isnan(value) ? 0 : static_cast<short>(value);
	}

	short ShortViaInt(float value)
	{
		using Limits = std::numeric_limits<short>;
		return std::isnan(value) ? 0 : static_cast<short>(spring::ClampFloatToInt(value, Limits::min(), Limits::max()));
	}

#if defined(__cpp_lib_saturation_arithmetic) && __cpp_lib_saturation_arithmetic >= 202603L
	// C++26 saturating_cast only accepts integers.
	short ShortViaSaturatingCast(float value)
	{
		return std::saturating_cast<short>(spring::SyncedFloatToInt(value));
	}
#endif

	int X86ByRange(float value)
	{
		if (value >= -FLOAT_TO_INT_EXCLUSIVE_LIMIT && value < FLOAT_TO_INT_EXCLUSIVE_LIMIT)
			return static_cast<int>(value);

		return std::numeric_limits<int>::min();
	}

	int ClampInDouble(float value, int lo, int hi)
	{
		if (static_cast<double>(value) >= hi)
			return hi;
		if (!(static_cast<double>(value) > lo))
			return lo;
		return static_cast<int>(value);
	}

	int ClampByRange(float value, int lo, int hi)
	{
		if (value >= FLOAT_TO_INT_EXCLUSIVE_LIMIT)
			return hi;
		if (!(value >= -FLOAT_TO_INT_EXCLUSIVE_LIMIT))
			return lo;
		return std::clamp(static_cast<int>(value), lo, hi);
	}

	int ClampViaSynced(float value, int lo, int hi)
	{
		return std::isnan(value) ? lo : std::clamp(spring::SyncedFloatToInt(value), lo, hi);
	}
}

// Run explicitly with test_SafeUtil "[benchmark]". Each sample converts a batch.
TEST_CASE("SafeUtil float conversions", "[.benchmark]")
{
	std::mt19937 rng(44);
	std::array<float, 4096> inputs;
	for (float& x: inputs)
		x = (rng() % (1023 * 16)) / 16.0f;

	const auto sum = [&](auto convert, auto... bounds) {
		std::uint32_t checksum = 0;
		for (float x: inputs)
			checksum += static_cast<std::uint32_t>(convert(x, bounds...));
		return checksum;
	};

	// Map dimensions are only known at runtime.
	volatile int mapMax = 1023;
	const int hi = mapMax;
	const auto run = [&](const std::string& label) {
		const auto agree = [hi](float x) {
			const int synced = spring::SyncedFloatToInt(x);
			const short rate = spring::SyncedFloatToShort(x);
			const int legacy = X86ByRange(x);
			const int clamped = spring::ClampFloatToInt(x, 0, hi);
			return synced == ConvertByRange(x) && synced == ConvertByBits(x)
				&& legacy == spring::X86FloatToInt(x) && static_cast<short>(legacy) == spring::TruncateFloatToShort(x)
				&& rate == ShortByRange(x) && rate == ShortViaInt(x)
#if defined(__cpp_lib_saturation_arithmetic) && __cpp_lib_saturation_arithmetic >= 202603L
				&& rate == ShortViaSaturatingCast(x)
#endif
				&& clamped == ClampInDouble(x, 0, hi) && clamped == ClampByRange(x, 0, hi)
				&& clamped == ClampViaSynced(x, 0, hi);
		};
		REQUIRE(std::all_of(inputs.begin(), inputs.end(), agree));

		BENCHMARK(label + "SyncedFloatToInt") { return sum(spring::SyncedFloatToInt); };
		BENCHMARK(label + "Range check") { return sum(ConvertByRange); };
		BENCHMARK(label + "Bit comparison") { return sum(ConvertByBits); };
		BENCHMARK(label + "SyncedFloatToShort") { return sum(spring::SyncedFloatToShort); };
		BENCHMARK(label + "Short by range") { return sum(ShortByRange); };
		BENCHMARK(label + "Short via int") { return sum(ShortViaInt); };
#if defined(__cpp_lib_saturation_arithmetic) && __cpp_lib_saturation_arithmetic >= 202603L
		BENCHMARK(label + "Short via saturating_cast") { return sum(ShortViaSaturatingCast); };
#endif
		BENCHMARK(label + "X86FloatToInt") { return sum(spring::X86FloatToInt); };
		BENCHMARK(label + "x86 by range") { return sum(X86ByRange); };
		BENCHMARK(label + "TruncateFloatToShort") { return sum(spring::TruncateFloatToShort); };
		BENCHMARK(label + "ClampFloatToInt") { return sum(spring::ClampFloatToInt, 0, hi); };
		BENCHMARK(label + "Clamp in double") { return sum(ClampInDouble, 0, hi); };
		BENCHMARK(label + "Clamp by range") { return sum(ClampByRange, 0, hi); };
		BENCHMARK(label + "Clamp via SyncedFloatToInt") { return sum(ClampViaSynced, 0, hi); };
	};

	run("Map / ");

	auto mixed = inputs;
	constexpr std::array SPECIAL = {
		std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN(), FLOAT_TO_INT_EXCLUSIVE_LIMIT, -0x1p32f,
	};
	for (float& x: inputs) {
		if (rng() % 100 == 0)
			x = SPECIAL[rng() % SPECIAL.size()];
	}
	run("Overflow and NaN / ");

	for (float& x: mixed)
		x = 2.0f * x - 512.0f;
	inputs = mixed;
	run("Signed / ");

	for (float& x: inputs)
		x = (rng() % (131072 * 16)) / 16.0f - 65536.0f;
	run("Angles / ");
}
