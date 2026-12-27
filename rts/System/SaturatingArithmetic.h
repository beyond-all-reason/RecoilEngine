/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include <concepts>
#include <limits>
#include <numeric>
#include <type_traits>

namespace spring {
	// Match C++26 saturation arithmetic, including signed and unsigned char,
	// but excluding bool and the distinct character types.
	template<typename T>
	concept SaturatingInteger = std::integral<T> && !std::same_as<T, bool> &&
		(std::same_as<T, std::make_signed_t<T>> || std::same_as<T, std::make_unsigned_t<T>>);

	template<SaturatingInteger T>
	constexpr T SaturatingAdd(T lhs, T rhs) noexcept
	{
#if defined(__cpp_lib_saturation_arithmetic) && __cpp_lib_saturation_arithmetic >= 202603L
		return std::saturating_add(lhs, rhs);
#else
		constexpr T max = std::numeric_limits<T>::max();
		constexpr T min = std::numeric_limits<T>::min();
		if (rhs > 0 && lhs > max - rhs)
			return max;
		if (rhs < 0 && lhs < min - rhs)
			return min;
		return lhs + rhs;
#endif
	}

	template<SaturatingInteger T>
	constexpr T SaturatingMultiply(T lhs, T rhs) noexcept
	{
#if defined(__cpp_lib_saturation_arithmetic) && __cpp_lib_saturation_arithmetic >= 202603L
		return std::saturating_mul(lhs, rhs);
#else
		constexpr T max = std::numeric_limits<T>::max();
		constexpr T min = std::numeric_limits<T>::min();
		// Divide min only by positive operands to avoid min / -1.
		if (rhs > 0) {
			if (lhs > max / rhs)
				return max;
			if (lhs < min / rhs)
				return min;
		} else if (rhs < 0) {
			if (lhs < max / rhs)
				return max;
			if (lhs > 0 && rhs < min / lhs)
				return min;
		}
		return lhs * rhs;
#endif
	}
}
