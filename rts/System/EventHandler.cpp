/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "System/EventHandler.h"

#include "Game/GameHelper.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Lua/LuaCallInCheck.h"
#include "Lua/LuaOpenGL.h"  // FIXME -- should be moved

#include "System/Config/ConfigHandler.h"
#include "System/Platform/Threading.h"
#include "System/GlobalConfig.h"

#include "System/Misc/TracyDefs.h"

CEventHandler eventHandler;


/******************************************************************************/
/******************************************************************************/

void CEventHandler::SetupEvent(const std::string& eName, EventClientList* list, int props)
{
	assert(std::find_if(eventMap.cbegin(), eventMap.cend(), [&](const EventPair& p) { return (p.first == eName); }) == eventMap.cend());
	eventMap.push_back({eName, EventInfo(eName, list, props)});
}

/******************************************************************************/
/******************************************************************************/

CEventHandler::CEventHandler()
{
	ResetState();
}

void CEventHandler::ResetState()
{
	mouseOwner = nullptr;
	attackTargetChanges.clear();
	deliveredTargetChanges = 0;

	eventMap.clear();
	eventMap.reserve(64);
	handles.clear();
	handles.reserve(16);

	SetupEvents();
}

void CEventHandler::SetupEvents()
{
	#define SETUP_EVENT(name, props) SetupEvent(#name, &list ## name, props);
	#define SETUP_UNMANAGED_EVENT(name, props) SetupEvent(#name, NULL, props);
		#include "Events.def"
	#undef SETUP_UNMANAGED_EVENT
	#undef SETUP_EVENT

	// sort by name
	std::stable_sort(eventMap.begin(), eventMap.end(), [](const EventPair& a, const EventPair& b) { return (a.first < b.first); });
}


/******************************************************************************/
/******************************************************************************/

void CEventHandler::AddClient(CEventClient* ec)
{
	ListInsert(handles, ec);

	for (const auto& element: eventMap) {
		const EventInfo& ei = element.second;

		if (!ei.HasPropBit(MANAGED_BIT))
			continue;

		if (!ec->WantsEvent(element.first))
			continue;

		InsertEvent(ec, element.first);
	}
}

void CEventHandler::RemoveClient(CEventClient* ec)
{
	if (mouseOwner == ec)
		mouseOwner = nullptr;

	ListRemove(handles, ec);

	for (const auto& element: eventMap) {
		const EventInfo& ei = element.second;

		if (!ei.HasPropBit(MANAGED_BIT))
			continue;

		RemoveEvent(ec, element.first);
	}
}


/******************************************************************************/
/******************************************************************************/

void CEventHandler::GetEventList(std::vector<std::string>& list) const
{
	list.clear();

	for (const auto& element: eventMap) {
		list.push_back(element.first);
	}
}


bool CEventHandler::IsKnown(const std::string& eName) const
{
	// std::binary_search does not return an iterator
	const auto comp = [](const EventPair& a, const EventPair& b) { return (a.first < b.first); };
	const auto iter = std::lower_bound(eventMap.begin(), eventMap.end(), EventPair{eName, {}}, comp);
	return (iter != eventMap.end() && iter->first == eName);
}


bool CEventHandler::IsManaged(const std::string& eName) const
{
	const auto comp = [](const EventPair& a, const EventPair& b) { return (a.first < b.first); };
	const auto iter = std::lower_bound(eventMap.begin(), eventMap.end(), EventPair{eName, {}}, comp);
	return (iter != eventMap.end() && iter->second.HasPropBit(MANAGED_BIT) && iter->first == eName);
}


bool CEventHandler::IsUnsynced(const std::string& eName) const
{
	const auto comp = [](const EventPair& a, const EventPair& b) { return (a.first < b.first); };
	const auto iter = std::lower_bound(eventMap.begin(), eventMap.end(), EventPair{eName, {}}, comp);
	return (iter != eventMap.end() && iter->second.HasPropBit(UNSYNCED_BIT) && iter->first == eName);
}


bool CEventHandler::IsController(const std::string& eName) const
{
	const auto comp = [](const EventPair& a, const EventPair& b) { return (a.first < b.first); };
	const auto iter = std::lower_bound(eventMap.begin(), eventMap.end(), EventPair{eName, {}}, comp);
	return (iter != eventMap.end() && iter->second.HasPropBit(CONTROL_BIT) && iter->first == eName);
}


/******************************************************************************/

