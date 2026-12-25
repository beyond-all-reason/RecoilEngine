#include "FeatureDrawerData.h"

#include <algorithm>
#include <array>
#include <iterator>


#include "System/Config/ConfigHandler.h"
#include "System/StringHash.h"
#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GlobalUnsynced.h"
#include "Map/Ground.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureGhosts.h"
#include "Sim/Features/FeatureHandler.h"
#include "System/SpringMath.h"
#include "Rendering/LuaObjectDrawer.h"
#include "Rendering/ShadowHandler.h"
#include "Rendering/Common/ModelDrawerHelpers.h"

#include "System/Misc/TracyDefs.h"
#include "System/TimeProfiler.h"

CONFIG(float, FeatureDrawDistance)
.defaultValue(6000.0f)
.minimumValue(0.0f)
.description("Maximum distance at which features will be drawn.");

CONFIG(float, FeatureFadeDistance)
.defaultValue(4500.0f)
.minimumValue(0.0f)
.description("Distance at which features will begin to fade from view.");


void CFeatureDrawerData::RenderFeaturePreCreated(const CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (feature->def->drawType != DRAWTYPE_MODEL)
		return;

	UpdateObject(feature, true);
}

//TODO remove
void CFeatureDrawerData::RenderFeatureCreated(const CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(
		feature->def->drawType != DRAWTYPE_MODEL ||
		std::find(unsortedObjects.begin(), unsortedObjects.end(), feature) != unsortedObjects.end()
	);
}

void CFeatureDrawerData::RenderFeatureDestroyed(const CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// featureGhosts: a dead ghost takes this feature's place and ID for the local allyteam (the
	// store marks it dead before this event). Its draw object is made here if need be, and gets
	// the uniforms Lua set for the feature, which has no event to set them again.
	if (feature->def->drawType == DRAWTYPE_MODEL && !gu->spectatingFullView) {
		const FeatureGhostRecord* r = featureHandler.GetGhosts().GetRecord(feature->id, gu->myAllyTeam);

		if (r != nullptr && r->IsDeadGhost()) {
			const CFeatureGhostObject* g = GetGhost(feature->id);

			// not an older ghost object of a reused ID, which the next update drops
			if (g != nullptr && g->def == r->snap.def && g->pos == r->snap.pos && g->transformAlloc.Valid()) {
				std::array<float, ModelUniformData::MAX_MODEL_UD_UNIFORMS> userDefined;

				const ModelUniformData& src = modelUniformsStorage.GetObjUniformsArray(static_cast<const CWorldObject*>(feature));
				std::copy(std::begin(src.userDefined), std::end(src.userDefined), userDefined.begin());

				ModelUniformData& dst = modelUniformsStorage.GetObjUniformsArray(static_cast<const CWorldObject*>(g));
				std::copy(userDefined.begin(), userDefined.end(), std::begin(dst.userDefined));
			}
		}
	}

	DelObject(feature, feature->def->drawType == DRAWTYPE_MODEL);
	LuaObjectDrawer::SetObjectLOD(const_cast<CFeature*>(feature), LUAOBJ_FEATURE, 0);
}

CFeatureDrawerData::CFeatureDrawerData(bool& mtModelDrawer_)
	: CFeatureDrawerDataBase("[CFeatureDrawerData]", 313373, mtModelDrawer_)
{
	RECOIL_DETAILED_TRACY_ZONE;
	eventHandler.AddClient(this); //cannot be done in CModelRenderDataConcept, because object is not fully constructed
	configHandler->NotifyOnChange(this, { "FeatureDrawDistance", "FeatureFadeDistance" });

	featureDrawDistance = configHandler->GetFloat("FeatureDrawDistance");
	featureFadeDistance = std::min(configHandler->GetFloat("FeatureFadeDistance"), featureDrawDistance);
}

CFeatureDrawerData::~CFeatureDrawerData()
{
	RECOIL_DETAILED_TRACY_ZONE;
	ClearGhosts();
	configHandler->RemoveObserver(this);
}

void CFeatureDrawerData::ConfigNotify(const std::string& key, const std::string& value)
{
	RECOIL_DETAILED_TRACY_ZONE;
	switch (hashStringLower(key.c_str())) {
	case hashStringLower("FeatureDrawDistance"): {
		featureDrawDistance = std::strtof(value.c_str(), nullptr);
	} break;
	case hashStringLower("FeatureFadeDistance"): {
		featureFadeDistance = std::strtof(value.c_str(), nullptr);
	} break;
	default: {} break;
	}

	featureDrawDistance = std::max(0.0f, featureDrawDistance);
	featureFadeDistance = std::max(0.0f, featureFadeDistance);
	featureFadeDistance = std::min(featureFadeDistance, featureDrawDistance);

	LOG_L(L_INFO, "[FeatureDrawer::%s] {draw,fade}distance set to {%f,%f}", __func__, featureDrawDistance, featureFadeDistance);
}

