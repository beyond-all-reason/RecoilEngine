/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "FeatureGhosts.h"

#include <algorithm>

#include "Feature.h"
#include "FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/ModInfo.h"
#include "Sim/Misc/TeamHandler.h"
#include "System/creg/DefTypes.h"

#include "System/Misc/TracyDefs.h"
#include "System/TimeProfiler.h"


CR_BIND(FeatureGhostSnapshot, )
CR_REG_METADATA(FeatureGhostSnapshot, (
	CR_MEMBER(def),
	CR_MEMBER(udef),
	CR_MEMBER(team),
	CR_MEMBER(allyteam),
	CR_MEMBER(buildFacing),
	CR_MEMBER(heading),
	CR_MEMBER(transform),
	CR_MEMBER(pos),
	CR_MEMBER(midPos),
	CR_MEMBER(aimPos),
	CR_MEMBER(frontdir),
	CR_MEMBER(rightdir),
	CR_MEMBER(updir),
	CR_MEMBER(radius),
	CR_MEMBER(height),
	CR_MEMBER(mass),
	CR_MEMBER(health),
	CR_MEMBER(maxHealth),
	CR_MEMBER(resurrectProgress),
	CR_MEMBER(reclaimLeft),
	CR_MEMBER(reclaimTime),
	CR_MEMBER(resources),
	CR_MEMBER(defResources),
	CR_MEMBER(isReclaimable),
	CR_MEMBER(noSelect)
))

CR_BIND(FeatureGhostRecord, )
CR_REG_METADATA(FeatureGhostRecord, (
	CR_MEMBER(featureID),
	CR_MEMBER(allyTeam),
	CR_MEMBER(frame),
	CR_MEMBER(state),
	CR_MEMBER(dead),
	CR_MEMBER(snap)
))

CR_BIND(CFeatureGhosts, )
CR_REG_METADATA(CFeatureGhosts, (
	CR_MEMBER(enabled),
	CR_MEMBER(deadGhostsVersion),
	CR_MEMBER(records),
	CR_IGNORED(recordIndex),
	CR_IGNORED(numRecords),
	CR_IGNORED(numDeadGhosts),
	CR_IGNORED(numDeadGhostsTotal),
	CR_POSTLOAD(PostLoad)
))


void FeatureGhostSnapshot::Fill(const CFeature* f)
{
	def = f->def;
	udef = f->udef;

	team = f->team;
	allyteam = f->allyteam;
	buildFacing = f->buildFacing;
	heading = f->heading;

	transform = f->GetTransformMatrixRef(true);
	pos = f->pos;
	midPos = f->midPos;
	aimPos = f->aimPos;
	frontdir = f->frontdir;
	rightdir = f->rightdir;
	updir = f->updir;

	radius = f->radius;
	height = f->height;
	mass = f->mass;

	health = f->health;
	maxHealth = f->maxHealth;
	resurrectProgress = f->resurrectProgress;
	reclaimLeft = f->reclaimLeft;
	reclaimTime = f->reclaimTime;

	resources = f->resources;
	defResources = f->defResources;

	isReclaimable = f->isReclaimable;
	noSelect = f->noSelect;
}


void CFeatureGhosts::Init()
{
	RECOIL_DETAILED_TRACY_ZONE;
	Kill();

	const bool gaiaVisibilityMode =
		(modInfo.featureVisibility == CModInfo::FEATURELOS_GAIAONLY) ||
		(modInfo.featureVisibility == CModInfo::FEATURELOS_GAIAALLIED);

	// ghosts only replace the "Gaia features are always visible" rule, which needs a Gaia team
	enabled = modInfo.featureGhosts && gaiaVisibilityMode && (teamHandler.GaiaAllyTeamID() >= 0);

	if (!enabled)
		return;

	RebuildIndex();
}

void CFeatureGhosts::Kill()
{
	enabled = false;
	deadGhostsVersion = 0;

	records.clear();
	recordIndex.clear();
	numRecords.clear();
	numDeadGhosts.clear();
	numDeadGhostsTotal = 0;
}

void CFeatureGhosts::PostLoad()
{
	RebuildIndex();
}

