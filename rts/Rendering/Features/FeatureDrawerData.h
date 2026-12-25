#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "System/float3.h"
#include "System/Matrix44f.h"
#include "Rendering/Common/ModelDrawerData.h"
#include "Rendering/Models/LocalModel.hpp"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Objects/WorldObject.h"

class CFeature;
class CCamera;
struct FeatureDef;
struct FeatureGhostRecord;

/**
 * featureGhosts: a dead feature ghost as the local player sees it.
 * Unsynced; made from the synced record of the local allyteam and
 * drawn exactly like a live feature (same model, transform layout,
 * draw flags and passes).
 */
class CFeatureGhostObject : public CWorldObject {
public:
	CFeatureGhostObject(const FeatureGhostRecord& r);
	~CFeatureGhostObject() override;

	bool IsInWater() const { return inWater; }
	bool IsInVoid() const { return false; }

	const CMatrix44f& GetTransformMatrixRef() const { return transform; }
	size_t GetTransformOffset() const { return transformAlloc.GetOffset(false); }

public:
	const FeatureDef* def = nullptr;

	CMatrix44f transform;
	float3 midPos;
	float3 relMidPos;
	float3 drawPos;
	float3 drawMidPos;

	CollisionVolume selectionVolume;
	LocalModel localModel;
	ScopedTransformMemAlloc transformAlloc;

	int team = 0;
	uint16_t paletteIndex = 0;
	short heading = 0;

	float health = 0.0f;
	float maxHealth = 0.0f;
	float drawAlpha = 1.0f;

	uint8_t engineDrawMask = 0xFF;

	bool alphaFade = true;
	bool noDraw = false;
	bool noSelect = false;
	bool inWater = false;
};


class CFeatureDrawerData : public CFeatureDrawerDataBase {
public:
	// CEventClient interface
	bool WantsEvent(const std::string & eventName) override {
		return
			eventName == "RenderFeaturePreCreated" ||
			eventName == "RenderFeatureCreated"    ||
			eventName == "RenderFeatureDestroyed";
	}
	void RenderFeaturePreCreated(const CFeature* feature) override;
	void RenderFeatureCreated(const CFeature* feature) override;
	void RenderFeatureDestroyed(const CFeature* feature) override;
public:
	CFeatureDrawerData(bool& mtModelDrawer_);
	virtual ~CFeatureDrawerData();
public:
	void ConfigNotify(const std::string& key, const std::string& value);
public:
	void Update() override;
	bool IsAlpha(const CFeature* co) const override;

	// featureGhosts: the local player's dead feature ghosts (empty with full view)
	const std::vector<CFeatureGhostObject*>& GetGhosts() const { return ghosts; }
	const std::vector<CFeatureGhostObject*>& GetGhosts(int modelType) const { return ghostsByModelType[modelType]; }
	// makes the draw object of a dead ghost the last update has not picked up yet
	CFeatureGhostObject* GetGhost(int featureID);
	// {featureID, featureDefID} of ghosts removed by the last update
	const std::vector<std::pair<int, int>>& GetRemovedGhosts() const { return removedGhosts; }
	void ClearGhostsPreviousDrawFlags() { for (CFeatureGhostObject* g: ghosts) g->previousDrawFlag = 0; }
protected:
	void UpdateObjectDrawFlags(CSolidObject* o) const override;
private:
	static void UpdateDrawPos(CFeature* f);

	template<typename T> void SetDrawFlags(T* f, bool visible) const;

	void UpdateGhosts();
	void UpdateGhost(CFeatureGhostObject* g) const;
	void ClearGhosts();
public:
	float featureDrawDistance;
	float featureFadeDistance;
private:
	std::vector<CFeatureGhostObject*> ghosts;
	std::array<std::vector<CFeatureGhostObject*>, MODELTYPE_CNT> ghostsByModelType;
	std::unordered_map<int, std::unique_ptr<CFeatureGhostObject>> ghostsByID;
	std::vector<std::pair<int, int>> removedGhosts;

	int ghostsAllyTeam = -1;
	uint32_t ghostsVersion = 0;
	bool ghostsValid = false;
};