bool CEventHandler::InsertEvent(CEventClient* ec, const std::string& ciName)
{
	const auto comp = [](const EventPair& a, const EventPair& b) { return (a.first < b.first); };
	const auto iter = std::lower_bound(eventMap.begin(), eventMap.end(), EventPair{ciName, {}}, comp);

	if ((iter == eventMap.end()) || (iter->second.GetList() == nullptr) || (iter->first != ciName))
		return false;

	if (ec->GetSynced() && iter->second.HasPropBit(UNSYNCED_BIT))
		return false;

	ListInsert(*iter->second.GetList(), ec);
	return true;
}


bool CEventHandler::RemoveEvent(CEventClient* ec, const std::string& ciName)
{
	const auto comp = [](const EventPair& a, const EventPair& b) { return (a.first < b.first); };
	const auto iter = std::lower_bound(eventMap.begin(), eventMap.end(), EventPair{ciName, {}}, comp);

	if ((iter == eventMap.end()) || (iter->second.GetList() == nullptr) || (iter->first != ciName))
		return false;

	ListRemove(*(iter->second.GetList()), ec);
	return true;
}


/******************************************************************************/

void CEventHandler::ListInsert(EventClientList& ecList, CEventClient* ec)
{
	for (auto it = ecList.begin(); it != ecList.end(); ++it) {
		const CEventClient* ecIt = *it;

		if (ec == ecIt)
			return; // already in the list

		if (ec->GetOrder() < ecIt->GetOrder()) {
			ecList.insert(it, ec);
			return;
		}
		// should not happen
		if ((ec->GetOrder() == ecIt->GetOrder()) && (ec->GetName() < ecIt->GetName())) {
			ecList.insert(it, ec);
			return;
		}
	}

	ecList.push_back(ec);
}

void CEventHandler::ListRemove(EventClientList& ecList, CEventClient* ec)
{
	const auto ecIt = std::find(ecList.begin(), ecList.end(), ec);

	// erase does not accept end()
	if (ecIt == ecList.end())
		return;

	ecList.erase(ecIt);
}


/******************************************************************************/
/******************************************************************************/

template<typename T, typename F, typename... A> bool ControlIterateDefTrue(T& list, const F& func, A&&... args) {
	bool result = true;

	for (size_t i = 0; i < list.size(); ) {
		CEventClient* ec = list[i];

		result &= (ec->*func)(std::forward<A>(args)...);

		// the call-in may remove itself from the list
		i += (i < list.size() && ec == list[i]);
	}

	return result;
}

template<typename T, typename F, typename... A> bool ControlIterateDefFalse(T& list, const F& func, A&&... args) {
	bool result = false;

	for (size_t i = 0; i < list.size(); ) {
		CEventClient* ec = list[i];

		result |= (ec->*func)(std::forward<A>(args)...);

		// the call-in may remove itself from the list
		i += (i < list.size() && ec == list[i]);
	}

	return result;
}



bool CEventHandler::CommandFallback(const CUnit* unit, const Command& cmd)
{
	ZoneScoped;
	return ControlIterateDefTrue(listCommandFallback, &CEventClient::CommandFallback, unit, cmd);
}


bool CEventHandler::AllowCommand(const CUnit* unit, const Command& cmd, int playerNum, bool fromSynced, bool fromLua)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowCommand, &CEventClient::AllowCommand, unit, cmd, playerNum, fromSynced, fromLua);
}


std::pair <bool, bool> CEventHandler::AllowUnitCreation(const UnitDef* unitDef, const CUnit* builder, const BuildInfo* buildInfo)
{
	ZoneScoped;

	bool allow = true;
	bool drop = true;

	for (size_t i = 0; i < listAllowUnitCreation.size(); ) {
		const auto ec = listAllowUnitCreation[i];
		const auto [a, d] = ec->AllowUnitCreation(unitDef, builder, buildInfo);
		allow &= a;
		drop  &= d;

		// the call-in may remove itself from the list
		i += (i < listAllowUnitCreation.size() && ec == listAllowUnitCreation[i]);
	}

	return {allow, drop};
}

bool CEventHandler::AllowUnitTransfer(const CUnit* unit, int newTeam, bool capture)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowUnitTransfer, &CEventClient::AllowUnitTransfer, unit, newTeam, capture);
}

bool CEventHandler::AllowUnitBuildStep(const CUnit* builder, const CUnit* unit, float part)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowUnitBuildStep, &CEventClient::AllowUnitBuildStep, builder, unit, part);
}

bool CEventHandler::AllowUnitCaptureStep(const CUnit* builder, const CUnit* unit, float part)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowUnitCaptureStep, &CEventClient::AllowUnitCaptureStep, builder, unit, part);
}

