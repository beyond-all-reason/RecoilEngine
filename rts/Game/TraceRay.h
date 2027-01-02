/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef _TRACE_RAY_H
#define _TRACE_RAY_H

#include <vector>

class float3;
class CUnit;
class CFeature;
class CWeapon;
class CPlasmaRepulser;
class CSolidObject;
struct CollisionQuery;

namespace Collision {
	enum {
		NOENEMIES    = 1 << 0,
		NOFRIENDLIES = 1 << 1,
		NOFEATURES   = 1 << 2,
		NONEUTRALS   = 1 << 3,
		NOFIREBASES  = 1 << 4, // ignored by raytraces; not added to avoidFlags
		NONONTARGETS = 1 << 5, // ignored by raytraces; not added to avoidFlags
		NOGROUND     = 1 << 6,
		NOCLOAKED    = 1 << 7,
		NOUNITS      = NOENEMIES | NOFRIENDLIES | NONEUTRALS
	};
}

namespace TraceRay {
	struct SShieldDist {
		CPlasmaRepulser* rep;
		float dist;
	};

	/**
	 * @param firstHit if true, return at the first object found closer than
	 * traceLength rather than the closest one. Use it when only "is anything
	 * in the way" matters, since the returned distance and hit object are
	 * then not necessarily the closest. A hit on an object returns before the
	 * ground test, so pass Collision::NOGROUND with it.
	 */
	float TraceRay(
		const float3& pos,
		const float3& dir,
		float traceLength,
		int traceFlags,
		const CUnit* owner,
		CUnit*& hitUnit,
		CFeature*& hitFeature,
		CollisionQuery* hitColQuery = nullptr,
		bool firstHit = false
	);
	float TraceRay(
		const float3& pos,
		const float3& dir,
		float traceLength,
		int traceFlags,
		int allyTeam,
		const CUnit* owner,
		CUnit*& hitUnit,
		CFeature*& hitFeature,
		CollisionQuery* hitColQuery,
		bool firstHit = false
	);

	void TraceRayShields(
		const CWeapon* emitter,
		const float3& start,
		const float3& dir,
		float length,
		std::vector<SShieldDist>& hitShields
	);

	float GuiTraceRay(
		const float3& start,
		const float3& dir,
		const float length,
		const CUnit* exclude,
		const CUnit*& hitUnit,
		const CFeature*& hitFeature,
		bool useRadar,
		bool groundOnly = false,
		bool ignoreWater = true
	);

	/**
	 * @return true if there is an object (allied/neutral unit, feature)
	 * within the firing cone of \<owner\> (that might be hit)
	 */
	bool TestCone(
		const float3& from,
		const float3& dir,
		float length,
		float spread,
		int allyteam,
		int traceFlags,
		CUnit* owner);

	/**
	 * @return true if there is an object (allied/neutral unit, feature)
	 *  within the firing trajectory of \<owner\> (that might be hit)
	 */
	bool TestTrajectoryCone(
		const float3& from,
		const float3& dir,
		float length,
		float linear,
		float quadratic,
		float spread,
		int allyteam,
		int traceFlags,
		CUnit* owner);
}

#endif // _TRACE_RAY_H