void CFeatureDrawerData::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	UpdateGhosts();

	if (mtModelDrawer) {
		for_mt_chunk(0, unsortedObjects.size(), [this](const int k) {
			CFeature* f = unsortedObjects[k];
			UpdateDrawPos(f);
			UpdateCommon(f);
		}, CModelDrawerDataConcept::MT_CHUNK_OR_MIN_CHUNK_SIZE_UPDT);
	}
	else {
		for (CFeature* f : unsortedObjects) {
			UpdateDrawPos(f);
			UpdateCommon(f);
		}
	}
}

bool CFeatureDrawerData::IsAlpha(const CFeature* co) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	return (co->drawAlpha < 1.0f);
}

void CFeatureDrawerData::UpdateObjectDrawFlags(CSolidObject* o) const
{
	RECOIL_DETAILED_TRACY_ZONE;

	CFeature* f = static_cast<CFeature*>(o);

	SetDrawFlags(f, gu->spectatingFullView || f->IsInLosForAllyTeam(gu->myAllyTeam));

	if (f->alwaysUpdateMat || (f->drawFlag > DrawFlags::SO_NODRAW_FLAG && f->drawFlag < DrawFlags::SO_DRICON_FLAG)) {
		f->UpdateTransform(f->drawPos, false);
	}
}

// shared by live features and dead feature ghosts, so both get the same passes and fading
template<typename T>
void CFeatureDrawerData::SetDrawFlags(T* f, bool visible) const
{
	f->ResetDrawFlag();

	for (uint32_t camType = CCamera::CAMTYPE_PLAYER; camType < CCamera::CAMTYPE_ENVMAP; ++camType) {
		if (camType == CCamera::CAMTYPE_UWREFL && !IWater::GetWater()->CanDrawReflectionPass())
			continue;

		if (camType == CCamera::CAMTYPE_SHADOW && ((shadowHandler.shadowGenBits & CShadowHandler::SHADOWGEN_BIT_MODEL) == 0))
			continue;

		const CCamera* cam = CCameraHandler::GetCamera(camType);

		if (f->noDraw)
			continue;

		if (f->IsInVoid())
			continue;

		if (!visible)
			continue;

		if (!cam->InView(f->drawMidPos, f->GetDrawRadius()))
			continue;

		switch (camType)
			{
			case CCamera::CAMTYPE_PLAYER: {
				const float camDist = (f->drawPos - cam->GetPos()).Length();

				// special case for non-fading features
				if (!f->alphaFade) {
					f->SetDrawFlag(DrawFlags::SO_OPAQUE_FLAG);
					f->drawAlpha = 1.0f;
					continue;
				}

				// too far, don't draw at all
				if (camDist > featureDrawDistance) {
					f->drawAlpha = 0.0f;
					continue;
				}

				// close enough to draw solid
				if (camDist < featureFadeDistance) {
					f->drawAlpha = 1.0f;
					f->SetDrawFlag(DrawFlags::SO_OPAQUE_FLAG);
					if (f->IsInWater())
						f->AddDrawFlag(DrawFlags::SO_REFRAC_FLAG);

					continue;
				}

				// fading is disabled, just don't draw
				if (featureDrawDistance == featureFadeDistance) {
					f->drawAlpha = 0.0f;
					continue;
				}

				f->drawAlpha = std::max(0.0f, 1.0f - (camDist - featureFadeDistance) / (featureDrawDistance - featureFadeDistance));
				f->SetDrawFlag(DrawFlags::SO_ALPHAF_FLAG);
				if (f->IsInWater())
					f->AddDrawFlag(DrawFlags::SO_REFRAC_FLAG);
			} break;

			case CCamera::CAMTYPE_UWREFL: {
				if (f->drawAlpha <= 0.0f)
					continue;

				if (!f->HasDrawFlag(DrawFlags::SO_OPAQUE_FLAG) && !f->HasDrawFlag(DrawFlags::SO_ALPHAF_FLAG))
					continue;

				if (CModelDrawerHelper::ObjectVisibleReflection(f->drawMidPos, cam->GetPos(), f->GetDrawRadius()))
					f->AddDrawFlag(DrawFlags::SO_REFLEC_FLAG);
			} break;

			case CCamera::CAMTYPE_SHADOW: {
				if (f->drawAlpha <= 0.0f)
					continue;

				if unlikely(f->drawAlpha < 1.0f)
					f->AddDrawFlag(DrawFlags::SO_SHTRAN_FLAG);
				else
					f->AddDrawFlag(DrawFlags::SO_SHOPAQ_FLAG);
			} break;

			default: { assert(false); } break;
		}
	}
}