bool CEventHandler::AllowUnitTransport(const CUnit* transporter, const CUnit* transportee)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowUnitTransport, &CEventClient::AllowUnitTransport, transporter, transportee);
}

bool CEventHandler::AllowUnitTransportLoad(const CUnit* transporter, const CUnit* transportee, const float3& loadPos, bool allowed)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowUnitTransportLoad, &CEventClient::AllowUnitTransportLoad, transporter, transportee, loadPos, allowed);
}

bool CEventHandler::AllowUnitTransportUnload(const CUnit* transporter, const CUnit* transportee, const float3& unloadPos, bool allowed)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowUnitTransportUnload, &CEventClient::AllowUnitTransportUnload, transporter, transportee, unloadPos, allowed);
}

bool CEventHandler::AllowUnitCloak(const CUnit* unit, const CUnit* enemy)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowUnitCloak, &CEventClient::AllowUnitCloak, unit, enemy);
}

bool CEventHandler::AllowUnitDecloak(const CUnit* unit, const CSolidObject* object, const CWeapon* weapon)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowUnitDecloak, &CEventClient::AllowUnitDecloak, unit, object, weapon);
}

bool CEventHandler::AllowUnitKamikaze(const CUnit* unit, const CUnit* target, bool allowed)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowUnitKamikaze, &CEventClient::AllowUnitKamikaze, unit, target, allowed);
}


bool CEventHandler::AllowFeatureCreation(const FeatureDef* featureDef, int allyTeamID, const float3& pos)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowFeatureCreation, &CEventClient::AllowFeatureCreation, featureDef, allyTeamID, pos);
}


bool CEventHandler::AllowFeatureBuildStep(const CUnit* builder, const CFeature* feature, float part)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowFeatureBuildStep, &CEventClient::AllowFeatureBuildStep, builder, feature, part);
}


bool CEventHandler::AllowResourceLevel(int teamID, const std::string& type, float level)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowResourceLevel, &CEventClient::AllowResourceLevel, teamID, type, level);
}


bool CEventHandler::AllowResourceTransfer(int oldTeam, int newTeam, const char* type, float amount)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowResourceTransfer, &CEventClient::AllowResourceTransfer, oldTeam, newTeam, type, amount);
}


bool CEventHandler::AllowDirectUnitControl(int playerID, const CUnit* unit)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowDirectUnitControl, &CEventClient::AllowDirectUnitControl, playerID, unit);
}


bool CEventHandler::AllowBuilderHoldFire(const CUnit* unit, int action)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowBuilderHoldFire, &CEventClient::AllowBuilderHoldFire, unit, action);
}


bool CEventHandler::AllowStartPosition(int playerID, int teamID, unsigned char readyState, const float3& clampedPos, const float3& rawPickPos)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowStartPosition, &CEventClient::AllowStartPosition, playerID, teamID, readyState, clampedPos, rawPickPos);
}



bool CEventHandler::TerraformComplete(const CUnit* unit, const CUnit* build)
{
	ZoneScoped;
	return ControlIterateDefFalse(listTerraformComplete, &CEventClient::TerraformComplete, unit, build);
}


bool CEventHandler::MoveCtrlNotify(const CUnit* unit, int data)
{
	ZoneScoped;
	return ControlIterateDefFalse(listMoveCtrlNotify, &CEventClient::MoveCtrlNotify, unit, data);
}


int CEventHandler::AllowWeaponTargetCheck(unsigned int attackerID, unsigned int attackerWeaponNum, unsigned int attackerWeaponDefID)
{
	ZoneScoped;
	int result = -1;

	for (size_t i = 0; i < listAllowWeaponTargetCheck.size(); ) {
		CEventClient* ec = listAllowWeaponTargetCheck[i];

		result = std::max(result, ec->AllowWeaponTargetCheck(attackerID, attackerWeaponNum, attackerWeaponDefID));

		// the call-in may remove itself from the list
		i += (i < listAllowWeaponTargetCheck.size() && ec == listAllowWeaponTargetCheck[i]);
	}

	return result;
}


bool CEventHandler::AllowWeaponTarget(
	unsigned int attackerID,
	unsigned int targetID,
	unsigned int attackerWeaponNum,
	unsigned int attackerWeaponDefID,
	float* targetPriority
) {
	ZoneScoped;
	return ControlIterateDefTrue(listAllowWeaponTarget, &CEventClient::AllowWeaponTarget, attackerID, targetID, attackerWeaponNum, attackerWeaponDefID, targetPriority);
}

