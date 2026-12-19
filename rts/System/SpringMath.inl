/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

//                  F(N=2) = H(-32768 / 32767)
//
//                         ^
//                         |
//                         |
// F(W=3) = H(-16384)  <---o--->  F(E=1) = H(16384)
//                         |
//                         |
//                         v
//
//                  F(S=0) = H(0)
inline short int GetHeadingFromFacing(const int facing)
{
	switch (facing) {
		case FACING_SOUTH: return      0;
		case FACING_EAST : return  16384;
		case FACING_NORTH: return  32767;
		case FACING_WEST : return -16384;
		default          : return      0;
	}
}

// headings are circular 16-bit integer angles, so sums of them are meant to wrap.
// float->short is UB once out of range, so the float side has to be in range
// already; the assert catches a caller that is not in debug builds.
inline short int FloatToHeading(const float angle)
{
	assert(angle >= static_cast<float>(std::numeric_limits<short int>::min())
		&& angle <= static_cast<float>(std::numeric_limits<short int>::max()));

	return static_cast<short int>(spring::SyncedFloatToInt(angle));
}

// For a float that reaches a heading without being known to be in range: an
// argument from Lua, a turn rate a script set. In range of int this is the
// plain conversion, whose low 16 bits wrap as headings are meant to. Outside
// it (and for NaN) the conversion is undefined: x86 produces INT_MIN, whose
// low 16 bits are 0, while arm64 saturates and gives -1. Return what x86
// computes, on every platform.
inline short int FloatToHeadingWrapped(const float angle)
{
	if (angle >= -2147483648.0f && angle < 2147483648.0f)
		return static_cast<short int>(static_cast<int>(angle));

	return static_cast<short int>(std::numeric_limits<int>::min());
}

inline int GetFacingFromHeading(const short int heading)
{
	if (heading >= 0) {
		if (heading <  8192) { return FACING_SOUTH; }
		if (heading < 24576) { return FACING_EAST ; }
		return FACING_NORTH;
	} else {
		if (heading >=  -8192) { return FACING_SOUTH; }
		if (heading >= -24576) { return FACING_WEST ; }
		return FACING_NORTH;
	}
}

inline float GetHeadingFromVectorF(const float dx, const float dz)
{
	float h = 0.0f;

	if (std::fabs(dz) > SPRING_HEADING_EPSILON) {
		// FIX: Use a tiny, sign-preserving offset to ensure dz never flips signs
		// while protecting against division overflows.
		const float safe_dz = dz + (std::copysign(SPRING_HEADING_EPSILON, dz));
		const float d  = dx / safe_dz;
		const float dd = d * d;

		if (math::fabs(d) > 1.0f) {
			h = std::copysign(1.0f, d) * math::HALFPI - d / (dd + 0.28f);
		} else {
			h = d / (1.0f + 0.28f * dd);
		}

		// add PI (if dx > 0) or -PI (if dx < 0) when dz < 0
		h += ((math::PI * ((dx > 0.0f) * 2.0f - 1.0f)) * (dz < 0.0f));
	} else {
		h = math::HALFPI * ((dx > 0.0f) * 2.0f - 1.0f);
	}

	return h;
}

inline short int GetHeadingFromVector(const float dx, const float dz)
{
	constexpr float s = SPRING_MAX_HEADING * math::INVPI;
	const     float h = GetHeadingFromVectorF(dx, dz) * s;

	// Prevents h from going beyond SPRING_MAX_HEADING.
	// If h goes beyond SPRING_MAX_HEADING, the following
	// conversion to a short int crashes.
	// if (h > SPRING_MAX_HEADING) h = SPRING_MAX_HEADING;
	// return (short int) h;
	int ih = (int) h;

	// if ih represents due-north the modulo operation
	// below would cause it to wrap around from -32768
	// to 0 (which means due-south), so add 1
	ih += (ih == -SPRING_MAX_HEADING);
	ih %= SPRING_MAX_HEADING;
	return (short int) ih;
}