void CFeatureGhosts::RebuildIndex()
{
	recordIndex.clear();
	numRecords.clear();
	numDeadGhosts.clear();
	numDeadGhostsTotal = 0;

	if (!enabled)
		return;

	numRecords.resize(MAX_FEATURES, 0);
	numDeadGhosts.resize(teamHandler.ActiveAllyTeams(), 0);
	recordIndex.reserve(1024);

	for (size_t i = 0; i < records.size(); i++) {
		const FeatureGhostRecord& r = records[i];

		recordIndex[Key(r.featureID, r.allyTeam)] = static_cast<uint32_t>(i);
		numRecords[r.featureID] += 1;
		numDeadGhosts[r.allyTeam] += r.IsDeadGhost();
		numDeadGhostsTotal += r.IsDeadGhost();
	}
}


bool CFeatureGhosts::TracksAllyTeam(int allyTeam) const
{
	return (allyTeam != teamHandler.GaiaAllyTeamID());
}

bool CFeatureGhosts::Tracks(const CFeature* f) const
{
	if (!enabled)
		return false;
	// features that exist when the game starts are known to every allyteam
	if (gs->frameNum <= 0)
		return false;
	if (f->alwaysVisible)
		return false;

	return (f->allyteam == teamHandler.GaiaAllyTeamID());
}


const FeatureGhostRecord* CFeatureGhosts::GetRecord(int featureID, int allyTeam) const
{
	if (!HasRecords(featureID))
		return nullptr;

	const auto it = recordIndex.find(Key(featureID, allyTeam));

	if (it == recordIndex.end())
		return nullptr;

	return &records[it->second];
}

FeatureGhostRecord* CFeatureGhosts::FindRecord(int featureID, int allyTeam)
{
	return const_cast<FeatureGhostRecord*>(GetRecord(featureID, allyTeam));
}

FeatureGhostRecord& CFeatureGhosts::AddRecord(const CFeature* f, int allyTeam, uint8_t state)
{
	assert(GetRecord(f->id, allyTeam) == nullptr);

	recordIndex[Key(f->id, allyTeam)] = static_cast<uint32_t>(records.size());
	numRecords[f->id] += 1;

	FeatureGhostRecord& r = records.emplace_back();
	r.featureID = f->id;
	r.allyTeam = allyTeam;
	r.frame = gs->frameNum;
	r.state = state;
	r.dead = false;

	if (state == FeatureGhostRecord::STALE)
		r.snap.Fill(f);

	return r;
}

void CFeatureGhosts::RemoveRecord(size_t idx)
{
	assert(idx < records.size());

	const FeatureGhostRecord& r = records[idx];

	recordIndex.erase(Key(r.featureID, r.allyTeam));
	numRecords[r.featureID] -= 1;

	if (r.IsDeadGhost()) {
		numDeadGhosts[r.allyTeam] -= 1;
		numDeadGhostsTotal -= 1;
		deadGhostsVersion += 1;
	}

	// swap-remove; the order of <records> only depends on synced events
	if (idx != records.size() - 1) {
		records[idx] = std::move(records.back());
		recordIndex[Key(records[idx].featureID, records[idx].allyTeam)] = static_cast<uint32_t>(idx);
	}

	records.pop_back();
}

void CFeatureGhosts::MarkDead(FeatureGhostRecord& r)
{
	assert(r.IsStale() && !r.dead);

	r.dead = true;
	r.frame = gs->frameNum;

	numDeadGhosts[r.allyTeam] += 1;
	numDeadGhostsTotal += 1;
	deadGhostsVersion += 1;
}


void CFeatureGhosts::FeatureCreated(const CFeature* f)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!Tracks(f))
		return;

	for (int allyTeam = 0, n = teamHandler.ActiveAllyTeams(); allyTeam < n; ++allyTeam) {
		if (!TracksAllyTeam(allyTeam))
			continue;
		if (losHandler->InLos(f->pos, allyTeam))
			continue;
		if (GetRecord(f->id, allyTeam) != nullptr)
			continue;

		AddRecord(f, allyTeam, FeatureGhostRecord::UNSEEN);
	}
}

void CFeatureGhosts::FeatureChanging(const CFeature* f)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!Tracks(f))
		return;

	for (int allyTeam = 0, n = teamHandler.ActiveAllyTeams(); allyTeam < n; ++allyTeam) {
		if (!TracksAllyTeam(allyTeam))
			continue;
		// an allyteam that sees the change keeps seeing the live feature
		if (losHandler->InLos(f->pos, allyTeam))
			continue;
		// an existing record (unseen or an older snapshot) stays as it is
		if (GetRecord(f->id, allyTeam) != nullptr)
			continue;

		AddRecord(f, allyTeam, FeatureGhostRecord::STALE);
	}
}