bool CEventHandler::AllowWeaponInterceptTarget(const CUnit* interceptorUnit, const CWeapon* interceptorWeapon, const CProjectile* interceptorTarget)
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowWeaponInterceptTarget, &CEventClient::AllowWeaponInterceptTarget, interceptorUnit, interceptorWeapon, interceptorTarget);
}


bool CEventHandler::UnitPreDamaged(
	const CUnit* unit,
	const CUnit* attacker,
	float damage,
	int weaponDefID,
	int projectileID,
	bool paralyzer,
	float* newDamage,
	float* impulseMult
) {
	ZoneScoped;
	return ControlIterateDefFalse(listUnitPreDamaged, &CEventClient::UnitPreDamaged, unit, attacker, damage, weaponDefID, projectileID, paralyzer, newDamage, impulseMult);
}


bool CEventHandler::FeaturePreDamaged(
	const CFeature* feature,
	const CUnit* attacker,
	float damage,
	int weaponDefID,
	int projectileID,
	float* newDamage,
	float* impulseMult
) {
	ZoneScoped;
	return ControlIterateDefFalse(listFeaturePreDamaged, &CEventClient::FeaturePreDamaged, feature, attacker, damage, weaponDefID, projectileID, newDamage, impulseMult);
}


bool CEventHandler::ShieldPreDamaged(
	const CProjectile* projectile,
	const CWeapon* shieldEmitter,
	const CUnit* shieldCarrier,
	bool bounceProjectile,
	const CWeapon* beamEmitter,
	const CUnit* beamCarrier,
	const float3& startPos,
	const float3& hitPos
) {
	ZoneScoped;
	return ControlIterateDefFalse(listShieldPreDamaged, &CEventClient::ShieldPreDamaged, projectile, shieldEmitter, shieldCarrier, bounceProjectile, beamEmitter, beamCarrier, startPos, hitPos);
}


bool CEventHandler::SyncedActionFallback(const std::string& line, int playerID)
{
	ZoneScoped;
	for (size_t i = 0; i < listSyncedActionFallback.size(); ) {
		CEventClient* ec = listSyncedActionFallback[i];

		if (ec->SyncedActionFallback(line, playerID))
			return true;

		// the call-in may remove itself from the list
		i += (i < listSyncedActionFallback.size() && ec == listSyncedActionFallback[i]);
	}

	return false;
}


/******************************************************************************/
/******************************************************************************/

template<typename T, typename F, typename... A> void IterateEventClientList(T& list, const F& func, A&&... args) {
	for (size_t i = 0; i < list.size(); ) {
		CEventClient* ec = list[i];

		(ec->*func)(std::forward<A>(args)...);

		// the call-in may remove itself from the list
		i += (i < list.size() && ec == list[i]);
	}
}

// not usable: "pasting "::" and "Save" does not give a valid preprocessing token"
// #define ITERATE_EVENTCLIENTLIST(func, ...) IterateEventClientList(list ## func, &CEventClient:: ## func, __VA_ARGS__)
#define ITERATE_EVENTCLIENTLIST_NA(func) IterateEventClientList(list ## func, &CEventClient::func)
#define ITERATE_EVENTCLIENTLIST(func, ...) IterateEventClientList(list ## func, &CEventClient::func, __VA_ARGS__)


void CEventHandler::Save(zipFile archive)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(Save, archive);
}

void CEventHandler::Load(IArchive* archive)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(Load, archive);
}


void CEventHandler::GamePreload()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(GamePreload);
}

void CEventHandler::GameStart()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(GameStart);
}

void CEventHandler::GameLoaded()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(GameLoaded);
}

void CEventHandler::GameOver(const std::vector<unsigned char>& winningAllyTeams)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(GameOver, winningAllyTeams);
}

void CEventHandler::GamePaused(int playerID, bool paused)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(GamePaused, playerID, paused);
}

void CEventHandler::GameFrame(int gameFrame)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(GameFrame, gameFrame);
}

void CEventHandler::GameFramePost(int gameFrame)
{
	ZoneScoped;
	DispatchUnitAttackTargetChanges();
	ITERATE_EVENTCLIENTLIST(GameFramePost, gameFrame);
}