// vec should be normalized
inline shortint2 GetHAndPFromVector(const float3 vec)
{
	shortint2 ret;

	// Prevents ret.y from going beyond SPRING_MAX_HEADING.
	// If h goes beyond SPRING_MAX_HEADING, the following
	// conversion to a short int crashes.
	// this change destroys the whole meaning with using short ints....
	int iy = (int) (math::asin(vec.y) * (SPRING_MAX_HEADING * math::INVPI));
	iy %= SPRING_MAX_HEADING;
	ret.y = (short int) iy;
	ret.x = GetHeadingFromVector(vec.x, vec.z);
	return ret;
}

// vec should be normalized
inline float2 GetHAndPFromVectorF(const float3 vec)
{
	float2 ret;
	ret.x = GetHeadingFromVectorF(vec.x, vec.z);
	ret.y = math::asin(vec.y);
	return ret;
}

inline float3 GetVectorFromHeading(const short int heading)
{
	constexpr int div = (SPRING_MAX_HEADING / NUM_HEADINGS) * 2;
	const     int idx = heading / div + NUM_HEADINGS / 2;

	const float2 vec = SpringMath::headingToVectorTable[idx];
	return float3(vec.x, 0.0f, vec.y);
}

inline float3 CalcBeizer(const float i, const float3 p1, const float3 p2, const float3 p3, const float3 p4)
{
	const float ni = 1.0f - i;
	const float  a =        ni * ni * ni;
	const float  b = 3.0f *  i * ni * ni;
	const float  c = 3.0f *  i *  i * ni;
	const float  d =         i  * i *  i;

	return float3((p1 * a) + (p2 * b) + (p3 * c) + (p4 * d));
}


inline int Round(const float f)
{
	return math::floor(f + 0.5f);
}


inline int2 IdxToCoord(unsigned x, unsigned array_width)
{
	int2 r;
	r.x = x % array_width;
	r.y = x / array_width;
	return r;
}


inline float ClampRad(float f)
{
	// handle a special case of f==-0.0f, it can be eliminated by adding 0.0f
	f += 0.0f;
	// fmod is not good here because it calculates the remainder, but we need the arithmetic modulus
	/*
	f  = math::fmod(f, math::TWOPI);
	f += (math::TWOPI * (f < 0.0f));
	*/
	f = f - math::TWOPI * math::floor(f / math::TWOPI);

	// there should be no negative zeros (-0.0f) or negatives in general
	assert(!std::signbit(f));
	return f;
}

inline void ClampRad(float* f) { *f = ClampRad(*f); }

inline float3 ClampRad(float3 v)
{
	v.x = ClampRad(v.x);
	v.y = ClampRad(v.y);
	v.z = ClampRad(v.z);
	return v;
}

inline float ClampRadPi(float f)
{
	// first wrap to [0, 2pi)
	f = f - math::TWOPI * math::floor(f / math::TWOPI);

	// now shift to [-pi, pi)
	if (f >= math::PI)
		f -= math::TWOPI;

	// Precaution: turn -0.0f into +0.0f
	f += 0.0f;

	// final invariant: f in [-pi, pi), no negative zero
	assert(f >= -math::PI && f < math::PI);
	return f;
}


inline float3 ClampRadPrincipal(float3 v)
{
	v.x = ClampRad(v.x);
	v.y = ClampRad(v.y);
	v.z = ClampRad(v.z);
	v.x -= (v.x > math::PI) * math::TWOPI;
	v.y -= (v.y > math::PI) * math::TWOPI;
	v.z -= (v.z > math::PI) * math::TWOPI;
	return v;
}

inline float GetRadAngleToward(float f1, float f2) {
	 return (f2-f1) +
			 (f2-f1 > math::PI ?
				  -math::TWOPI :
				  (f2-f1 <= -math::PI ? math::TWOPI : 0));
}

inline float3 GetRadAngleToward(float3 v1, float3 v2) {
    return float3{GetRadAngleToward(v1.x, v2.x), GetRadAngleToward(v1.y, v2.y), GetRadAngleToward(v1.z, v2.z)};
}

inline bool RadsAreEqual(const float f1, const float f2)
{
	return ClampRad(f1 - f2) == 0.0f;
}

inline float GetRadFromXY(const float dx, const float dy)
{
	if (dx != 0.0f) {
		const float a = math::atan(dy / dx);

		if (dx < 0.0f)
			return (a + math::PI);
		if (dy < 0.0f)
			return (a + math::TWOPI);

		return a;
	}

	return (math::HALFPI + (math::PI * (dy < 0.0f)));
}
