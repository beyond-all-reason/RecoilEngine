/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

/* based on original los code in LosHandler.{cpp,h} and RadarHandler.{cpp,h} */

#ifndef LOS_MAP_H
#define LOS_MAP_H

#include <memory>
#include <vector>
#include "System/type2.h"
#include "System/SpringMath.h"


struct SLosInstance;


/// map containing counts of how many units have Line Of Sight (LOS) to each square
class CLosMap
{
public:
	using Cells = std::vector<unsigned short>;

	void Init(const int2 size_, const int2 mapDims, const float* ctrHeightMap_, const float* mipHeightMap_,
	          bool sendReadmapEvents_, const std::shared_ptr<const Cells>& zeroMap_)
	{
		size = size_;
		LOS2HEIGHT = mapDims / size;

		zeroMap = zeroMap_;
		if (zeroMap != nullptr) {
			// Release private storage left over from a previous game.
			Cells().swap(losmap);
		} else {
			losmap.clear();
			losmap.resize(size.x * size.y, 0);
		}

		ctrHeightMap = ctrHeightMap_;
		mipHeightMap = mipHeightMap_;

		sendReadmapEvents = sendReadmapEvents_;
	}

	void Kill() {}

public:
	/// circular area, for airLosMap, circular radar maps, jammer maps, ...
	void AddCircle(SLosInstance* instance, int amount);

	/// arbitrary area, for losMap, non-circular radar maps, ...
	void AddRaycast(SLosInstance* instance, int amount);

	/// arbitrary area, for losMap, non-circular radar maps, ...
	void PrepareRaycast(SLosInstance* instance) const;

public:
	int At(int2 p) const {
		if (zeroMap != nullptr)
			return 0;

		p.x = std::clamp(p.x, 0, size.x - 1);
		p.y = std::clamp(p.y, 0, size.y - 1);
		return losmap[p.y * size.x + p.x];
	}

	// FIXME temp fix for CBaseGroundDrawer and AI interface, which need raw data
	const Cells& GetLosMap() const { return (zeroMap != nullptr) ? *zeroMap : losmap; }
	const unsigned short& front() const { return GetLosMap().front(); }
private:
	// Keep other teamless slots untouched if this slot ever gains a sensor.
	void EnsureWritable() {
		if (zeroMap == nullptr)
			return;

		losmap.resize(zeroMap->size(), 0);
		zeroMap.reset();
	}

	void LosAdd(SLosInstance* instance) const;
	void UnsafeLosAdd(SLosInstance* instance) const;
	void SafeLosAdd(SLosInstance* instance) const;

	void AddSquaresToInstance(SLosInstance* li, const std::vector<char>& losRaySquares) const;

protected:
	int2 size;
	int2 LOS2HEIGHT;

	Cells losmap;
	std::shared_ptr<const Cells> zeroMap;

	const float* ctrHeightMap = nullptr;
	const float* mipHeightMap = nullptr;

	bool sendReadmapEvents = false;
};

#endif // LOS_MAP_H