void CEventHandler::QueueUnitAttackTargetChange(const CUnit& unit, const SWeaponTarget& oldTarget, const SWeaponTarget& newTarget, bool neutralized)
{
	if (listUnitAttackTargetChanged.empty() || oldTarget == newTarget)
		return;

	const auto snapshot = [](const SWeaponTarget& target) -> UnitAttackTarget {
		int id = -1;
		if (target.type == Target_Unit) {
			// Death dependants can drop their target from the CObject destructor,
			// when the derived CUnit and its ID are no longer readable.
			const CObject* object = target.unit;
			id = object->detached ? CSolidObject::GetDeletingRefID() : target.unit->id;
		}
		return {target.type, target.groundPos, id, target.isUserTarget, target.isManualFire};
	};

	attackTargetChanges.push_back({unit.id, unit.unitDef->id, unit.team, unit.entityReference, snapshot(oldTarget), snapshot(newTarget),
		neutralized ? oldTarget.unit->entityReference : entt::null});
}

void CEventHandler::DispatchUnitAttackTargetChanges()
{
	// A listener may change targets again. Bound this dispatch to the changes
	// already queued. Nested SetNeutral must finish its own cleanup before it
	// returns to Lua, and may therefore consume the rest of our batch.
	const auto end = deliveredTargetChanges + attackTargetChanges.size();
	while (deliveredTargetChanges < end) {
		++deliveredTargetChanges;
		const auto change = attackTargetChanges.front();
		attackTargetChanges.pop_front();
		const bool neutralized = (change.neutralizedTarget != entt::null);
		const auto canDeliver = [&]() {
			const CUnit* source = unitHandler.GetUnit(change.unitID);
			if (source == nullptr || source->entityReference != change.unitEntity)
				return false;
			if (!neutralized)
				return true;
			const CUnit* target = unitHandler.GetUnit(change.oldTarget.unitID);
			return target != nullptr && target->entityReference == change.neutralizedTarget;
		};

		std::vector<int> removedTags;
		for (size_t i = 0; i < listUnitAttackTargetChanged.size(); ) {
			if (!canDeliver())
				break;

			CEventClient* ec = listUnitAttackTargetChanged[i];
			if (ec->GetSynced() && ec->GetFullRead()) {
				const auto tags = ec->UnitAttackTargetChanged(change.unitID, change.unitDefID, change.unitTeam, change.oldTarget, change.newTarget, neutralized);
				removedTags.insert(removedTags.end(), tags.begin(), tags.end());
			}
			i += (i < listUnitAttackTargetChanged.size() && ec == listUnitAttackTargetChanged[i]);
		}
		if (neutralized && !removedTags.empty() && canDeliver())
			unitHandler.GetUnit(change.unitID)->commandAI->RemoveCommandsByTag(removedTags);
	}
}

void CEventHandler::GameProgress(int gameFrame)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(GameProgress, gameFrame);
}

void CEventHandler::GameID(const unsigned char* gameID, unsigned int numBytes)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(GameID, gameID, numBytes);
}


void CEventHandler::TeamDied(int teamID)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(TeamDied, teamID);
}

bool CEventHandler::ResourceExcess(const std::map <int, SResourcePack> &excess)
{
	ZoneScoped;
	return ControlIterateDefFalse(listResourceExcess, &CEventClient::ResourceExcess, excess);
}

void CEventHandler::TeamChanged(int teamID)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(TeamChanged, teamID);
}


void CEventHandler::PlayerChanged(int playerID)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(PlayerChanged, playerID);
}

void CEventHandler::PlayerAdded(int playerID)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(PlayerAdded, playerID);
}

void CEventHandler::PlayerRemoved(int playerID, int reason)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(PlayerRemoved, playerID, reason);
}


/******************************************************************************/
/******************************************************************************/

void CEventHandler::UnitHarvestStorageFull(const CUnit* unit)
{
	ZoneScoped;
	const int unitAllyTeam = unit->allyteam;
	const int count = listUnitHarvestStorageFull.size();
	for (int i = 0; i < count; i++) {
		CEventClient* ec = listUnitHarvestStorageFull[i];
		if (ec->CanReadAllyTeam(unitAllyTeam)) {
			ec->UnitHarvestStorageFull(unit);
		}
	}
}

/******************************************************************************/
/******************************************************************************/

void CEventHandler::CollectGarbage(bool forced)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(CollectGarbage, forced);
}

void CEventHandler::DbgTimingInfo(DbgTimingInfoType type, const spring_time start, const spring_time end)
{
	ITERATE_EVENTCLIENTLIST(DbgTimingInfo, type, start, end);
}

void CEventHandler::Pong(uint8_t pingTag, const spring_time pktSendTime, const spring_time pktRecvTime)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(Pong, pingTag, pktSendTime, pktRecvTime);
}


void CEventHandler::Update()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(Update);
}

