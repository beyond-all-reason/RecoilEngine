/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "TrajectoryTable.h"
#include <algorithm>
#include "System/SpringMath.h"

// heights above the straight line from the origin to the target, as fractions of the dist2D value
static void GetChordHeights(const std::vector<float3>& path, float dist2D, float heightDiff, float* heights)
{
	constexpr uint32_t numSamples = TrajectoryTable::NUM_SAMPLES;
	size_t j = 1;

	for (uint32_t i = 1; i < numSamples; i++) {
		const float x = dist2D * i / numSamples;

		while (j < (path.size() - 1) && path[j].x < x)
			j++;

		const float3& p0 = path[j - 1];
		const float3& p1 = path[j];
		const float t = (p1.x > p0.x)? std::clamp((x - p0.x) / (p1.x - p0.x), 0.0f, 1.0f): 1.0f;

		heights[i - 1] = (mix(p0.y, p1.y, t) - heightDiff * i / numSamples) / dist2D;
	}
}

void TrajectoryTable::Build(float range_, const TrajectoryFunc& getTrajectory)
{
	range = range_;
	heights.clear();
	heights.reserve(DIST_FRACS.size() * SLOPES.size() * NUM_HEIGHTS);

	std::vector<float3> path;

	for (const float distFrac: DIST_FRACS) {
		for (const float slope: SLOPES) {
			const float dist2D = range * distFrac;
			const float heightDiff = dist2D * slope;

			path.clear();
			path.emplace_back();

			getTrajectory(dist2D, heightDiff, path);
			path.emplace_back(dist2D, heightDiff, 0.0f);

			heights.resize(heights.size() + NUM_HEIGHTS);
			GetChordHeights(path, dist2D, heightDiff, &heights[heights.size() - NUM_HEIGHTS]);
		}
	}
}

void TrajectoryTable::TraceToSample(const std::vector<float3>& path, float dist2D, float heightDiff, float* dist, float* height)
{
	std::array<float, NUM_HEIGHTS> chordHeights;
	GetChordHeights(path, dist2D, heightDiff, chordHeights.data());

	for (uint32_t i = 1; i < NUM_SAMPLES; i++) {
		dist[i] = dist2D * i / NUM_SAMPLES;
		height[i] = heightDiff * i / NUM_SAMPLES + dist2D * chordHeights[i - 1];
	}
}

bool TrajectoryTable::Contains(float dist2D, float heightDiff) const
{
	const float distFrac = dist2D / range;
	const float slope = heightDiff / dist2D;

	return (distFrac >= DIST_FRACS.front() && distFrac <= DIST_FRACS.back() && slope >= SLOPES.front() && slope <= SLOPES.back());
}

void TrajectoryTable::Sample(float dist2D, float heightDiff, float* dist, float* height) const
{
	// fractional cell position along each evenly spaced axis: whole part picks the cell, remainder blends across it
	const float distCell = (std::clamp(dist2D / range, DIST_FRACS.front(), DIST_FRACS.back()) - DIST_FRACS.front()) / (DIST_FRACS[1] - DIST_FRACS[0]);
	const float slopeCell = (std::clamp(heightDiff / dist2D, SLOPES.front(), SLOPES.back()) - SLOPES.front()) / (SLOPES[1] - SLOPES[0]);

	const size_t di = std::min(static_cast<size_t>(distCell), DIST_FRACS.size() - 2);
	const size_t si = std::min(static_cast<size_t>(slopeCell), SLOPES.size() - 2);
	const float df = distCell - di;
	const float sf = slopeCell - si;

	const float* h00 = &heights[((di + 0) * SLOPES.size() + (si + 0)) * NUM_HEIGHTS];
	const float* h01 = &heights[((di + 0) * SLOPES.size() + (si + 1)) * NUM_HEIGHTS];
	const float* h10 = &heights[((di + 1) * SLOPES.size() + (si + 0)) * NUM_HEIGHTS];
	const float* h11 = &heights[((di + 1) * SLOPES.size() + (si + 1)) * NUM_HEIGHTS];

	for (uint32_t i = 1; i < NUM_SAMPLES; i++) {
		const uint32_t k = i - 1;
		const float h = mix(mix(h00[k], h01[k], sf), mix(h10[k], h11[k], sf), df);

		dist[i] = dist2D * i / NUM_SAMPLES;
		height[i] = heightDiff * i / NUM_SAMPLES + dist2D * h;
	}
}
