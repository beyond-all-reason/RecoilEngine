/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef SAFE_UTIL_H
#define SAFE_UTIL_H

#include <algorithm>
#include <cmath>
#include <concepts>
#include <limits>
#include <cstring>
#include <type_traits>
#include <memory>

namespace spring {
	template<class T> inline void SafeDestruct(T*& p)
	{
		if (p == nullptr) return;
		T* tmp = p; p = nullptr; tmp->~T();
	}

	/**
	 * @brief Safe alternative to "delete obj;"
	 * Safely deletes an object, by first setting the pointer to NULL and then
	 * deleting.
	 * This way, it is guaranteed that other objects can not access the object
	 * through the pointer while the object is running its destructor.
	 */
	template<class T> inline void SafeDelete(T& p)
	{
		T tmp = p; p = nullptr; delete tmp;
	}

	/**
	 * @brief Safe alternative to "delete [] obj;"
	 * Safely deletes an array object, by first setting the pointer to NULL and then
	 * deleting.
	 * This way, it is guaranteed that other objects can not access the object
	 * through the pointer while the object is running its destructor.
	 */
	template<class T> inline void SafeDeleteArray(T*& p)
	{
		T* tmp = p; p = nullptr; delete[] tmp;
	}


	template<typename T> inline T SafeDivide(const T a, const T b)
	{
		if (b == T(0))
			return a;

		return (a / b);
	}

	// Keep the signed minimum unchanged: its magnitude cannot be represented in T.
	template<std::signed_integral T>
	constexpr T abs(T value)
	{
		return (value < 0 && value != std::numeric_limits<T>::min()) ? -value : value;
	}

	// INT_MAX rounds up to this first positive float outside the int range.
	inline constexpr float FLOAT_TO_INT_EXCLUSIVE_LIMIT = 0x1p31f;

	constexpr int ClampFloatToInt(float value, int minValue, int maxValue)
	{
		// Clamp as integers so bounds beyond 2^24 stay exact.
		if (std::abs(value) < FLOAT_TO_INT_EXCLUSIVE_LIMIT)
			return std::clamp(static_cast<int>(value), minValue, maxValue);

		// NaN and negative overflow both map to the lower bound.
		return (value > 0.0f) ? maxValue : minValue;
	}

	// Match x86 CVTTSS2SI. The fallback also gives the correct result for INT_MIN.
	constexpr int SyncedFloatToInt(float value)
	{
		return (std::abs(value) < FLOAT_TO_INT_EXCLUSIVE_LIMIT)
			? static_cast<int>(value)
			: std::numeric_limits<int>::min();
	}

	constexpr short SyncedFloatToShort(float value)
	{
		return static_cast<short>(SyncedFloatToInt(value));
	}

	// Updated version of https://stackoverflow.com/questions/49658182/does-c-have-an-equivalent-boostnumeric-castdesttypesourcetype

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wimplicit-const-int-float-conversion"
#endif
    template<typename TOut, typename TIn>
    inline TOut SafeCast(TIn value)
    {
        using DstLim = std::numeric_limits<TOut>;
        using SrcLim = std::numeric_limits<TIn>;

        constexpr bool positive_overflow_possible = DstLim::max() < SrcLim::max();
        constexpr bool negative_overflow_possible = SrcLim::is_signed || (DstLim::lowest() > SrcLim::lowest());

        // unsigned <-- unsigned
        if constexpr ((!DstLim::is_signed) && (!SrcLim::is_signed)) {
            if (positive_overflow_possible && (value > DstLim::max())) {
                return DstLim::max();
            }
        }
        // unsigned <-- signed
        else if constexpr ((!DstLim::is_signed) && SrcLim::is_signed) {
            if (positive_overflow_possible && (value > DstLim::max())) {
                return DstLim::max();
            }
            else if (negative_overflow_possible && (value < 0)) {
                return static_cast<TOut>(0);
            }

        }
        // signed <-- unsigned
        else if constexpr (DstLim::is_signed && (!SrcLim::is_signed)) {
            if (positive_overflow_possible && (value > DstLim::max())) {
                return DstLim::max();
            }
        }
        // signed <-- signed
        else if constexpr (DstLim::is_signed && SrcLim::is_signed) {
            if (positive_overflow_possible && (value > DstLim::max())) {
                return DstLim::max();
            }
            else if (negative_overflow_possible && (value < DstLim::lowest())) {
                return DstLim::lowest();
            }
        }

        // limits have been checked, therefore safe to cast
        return static_cast<TOut>(value);
    }
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

    template<typename TOut, typename TIn>
    TOut bit_cast(TIn t1) {
        static_assert(sizeof(TIn) == sizeof(TOut), "Types must match sizes");
        static_assert(std::is_trivially_copyable<TIn>::value , "Requires TriviallyCopyable input");
        static_assert(std::is_trivially_copyable<TOut>::value, "Requires TriviallyCopyable output");
        static_assert(std::is_trivially_default_constructible<TOut>::value,
            "This implementation additionally requires destination type to be trivially default-constructible");

        TOut t2;
        std::memcpy(std::addressof(t2), std::addressof(t1), sizeof(TIn));
        return t2;
    }

	// Stores src into dst only when their bytes differ. Per-frame passes mostly recompute
	// unchanged values, and an unconditional store moves the cache line to the storing core
	// (a different one each frame in MT passes). Compared bytewise because operator== of
	// float3 and float4 has a tolerance.
	template<typename T> inline bool StoreIfChanged(T& dst, const T& src)
	{
		static_assert(std::is_trivially_copyable_v<T>, "Requires TriviallyCopyable type");

		if (std::memcmp(&dst, &src, sizeof(T)) == 0)
			return false;

		dst = src;
		return true;
	}


};

#endif