// chained: each client sees the values the previous one left
void CEventHandler::UpdateTimeOffset(float& timeOffset, float drawSimRatio, float& presentedUpdateSecs)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(UpdateTimeOffset, timeOffset, drawSimRatio, presentedUpdateSecs);
}

void CEventHandler::NanoParticleUpdate(const std::vector<NanoParticles::Event>& events)
{
	ZoneScopedN("NanoParticles::LuaUpdate");
	ITERATE_EVENTCLIENTLIST(NanoParticleUpdate, events);
}



void CEventHandler::SunChanged()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(SunChanged);
}

void CEventHandler::ViewResize()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(ViewResize);
}


#define DRAW_CALLIN(name)                                                   \
	void CEventHandler:: Draw ## name ()                                    \
	{                                                                       \
		ZoneScoped;                                                         \
		if (listDraw ## name.empty())                                       \
			return;                                                         \
                                                                            \
		LuaOpenGL::EnableDraw ## name ();                                   \
		listDraw ## name [0]->Draw ## name ();                              \
                                                                            \
		for (size_t i = 1; i < listDraw ## name.size(); ) {                 \
			LuaOpenGL::ResetDraw ## name ();                                \
			CEventClient* ec = listDraw ## name [i];                        \
			ec-> Draw ## name ();                                           \
                                                                            \
			if (i < listDraw ## name.size() && ec == listDraw ## name [i])  \
				++i;                                                        \
		}                                                                   \
                                                                            \
		LuaOpenGL::DisableDraw ## name ();                                  \
  }


DRAW_CALLIN(Genesis)
DRAW_CALLIN(World)
DRAW_CALLIN(WorldPreUnit)
DRAW_CALLIN(PreDecals)
DRAW_CALLIN(WaterPost)
DRAW_CALLIN(WorldShadow)
DRAW_CALLIN(ShadowPassTransparent)
DRAW_CALLIN(WorldReflection)
DRAW_CALLIN(WorldRefraction)
DRAW_CALLIN(GroundPreForward)
DRAW_CALLIN(GroundPostForward)
DRAW_CALLIN(GroundPreDeferred)
DRAW_CALLIN(GroundDeferred)
DRAW_CALLIN(GroundPostDeferred)
DRAW_CALLIN(UnitsPostDeferred)
DRAW_CALLIN(FeaturesPostDeferred)
DRAW_CALLIN(ScreenEffects)
DRAW_CALLIN(ScreenPost)
DRAW_CALLIN(Screen)
DRAW_CALLIN(InMiniMap)
DRAW_CALLIN(InMiniMapBackground)


#define DRAW_ENTITY_CALLIN(name, args, args2)                                 \
	bool CEventHandler:: Draw ## name args                                    \
	{                                                                         \
		ZoneScoped;                                                           \
		bool skipEngineDrawing = false;                                       \
                                                                              \
		for (size_t i = 0; i < listDraw ## name.size(); ) {                   \
			CEventClient* ec = listDraw ## name [i];                          \
			skipEngineDrawing |= ec-> Draw ## name args2 ;                    \
                                                                              \
			i += (i < listDraw ## name.size() && ec == listDraw ## name [i]); \
		}                                                                     \
                                                                              \
		return skipEngineDrawing;                                             \
  }


DRAW_ENTITY_CALLIN(Unit, (const CUnit* unit), (unit))
DRAW_ENTITY_CALLIN(Feature, (const CFeature* feature), (feature))
DRAW_ENTITY_CALLIN(Shield, (const CUnit* unit, const CWeapon* weapon), (unit, weapon))
DRAW_ENTITY_CALLIN(Projectile, (const CProjectile* projectile), (projectile))
DRAW_ENTITY_CALLIN(Material, (const LuaMaterial* material), (material))

bool CEventHandler::DrawSceneDisplay()
{
	ZoneScoped;
	if (listDrawSceneDisplay.empty())
		return false;

	// the first client that drew the window colour ends the call-in, a second would overwrite it
	bool drawn = false;
	LuaOpenGL::EnableDrawScreenEffects();
	for (size_t i = 0; i < listDrawSceneDisplay.size() && !drawn; ) {
		CEventClient* ec = listDrawSceneDisplay[i];
		drawn = ec->DrawSceneDisplay();

		i += (i < listDrawSceneDisplay.size() && ec == listDrawSceneDisplay[i]);
	}
	LuaOpenGL::DisableDrawScreenEffects();
	return drawn;
}

/******************************************************************************/
/******************************************************************************/

template<typename T, typename F, typename... A> bool ControlReverseIterateDefTrue(T& list, const F& func, A&&... args) {
	for (size_t i = 0; i < list.size(); i++) {
		CEventClient* ec = list[list.size() - 1 - i];

		if ((ec->*func)(std::forward<A>(args)...))
			return true;
	}

	return false;
}

template<typename T, typename F, typename... A> std::string ControlReverseIterateDefString(T& list, const F& func, A&&... args) {
	for (size_t i = 0; i < list.size(); i++) {
		CEventClient* ec = list[list.size() - 1 - i];

		std::string str = (ec->*func)(std::forward<A>(args)...);

		if (str.empty())
			continue;

		return str;
	}

	return {};
}

void CEventHandler::ActiveCommandChanged(const SCommandDescription* cmdDesc)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(ActiveCommandChanged, cmdDesc);
}

void CEventHandler::CameraRotationChanged(const float3& rot)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(CameraRotationChanged, rot);
}

void CEventHandler::CameraPositionChanged(const float3& pos)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(CameraPositionChanged, pos);
}