void CFeatureDrawerData::UpdateDrawPos(CFeature* f)
{
	RECOIL_DETAILED_TRACY_ZONE;
	f->drawPos    = f->GetDrawPos(globalRendering->timeOffset);
	f->drawMidPos = f->GetMdlDrawMidPos();
}

/******************************************************************************/
// featureGhosts: dead feature ghosts of the local allyteam

CFeatureGhostObject::CFeatureGhostObject(const FeatureGhostRecord& r)
{
	const FeatureGhostSnapshot& s = r.snap;

	id = r.featureID;
	def = s.def;
	model = s.def->LoadModel();

	team = s.team;
	paletteIndex = static_cast<uint16_t>(s.team);
	heading = s.heading;
	health = s.health;
	maxHealth = s.maxHealth;
	noSelect = s.noSelect;

	transform = s.transform;
	midPos = s.midPos;
	relMidPos = transform.InvertAffine().Mul(s.midPos);

	SetPosition(s.pos);
	SetVelocityAndSpeed(ZeroVector);
	SetRadiusAndHeight(s.radius, s.height);
	preFrameTra = Transform::FromMatrix(transform);

	inWater = (s.pos.y <= CGround::GetWaterLevel(s.pos.x, s.pos.z));

	// the same selection volume a live feature of this def gets
	const int xsize = ((s.buildFacing & 1) == 0)? s.def->xsize: s.def->zsize;
	const int zsize = ((s.buildFacing & 1) == 1)? s.def->xsize: s.def->zsize;

	selectionVolume = s.def->selectionVolume;
	selectionVolume.InitDefault(float4(s.radius, s.height, xsize * SQUARE_SIZE, zsize * SQUARE_SIZE));

	drawPos = s.pos;
	drawMidPos = s.midPos;

	if (model == nullptr)
		return;

	localModel.SetModel(model);
	SetDrawRadius(localModel.GetDrawRadius());
	drawMidPos = transform.Mul(localModel.GetRelMidPos());

	// same layout as a live feature: {prev, curr} world transform, then {prev, curr} per piece
	transformAlloc = ScopedTransformMemAlloc((model->numPieces + 1u) * 2);

	if (!transformAlloc.Valid())
		return;

	const Transform worldTra = Transform::FromMatrix(transform);

	transformAlloc.UpdateForced(0, worldTra);
	transformAlloc.UpdateForced(1, worldTra);

	for (size_t i = 0; i < localModel.pieces.size(); ++i) {
		const LocalModelPiece& lmp = localModel.pieces[i];
		const Transform& pieceTra = lmp.GetModelSpaceTransform();

		if (!lmp.GetScriptVisible()) {
			transformAlloc.UpdateForced(2 * (1 + i) + 0, Transform::Zero());
			transformAlloc.UpdateForced(2 * (1 + i) + 1, Transform::Zero());
			continue;
		}

		transformAlloc.UpdateForced(2 * (1 + i) + 0, pieceTra);
		transformAlloc.UpdateForced(2 * (1 + i) + 1, pieceTra);
	}

	modelUniformsStorage.AddObject(this);
}

CFeatureGhostObject::~CFeatureGhostObject()
{
	modelUniformsStorage.DelObject(this);
}


CFeatureGhostObject* CFeatureDrawerData::GetGhost(int featureID)
{
	if (const auto it = ghostsByID.find(featureID); it != ghostsByID.end())
		return it->second.get();

	// a dead ghost made after the last update (or loaded from a save) that Lua already
	// sees as a valid feature: make its draw object now, the next update lists it
	const int allyTeam = gu->spectatingFullView? -1: gu->myAllyTeam;
	const CFeatureGhosts& store = featureHandler.GetGhosts();

	if (!store.IsEnabled() || allyTeam < 0)
		return nullptr;

	const FeatureGhostRecord* r = store.GetRecord(featureID, allyTeam);

	if (r == nullptr || !r->IsDeadGhost())
		return nullptr;
	if (r->snap.def == nullptr || r->snap.def->drawType != DRAWTYPE_MODEL)
		return nullptr;

	auto& g = ghostsByID[featureID];
	g = std::make_unique<CFeatureGhostObject>(*r);
	ghostsValid = false;

	return g.get();
}

