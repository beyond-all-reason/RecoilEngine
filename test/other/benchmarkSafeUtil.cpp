/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <random>
#include <string>

#include "System/SafeUtil.h"

namespace {
	using spring::FLOAT_TO_INT_EXCLUSIVE_LIMIT;

	int ConvertByRange(float value)
	{
		if (value >= -FLOAT_TO_INT_EXCLUSIVE_LIMIT && value < FLOAT_TO_INT_EXCLUSIVE_LIMIT)
			return static_cast<int>(value);

		return std::numeric_limits<int>::min();
	}

	int ConvertByBits(float value)
	{
		const auto magnitude = std::bit_cast<std::uint32_t>(value) & 0x7fffffffu;
		if (magnitude < std::bit_cast<std::uint32_t>(FLOAT_TO_INT_EXCLUSIVE_LIMIT))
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
		if (value >= FLOAT_TO_INT_EXCLUSIVE_LIMIT)
			return hi;
		return std::clamp(spring::SyncedFloatToInt(value), lo, hi);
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
		REQUIRE(std::all_of(inputs.begin(), inputs.end(), [hi](float x) {
			const int synced = spring::SyncedFloatToInt(x);
			const int clamped = spring::ClampFloatToInt(x, 0, hi);
			return synced == ConvertByRange(x) && synced == ConvertByBits(x)
				&& clamped == ClampInDouble(x, 0, hi) && clamped == ClampByRange(x, 0, hi)
				&& clamped == ClampViaSynced(x, 0, hi);
		}));

		BENCHMARK(label + "SyncedFloatToInt") { return sum(spring::SyncedFloatToInt); };
		BENCHMARK(label + "Range check") { return sum(ConvertByRange); };
		BENCHMARK(label + "Bit comparison") { return sum(ConvertByBits); };
		BENCHMARK(label + "ClampFloatToInt") { return sum(spring::ClampFloatToInt, 0, hi); };
		BENCHMARK(label + "Clamp in double") { return sum(ClampInDouble, 0, hi); };
		BENCHMARK(label + "Clamp by range") { return sum(ClampByRange, 0, hi); };
		BENCHMARK(label + "Clamp via SyncedFloatToInt") { return sum(ClampViaSynced, 0, hi); };
	};

	run("Map / ");

	auto mixed = inputs;
	for (float& x: inputs) {
		if (rng() % 100 == 0)
			x = (rng() & 1) ? -std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
	}
	run("Non-finite / ");

	for (float& x: mixed)
		x = 2.0f * x - 512.0f;
	inputs = mixed;
	run("Signed / ");
}