void CEventHandler::MiniMapRotationChanged(const float newRot, const float oldRot)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(MiniMapRotationChanged, newRot, oldRot);
}

void CEventHandler::MiniMapStateChanged(const bool isMinimized, const bool isMaximized, const bool isSlaved)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(MiniMapStateChanged, isMinimized, isMaximized, isSlaved);
}

void CEventHandler::MiniMapGeometryChanged(const int2 newPos, const int2 newDim, const int2 oldPos, const int2 oldDim)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(MiniMapGeometryChanged, newPos, newDim, oldPos, oldDim);
}

bool CEventHandler::CommandNotify(const Command& cmd)
{
	ZoneScoped;
	return ControlReverseIterateDefTrue(listCommandNotify, &CEventClient::CommandNotify, cmd);
}

bool CEventHandler::AllowQuit()
{
	ZoneScoped;
	return ControlIterateDefTrue(listAllowQuit, &CEventClient::AllowQuit);
}

void CEventHandler::KeyBindingsChanged()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(KeyBindingsChanged);
}

bool CEventHandler::KeyMapChanged()
{
	ZoneScoped;
	return ControlReverseIterateDefTrue(listKeyMapChanged, &CEventClient::KeyMapChanged);
}

bool CEventHandler::KeyPress(int keyCode, int scanCode, bool isRepeat)
{
	ZoneScoped;
	return ControlReverseIterateDefTrue(listKeyPress, &CEventClient::KeyPress, keyCode, scanCode, isRepeat);
}

bool CEventHandler::KeyRelease(int keyCode, int scanCode)
{
	ZoneScoped;
	return ControlReverseIterateDefTrue(listKeyRelease, &CEventClient::KeyRelease, keyCode, scanCode);
}


bool CEventHandler::TextInput(const std::string& utf8)
{
	ZoneScoped;
	return ControlReverseIterateDefTrue(listTextInput, &CEventClient::TextInput, utf8);
}

bool CEventHandler::TextEditing(const std::string& utf8, unsigned int start, unsigned int length)
{
	ZoneScoped;
	return ControlReverseIterateDefTrue(listTextEditing, &CEventClient::TextEditing, utf8, start, length);
}


bool CEventHandler::MousePress(int x, int y, int button)
{
	ZoneScoped;
	for (size_t i = 0; i < listMousePress.size(); i++) {
		CEventClient* ec = listMousePress[listMousePress.size() - 1 - i];

		if (ec->MousePress(x, y, button)) {
			if (mouseOwner == nullptr)
				mouseOwner = ec;

			return true;
		}
	}

	return false;
}

void CEventHandler::MouseRelease(int x, int y, int button)
{
	ZoneScoped;
	if (mouseOwner == nullptr)
		return;

	mouseOwner->MouseRelease(x, y, button);
	mouseOwner = nullptr;
}


bool CEventHandler::MouseMove(int x, int y, int dx, int dy, int button)
{
	ZoneScoped;
	if (mouseOwner == nullptr)
		return false;

	return mouseOwner->MouseMove(x, y, dx, dy, button);
}

bool CEventHandler::MouseWheel(bool up, float value)
{
	ZoneScoped;
	return ControlReverseIterateDefTrue(listMouseWheel, &CEventClient::MouseWheel, up, value);
}


bool CEventHandler::IsAbove(int x, int y)
{
	ZoneScoped;
	return ControlReverseIterateDefTrue(listIsAbove, &CEventClient::IsAbove, x, y);
}


