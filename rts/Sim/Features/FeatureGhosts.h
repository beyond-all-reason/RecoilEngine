/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef _FEATURE_GHOSTS_H
#define _FEATURE_GHOSTS_H

#include <cstdint>
#include <vector>

#include "Sim/Misc/Resource.h"
#include "System/float3.h"
#include "System/Matrix44f.h"
#include "System/UnorderedMap.hpp"
#include "System/creg/creg_cond.h"

class CFeature;
struct FeatureDef;
struct UnitDef;

/**
 * What an allyteam last saw of a feature.
 * Filled only from synced state.
 */
struct FeatureGhostSnapshot {
	CR_DECLARE_STRUCT(FeatureGhostSnapshot)

	void Fill(const CFeature* f);

	const FeatureDef* def = nullptr;
	const UnitDef* udef = nullptr;

	int team = 0;
	int allyteam = 0;
	int buildFacing = 0;
	short heading = 0;

	CMatrix44f transform; // synced transform
	float3 pos;
	float3 midPos;
	float3 aimPos;
	float3 frontdir;
	float3 rightdir;
	float3 updir;

	float radius = 0.0f;
	float height = 0.0f;
	float mass = 0.0f;

	float health = 0.0f;
	float maxHealth = 0.0f;
	float resurrectProgress = 0.0f;
	float reclaimLeft = 1.0f;
	float reclaimTime = 0.0f;

	SResourcePack resources;
	SResourcePack defResources;

	bool isReclaimable = true;
	bool noSelect = false;
};

/**
 * One allyteam's view of one feature, kept only where it differs from the live feature.
 * No record means the allyteam sees the live feature.
 */
struct FeatureGhostRecord {
	CR_DECLARE_STRUCT(FeatureGhostRecord)

	enum State : uint8_t {
		UNSEEN = 0, // feature exists, the allyteam has never seen it
		STALE  = 1, // the allyteam sees the snapshot; dead if the feature was destroyed while not seen
	};

	bool IsUnseen() const { return (state == UNSEEN); }
	bool IsStale() const { return (state == STALE); }
	bool IsDeadGhost() const { return (state == STALE && dead); }

	int featureID = -1;
	int allyTeam = -1;
	int frame = 0; // when the record was made, or when the feature died for dead ghosts

	uint8_t state = UNSEEN;
	bool dead = false;

	FeatureGhostSnapshot snap;
};


/**
 * Per-allyteam "last seen" state of Gaia features (modrule featureLOS.featureGhosts).
 *
 * Synced: every client keeps the records of every allyteam. They are built only from
 * synced state (LOS maps, synced transforms) and are kept in a vector that is only
 * changed by synced events, so iteration order is the same everywhere.
 */
class CFeatureGhosts
{
	CR_DECLARE_STRUCT(CFeatureGhosts)

public:
	void Init();
	void Kill();

	bool IsEnabled() const { return enabled; }

	// synced event hooks; no-ops when disabled
	void FeatureCreated(const CFeature* f);
	void FeatureChanging(const CFeature* f);
	void FeatureDestroyed(const CFeature* f);
	void FeatureTeamChanging(const CFeature* f, int newAllyTeam);
	void FeatureTeamChanged(const CFeature* f, int oldAllyTeam);

	// after LOS update, once per sim frame
	void Update();

	// the cheap test used on hot paths
	bool HasRecords(int featureID) const {
		return (static_cast<uint32_t>(featureID) < numRecords.size() && numRecords[featureID] != 0);
	}
	const FeatureGhostRecord* GetRecord(int featureID, int allyTeam) const;

	// feature IDs of dead ghosts must not be reused
	bool HoldsFeatureID(int featureID) const { return HasRecords(featureID); }
	// IDs held only by dead ghosts, oldest death frame first, then lowest ID
	void GetDeadGhostIDsByAge(std::vector<int>& ids) const;
	// drops every record of a dead feature ID
	void DropFeatureID(int featureID);

	bool HasDeadGhosts() const { return (numDeadGhostsTotal != 0); }
	int GetNumDeadGhosts(int allyTeam) const {
		return (static_cast<uint32_t>(allyTeam) < numDeadGhosts.size()) ? numDeadGhosts[allyTeam] : 0;
	}
	const std::vector<FeatureGhostRecord>& GetRecords() const { return records; }

	// changes whenever a dead ghost is added or removed (lets unsynced code skip rebuilds)
	uint32_t GetDeadGhostsVersion() const { return deadGhostsVersion; }

private:
	void PostLoad();
	void RebuildIndex();

	bool Tracks(const CFeature* f) const;
	bool TracksAllyTeam(int allyTeam) const;

	static uint32_t Key(int featureID, int allyTeam) { return (static_cast<uint32_t>(featureID) << 8) | static_cast<uint32_t>(allyTeam); }

	FeatureGhostRecord* FindRecord(int featureID, int allyTeam);
	FeatureGhostRecord& AddRecord(const CFeature* f, int allyTeam, uint8_t state);
	void RemoveRecord(size_t idx);
	void MarkDead(FeatureGhostRecord& r);

private:
	bool enabled = false;
	uint32_t deadGhostsVersion = 0;

	std::vector<FeatureGhostRecord> records;

	// derived from records, rebuilt after loading
	spring::unordered_map<uint32_t, uint32_t> recordIndex; // Key(featureID, allyTeam) -> index into records
	std::vector<uint16_t> numRecords; // per featureID
	std::vector<int> numDeadGhosts; // per allyteam
	int numDeadGhostsTotal = 0;
};

#endif // _FEATURE_GHOSTS_H