void CFeatureGhosts::FeatureDestroyed(const CFeature* f)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!enabled)
		return;

	const bool tracked = Tracks(f);

	if (!tracked && !HasRecords(f->id))
		return;

	for (int allyTeam = 0, n = teamHandler.ActiveAllyTeams(); allyTeam < n; ++allyTeam) {
		if (!TracksAllyTeam(allyTeam))
			continue;

		if (FeatureGhostRecord* r = FindRecord(f->id, allyTeam); r != nullptr) {
			if (r->IsUnseen()) {
				// never seen, so nothing to remember
				RemoveRecord(r - records.data());
			} else if (!r->dead) {
				MarkDead(*r);
			}
			continue;
		}

		if (!tracked)
			continue;
		if (losHandler->InLos(f->pos, allyTeam))
			continue;

		// no record: this allyteam's view equals the feature as it is now
		MarkDead(AddRecord(f, allyTeam, FeatureGhostRecord::STALE));
	}
}

void CFeatureGhosts::FeatureTeamChanging(const CFeature* f, int newAllyTeam)
{
	if (!enabled)
		return;

	const int gaiaAllyTeam = teamHandler.GaiaAllyTeamID();

	// leaving Gaia: the Gaia view forgets the feature; it keeps its ID, so it
	// cannot leave a dead ghost behind, and the normal (non-Gaia) rules apply
	if (f->allyteam == gaiaAllyTeam && newAllyTeam != gaiaAllyTeam)
		DropFeatureID(f->id);
}

void CFeatureGhosts::FeatureTeamChanged(const CFeature* f, int oldAllyTeam)
{
	if (!enabled)
		return;

	const int gaiaAllyTeam = teamHandler.GaiaAllyTeamID();

	// joining Gaia: to the Gaia view this is a new feature
	if (oldAllyTeam != gaiaAllyTeam && f->allyteam == gaiaAllyTeam)
		FeatureCreated(f);
}


void CFeatureGhosts::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!enabled || records.empty())
		return;

	SCOPED_TIMER("Sim::Features::Ghosts");

	// when the swapped-in last record lands at <i>, it is checked next
	for (size_t i = 0; i < records.size(); ) {
		const FeatureGhostRecord& r = records[i];
		bool drop = false;

		if (r.IsDeadGhost()) {
			// a dead ghost is gone once its spot is seen
			drop = losHandler->InLos(r.snap.pos, r.allyTeam);
		} else {
			// alive: back to the live view once the feature is seen
			const CFeature* f = featureHandler.GetFeature(r.featureID);

			drop = (f == nullptr || f->alwaysVisible || losHandler->InLos(f->pos, r.allyTeam));
		}

		if (drop) {
			RemoveRecord(i);
			continue;
		}

		++i;
	}
}


void CFeatureGhosts::GetDeadGhostIDsByAge(std::vector<int>& ids) const
{
	static std::vector<std::pair<int, int>> frameIDs;
	frameIDs.clear();

	for (const FeatureGhostRecord& r: records) {
		if (!r.IsDeadGhost())
			continue;

		frameIDs.emplace_back(r.frame, r.featureID);
	}

	// oldest first, then lowest ID; one entry per ID (its oldest record)
	std::sort(frameIDs.begin(), frameIDs.end());

	static std::vector<bool> listed;
	listed.assign(MAX_FEATURES, false);

	ids.clear();
	ids.reserve(frameIDs.size());

	for (const auto& [frame, featureID]: frameIDs) {
		if (listed[featureID])
			continue;
		// defensive: never hand out the ID of a live feature
		if (featureHandler.GetFeature(featureID) != nullptr)
			continue;

		listed[featureID] = true;
		ids.push_back(featureID);
	}
}

void CFeatureGhosts::DropFeatureID(int featureID)
{
	if (!HasRecords(featureID))
		return;

	for (int allyTeam = 0, n = teamHandler.ActiveAllyTeams(); allyTeam < n; ++allyTeam) {
		const FeatureGhostRecord* r = GetRecord(featureID, allyTeam);

		if (r == nullptr)
			continue;

		RemoveRecord(r - records.data());
	}

	assert(!HasRecords(featureID));
}