std::string CEventHandler::GetTooltip(int x, int y)
{
	ZoneScoped;
	return ControlReverseIterateDefString(listGetTooltip, &CEventClient::GetTooltip, x, y);
}

std::string CEventHandler::WorldTooltip(const CUnit* unit, const CFeature* feature, const float3* groundPos)
{
	ZoneScoped;
	return ControlReverseIterateDefString(listWorldTooltip, &CEventClient::WorldTooltip, unit, feature, groundPos);
}

std::optional<BuildPosShape> CEventHandler::GetBuildShape(int unitDefID, int facing, const float3& startPos, const float3& endPos)
{
	ZoneScoped;
	for (size_t i = 0; i < listGetBuildShape.size(); i++) {
		CEventClient* ec = listGetBuildShape[listGetBuildShape.size() - 1 - i];

		if (const auto shape = ec->GetBuildShape(unitDefID, facing, startPos, endPos); shape.has_value())
			return shape;
	}

	return std::nullopt;
}


bool CEventHandler::AddConsoleLine(const std::string& msg, const std::string& section, int level)
{
	ZoneScoped;
	if (listAddConsoleLine.empty())
		return false;

	ITERATE_EVENTCLIENTLIST(AddConsoleLine, msg, section, level);
	return true;
}


void CEventHandler::LastMessagePosition(const float3& pos)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(LastMessagePosition, pos);
}


bool CEventHandler::GroupChanged(int groupID)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(GroupChanged, groupID);
	return false;
}



bool CEventHandler::GameSetup(
	const std::string& state,
	bool& ready,
	const std::vector< std::pair<int, std::string> >& playerStates
) {
	ZoneScoped;
	return ControlReverseIterateDefTrue(listGameSetup, &CEventClient::GameSetup, state, ready, playerStates);
}


void CEventHandler::DownloadQueued(int ID, const std::string& archiveName, const std::string& archiveType)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DownloadQueued, ID, archiveName, archiveType);
}

void CEventHandler::DownloadStarted(int ID)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DownloadStarted, ID);
}

void CEventHandler::DownloadFinished(int ID)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DownloadFinished, ID);
}

void CEventHandler::DownloadFailed(int ID, int errorID)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DownloadFailed, ID, errorID);
}

void CEventHandler::DownloadProgress(int ID, long downloaded, long total)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DownloadProgress, ID, downloaded, total);
}


bool CEventHandler::MapDrawCmd(
	int playerID,
	int type,
	const float3* pos0,
	const float3* pos1,
	const std::string* label
) {
	return ControlReverseIterateDefTrue(listMapDrawCmd, &CEventClient::MapDrawCmd, playerID, type, pos0, pos1, label);
}


/******************************************************************************/
/******************************************************************************/

void CEventHandler::MetalMapChanged(const int x, const int z)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(MetalMapChanged, x, z);
}

void CEventHandler::DrawWorldPreParticles(bool drawAboveWater, bool drawBelowWater, bool drawReflection, bool drawRefraction)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DrawWorldPreParticles, drawAboveWater, drawBelowWater, drawReflection, drawRefraction);
}

void CEventHandler::DrawOpaqueUnitsLua(bool deferredPass, bool drawReflection, bool drawRefraction)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DrawOpaqueUnitsLua, deferredPass, drawReflection, drawRefraction);
}

void CEventHandler::DrawOpaqueFeaturesLua(bool deferredPass, bool drawReflection, bool drawRefraction)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DrawOpaqueFeaturesLua, deferredPass, drawReflection, drawRefraction);
}

void CEventHandler::DrawAlphaUnitsLua(bool drawReflection, bool drawRefraction)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DrawAlphaUnitsLua, drawReflection, drawRefraction);
}

void CEventHandler::DrawAlphaFeaturesLua(bool drawReflection, bool drawRefraction)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DrawAlphaFeaturesLua, drawReflection, drawRefraction);
}

void CEventHandler::DrawShadowUnitsLua()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(DrawShadowUnitsLua);
}

void CEventHandler::DrawShadowFeaturesLua()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(DrawShadowFeaturesLua);
}

void CEventHandler::DrawBuildSquare(int unitDefID, int x, int z, int facing, const std::vector<uint8_t>& statuses)
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST(DrawBuildSquare, unitDefID, x, z, facing, statuses);
}

/******************************************************************************/
/******************************************************************************/

void CEventHandler::FontsChanged()
{
	ZoneScoped;
	ITERATE_EVENTCLIENTLIST_NA(FontsChanged);
}

/******************************************************************************/