void CFeatureDrawerData::ClearGhosts()
{
	ghosts.clear();

	for (auto& v: ghostsByModelType) {
		v.clear();
	}

	ghostsByID.clear();
	ghostsValid = false;
}

void CFeatureDrawerData::UpdateGhosts()
{
	RECOIL_DETAILED_TRACY_ZONE;
	const CFeatureGhosts& store = featureHandler.GetGhosts();
	const int allyTeam = gu->spectatingFullView? -1: gu->myAllyTeam;

	removedGhosts.clear();

	// full view shows the live features
	if (!store.IsEnabled() || allyTeam < 0) {
		if (ghostsByID.empty())
			return;

		for (const auto& [featureID, g]: ghostsByID) {
			removedGhosts.emplace_back(featureID, g->def->id);
		}

		ClearGhosts();
		return;
	}

	SCOPED_TIMER("Update::FeatureGhosts");

	if (!ghostsValid || allyTeam != ghostsAllyTeam || store.GetDeadGhostsVersion() != ghostsVersion) {
		// drop ghosts the allyteam no longer has
		for (auto it = ghostsByID.begin(); it != ghostsByID.end(); ) {
			const FeatureGhostRecord* r = store.GetRecord(it->first, allyTeam);

			if (r != nullptr && r->IsDeadGhost() && r->snap.def == it->second->def && r->snap.pos == it->second->pos) {
				++it;
				continue;
			}

			removedGhosts.emplace_back(it->first, it->second->def->id);
			it = ghostsByID.erase(it);
		}

		// add new ones
		if (store.GetNumDeadGhosts(allyTeam) > 0) {
			for (const FeatureGhostRecord& r: store.GetRecords()) {
				if (r.allyTeam != allyTeam || !r.IsDeadGhost())
					continue;
				if (ghostsByID.find(r.featureID) != ghostsByID.end())
					continue;
				if (r.snap.def == nullptr || r.snap.def->drawType != DRAWTYPE_MODEL)
					continue;

				ghostsByID.emplace(r.featureID, std::make_unique<CFeatureGhostObject>(r));
			}
		}

		ghosts.clear();

		for (auto& v: ghostsByModelType) {
			v.clear();
		}

		for (const auto& [featureID, g]: ghostsByID) {
			if (g->model == nullptr || !g->transformAlloc.Valid())
				continue;

			ghosts.push_back(g.get());
			ghostsByModelType[g->model->type].push_back(g.get());
		}

		std::sort(removedGhosts.begin(), removedGhosts.end());

		// stable draw and Lua list order
		const auto byID = [](const CFeatureGhostObject* a, const CFeatureGhostObject* b) { return (a->id < b->id); };

		std::sort(ghosts.begin(), ghosts.end(), byID);

		for (auto& v: ghostsByModelType) {
			std::sort(v.begin(), v.end(), byID);
		}

		ghostsAllyTeam = allyTeam;
		ghostsVersion = store.GetDeadGhostsVersion();
		ghostsValid = true;
	}

	// like live features: draw flags and uniforms, in parallel when the drawer is
	if (mtModelDrawer) {
		for_mt_chunk(0, ghosts.size(), [this](const int k) {
			UpdateGhost(ghosts[k]);
		}, CModelDrawerDataConcept::MT_CHUNK_OR_MIN_CHUNK_SIZE_UPDT);
	}
	else {
		for (CFeatureGhostObject* g: ghosts) {
			UpdateGhost(g);
		}
	}
}

void CFeatureDrawerData::UpdateGhost(CFeatureGhostObject* g) const
{
	g->previousDrawFlag = g->drawFlag;
	SetDrawFlags(g, true);

	auto& uni = modelUniformsStorage.GetObjUniformsArray(g);
	uni.drawFlag = g->drawFlag;
	uni.id = g->id;
	uni.teamID = g->team;
	uni.drawPos = float4{ g->drawPos, g->heading * math::PI / SPRING_MAX_HEADING };
	uni.speed = float4{ ZeroVector, 0.0f };
	uni.maxHealth = g->maxHealth;
	uni.health = g->health;
}
