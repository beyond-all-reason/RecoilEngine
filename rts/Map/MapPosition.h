/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include "System/float3.h"

// Leave room for footprint offsets and grid rounding before converting to int.
// Movement and build queries can legitimately extend beyond the map edges.
inline bool IsSafeMapPosition(const float3& pos)
{
	constexpr float limit = 1e6f;
	return pos.x > -limit && pos.x < limit &&
	       pos.z > -limit && pos.z < limit;
}
