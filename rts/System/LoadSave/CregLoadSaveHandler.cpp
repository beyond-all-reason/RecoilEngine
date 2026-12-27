/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <fstream>
#include <memory>
#include <sstream>
#include <zlib.h>

#include "ExternalAI/SkirmishAIHandler.h"
#include "ExternalAI/EngineOutHandler.h"
#include "CregLoadSaveHandler.h"
#include "Map/ReadMap.h"
#include "Game/Game.h"
#include "Game/GameSetup.h"
#include "Game/Players/PlayerHandler.h"
#include "Game/GameVersion.h"
#include "Game/GlobalUnsynced.h"
#include "Game/WaitCommandsAI.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/UI/Groups/GroupHandler.h"
#include "Lua/LuaGaia.h"
#include "Lua/LuaRules.h"
#include "Net/GameServer.h"
#include "System/Sync/SyncChecker.h"
#include "Rendering/Textures/ColorMap.h"
#include "Rendering/Units/UnitDrawer.h"
#include "Rendering/Env/Decals/GroundDecalHandler.h"
#include "Sim/Ecs/Helper.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Misc/BuildingMaskMap.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/SmoothHeightMesh.h"
#include "Sim/Misc/InterceptHandler.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/CategoryHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Misc/Wind.h"
#include "Sim/Misc/YardmapStatusEffectsMap.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/MoveTypes/GroundMoveType.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Path/QTPFS/PathManager.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Scripts/CobEngine.h"
#include "Sim/Units/Scripts/UnitScriptEngine.h"
#include "Sim/Units/Scripts/NullUnitScript.h"
#include "Sim/Weapons/PlasmaRepulser.h"
#include "System/EventHandler.h"
#include "System/LoadLock.h"
#include "System/SafeUtil.h"
#include "System/Platform/errorhandler.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/GZFileHandler.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Threading/ThreadPool.h"
#include "System/creg/SerializeLuaState.h"
#include "System/creg/Serializer.h"
#include "System/Exceptions.h"
#include "System/Log/ILog.h"

#define MAX_STRING_SIZE (1 << 19) // 512kB excluding null-term


CCregLoadSaveHandler::CCregLoadSaveHandler()
{}

CCregLoadSaveHandler::~CCregLoadSaveHandler() = default;

#ifdef USING_CREG
class CGameStateCollector
{
	CR_DECLARE_STRUCT(CGameStateCollector)

public:
	CGameStateCollector() = default;

	void Serialize(creg::ISerializer* s);
};

CR_BIND(CGameStateCollector, )
CR_REG_METADATA(CGameStateCollector, (
	CR_SERIALIZER(Serialize)
))


void CGameStateCollector::Serialize(creg::ISerializer* s)
{
	s->SerializeObjectInstance(gs, gs->GetClass());
	s->SerializeObjectInstance(gu, gu->GetClass());
	s->SerializeObjectInstance(gameSetup, gameSetup->GetClass());
	s->SerializeObjectInstance(game, game->GetClass());
	s->SerializeObjectInstance(readMap, readMap->GetClass());
	s->SerializeObjectInstance(&quadField, quadField.GetClass());
	s->SerializeObjectInstance(&unitHandler, unitHandler.GetClass());
	s->SerializeObjectInstance(&globalUnitParams, globalUnitParams.GetClass());
	s->SerializeObjectInstance(cobEngine, cobEngine->GetClass());
	s->SerializeObjectInstance(unitScriptEngine, unitScriptEngine->GetClass());
	s->SerializeObjectInstance(&CNullUnitScript::value, CNullUnitScript::value.GetClass());
	s->SerializeObjectInstance(&featureHandler, featureHandler.GetClass());
	s->SerializeObjectInstance(losHandler, losHandler->GetClass());
	s->SerializeObjectInstance(&interceptHandler, interceptHandler.GetClass());
	s->SerializeObjectInstance(CCategoryHandler::Instance(), CCategoryHandler::Instance()->GetClass());
	s->SerializeObjectInstance(&groundBlockingObjectMap, groundBlockingObjectMap.GetClass());
	s->SerializeObjectInstance(&yardmapStatusEffectsMap, yardmapStatusEffectsMap.GetClass());
	s->SerializeObjectInstance(&buildingMaskMap, buildingMaskMap.GetClass());
	s->SerializeObjectInstance(&projectileHandler, projectileHandler.GetClass());
	CPlasmaRepulser::SerializeShieldSegmentCollectionPool(s);
	CColorMap::SerializeColorMaps(s);
	s->SerializeObjectInstance(&waitCommandsAI, waitCommandsAI.GetClass());
	s->SerializeObjectInstance(&envResHandler, envResHandler.GetClass());
	s->SerializeObjectInstance(&moveDefHandler, moveDefHandler.GetClass());
	s->SerializeObjectInstance(&teamHandler, teamHandler.GetClass());
	// player list state (active/ready/team/spectator/custom options) is built
	// client-side from GAMEDATA and the historical NETMSG_PLAYERNAME packets;
	// a midgame snapshot trims those packets, so carry the provider's player
	// roster alongside the team state
	s->SerializeObjectInstance(&playerHandler, playerHandler.GetClass());
	for (int a = 0; a < teamHandler.ActiveTeams(); a++) {
		s->SerializeObjectInstance(&uiGroupHandlers[a], uiGroupHandlers[a].GetClass());
	}
	s->SerializeObjectInstance(&commandDescriptionCache, commandDescriptionCache.GetClass());
	CSkirmishAIHandler::SerializeSkirmishAIHandler(s);
	s->SerializeObjectInstance(eoh, eoh->GetClass());
	std::unique_ptr<creg::IType> mapType = creg::DeduceType<decltype(CSplitLuaHandle::gameParams)>::Get();
	mapType->Serialize(s, &CSplitLuaHandle::gameParams);

	s->SerializeObjectInstance(CUnitDrawer::modelDrawerData->GetSavedData(), CUnitDrawer::modelDrawerData->GetSavedData()->GetClass());
	s->SerializeObjectInstance(groundDecals, groundDecals->GetClass());
}


class CLuaStateCollector
{
	CR_DECLARE_STRUCT(CLuaStateCollector)

public:
	CLuaStateCollector() = default;
	void Read(const CSplitLuaHandle* handle);
	void Write(CSplitLuaHandle* handle);

	bool valid;
	lua_State* L = nullptr;
	lua_State* L_GC = nullptr;
	std::vector<bool> watchUnitDefs;        // callin masks for Unit*Collision, UnitMoveFailed
	std::vector<bool> watchFeatureDefs;     // callin masks for UnitFeatureCollision
	std::vector<bool> watchProjectileDefs;  // callin masks for Projectile*
	std::vector<bool> watchExplosionDefs;   // callin masks for Explosion
	std::vector<bool> watchAllowTargetDefs; // callin masks for AllowWeapon*Target*
	decltype(CLuaHandle::delayedCallsByFrame) delayedCallsByFrame;

	void Serialize(creg::ISerializer* s);
};

CR_BIND(CLuaStateCollector, )
CR_REG_METADATA(CLuaStateCollector, (
	CR_MEMBER(valid),
	CR_IGNORED(L),
	CR_IGNORED(L_GC),
	CR_MEMBER(watchUnitDefs),
	CR_MEMBER(watchFeatureDefs),
	CR_MEMBER(watchProjectileDefs),
	CR_MEMBER(watchExplosionDefs),
	CR_MEMBER(watchAllowTargetDefs),
	CR_MEMBER(delayedCallsByFrame),
	CR_SERIALIZER(Serialize)
))

void CLuaStateCollector::Read(const CSplitLuaHandle* handle) {
	valid = (handle != nullptr) && handle->syncedLuaHandle.IsValid();
	if (!valid)
		return;

	L = handle->syncedLuaHandle.GetLuaState();
	L_GC = handle->syncedLuaHandle.GetLuaGCState();
	watchUnitDefs = handle->syncedLuaHandle.watchUnitDefs;
	watchFeatureDefs = handle->syncedLuaHandle.watchFeatureDefs;
	watchProjectileDefs = handle->syncedLuaHandle.watchProjectileDefs;
	watchExplosionDefs = handle->syncedLuaHandle.watchExplosionDefs;
	watchAllowTargetDefs = handle->syncedLuaHandle.watchAllowTargetDefs;

	/* This container only holds indexes to the Lua registry, which is
	 * saved alongside the rest of the Lua state since it's fundamentally
	 * just a regular Lua table. So just a shallow copy is sufficient. */
	delayedCallsByFrame = handle->syncedLuaHandle.delayedCallsByFrame;

	lua_gc(L_GC, LUA_GCCOLLECT, 0);
}

void CLuaStateCollector::Write(CSplitLuaHandle* handle) {
	if ((handle == nullptr) || !handle->syncedLuaHandle.IsValid() || !valid)
		return;

	handle->SwapSyncedHandle(L, L_GC);
	if (creg::GetRuntimeLuaCodeAllowlist() != nullptr)
		handle->syncedLuaHandle.SetValidateLoadedCode(true);
	handle->syncedLuaHandle.watchUnitDefs = watchUnitDefs;
	handle->syncedLuaHandle.watchFeatureDefs = watchFeatureDefs;
	handle->syncedLuaHandle.watchProjectileDefs = watchProjectileDefs;
	handle->syncedLuaHandle.watchExplosionDefs = watchExplosionDefs;
	handle->syncedLuaHandle.watchAllowTargetDefs = watchAllowTargetDefs;
	handle->syncedLuaHandle.delayedCallsByFrame = delayedCallsByFrame;
}

void CLuaStateCollector::Serialize(creg::ISerializer* s) {
	if (!valid)
		return;

	creg::SerializeLuaState(s, &L);
	creg::SerializeLuaThread(s, &L_GC);
}

static std::string TransformUnitScriptHeader(const std::string& in)
{
	// Mirrors unit_script.lua's:
	//   scriptHeader:gsub("%-%-[^\r\n]*", ""):gsub("[\r\n]", " ")
	std::string out;
	out.reserve(in.size());
	bool comment = false;
	for (size_t i = 0; i < in.size(); ++i) {
		const char c = in[i];
		if (!comment && c == '-' && i + 1 < in.size() && in[i + 1] == '-') {
			comment = true;
			++i;
			continue;
		}
		if (comment) {
			if (c == '\r' || c == '\n') {
				comment = false;
				out.push_back(' ');
			}
			continue;
		}
		if (c == '\r' || c == '\n')
			out.push_back(' ');
		else
			out.push_back(c);
	}
	return out;
}

static bool EndsWithLua(const std::string& path)
{
	if (path.size() < 4)
		return false;
	const char* p = path.data() + path.size() - 4;
	return p[0] == '.' && (p[1] == 'l' || p[1] == 'L') && (p[2] == 'u' || p[2] == 'U') && (p[3] == 'a' || p[3] == 'A');
}

static std::shared_ptr<creg::LuaCodeAllowlist> BuildLocalLuaCodeAllowlist()
{
	auto allowlist = std::make_shared<creg::LuaCodeAllowlist>();

	std::string unitScriptHeader;
	{
		CFileHandler fh("gamedata/unit_script_header.lua", SPRING_VFS_ZIP);
		std::string header;
		if (fh.FileExists() && fh.LoadStringData(header))
			unitScriptHeader = TransformUnitScriptHeader(header);
	}

	static constexpr CVFSHandler::Section sections[] = {
		CVFSHandler::Section::Mod,
		CVFSHandler::Section::Map,
		CVFSHandler::Section::Base,
		CVFSHandler::Section::TempMod,
		CVFSHandler::Section::TempMap,
		CVFSHandler::Section::TempBase,
	};

	for (const CVFSHandler::Section section: sections) {
		if (vfsHandler == nullptr)
			break;

		std::vector<std::string> files = vfsHandler->GetFilesInDir("", true, section);
		for (const std::string& path: files) {
			if (!EndsWithLua(path))
				continue;

			std::vector<std::uint8_t> data;
			if (vfsHandler->LoadFile(path, data, section) != 1 || data.empty())
				continue;

			const std::string source(reinterpret_cast<const char*>(data.data()), data.size());
			allowlist->AddSource(source, path);

			// Unit scripts are compiled with the standard unit script header
			// prepended by unit_script.lua. Allow those prototypes too, but
			// only when they originate from a local trusted file.
			if (!unitScriptHeader.empty())
				allowlist->AddSource(unitScriptHeader + source, path);
		}
	}

	LOG("[LSH::%s] built local Lua code allowlist with %u prototypes",
		__func__, (unsigned)allowlist->Size());
	return allowlist;
}

struct ScopedLuaLoadAllowlist
{
	explicit ScopedLuaLoadAllowlist(const creg::LuaCodeAllowlist* allowlist)
		: previous(creg::GetActiveLuaCodeAllowlist())
	{
		creg::SetActiveLuaCodeAllowlist(allowlist);
	}
	~ScopedLuaLoadAllowlist()
	{
		creg::SetActiveLuaCodeAllowlist(previous);
	}
	const creg::LuaCodeAllowlist* previous;
};

static void WriteString(std::ostream& s, const std::string& str)
{
	if (str.length() > MAX_STRING_SIZE)
		throw content_error("[creg::WriteString] string \"" + str + "\" too long");

	s.write(str.c_str(), str.length() + 1);
}

static void PrintSize(const char* txt, int size)
{
	if (size > (1024 * 1024 * 1024)) {
		LOG("%s %.1f GB", txt, size / (1024.0f * 1024 * 1024));
	} else if (size >  (1024 * 1024)) {
		LOG("%s %.1f MB", txt, size / (1024.0f * 1024));
	} else if (size > 1024) {
		LOG("%s %.1f KB", txt, size / (1024.0f));
	} else {
		LOG("%s %u B",    txt, size);
	}
}
#endif //USING_CREG

static void ReadString(std::istream& s, std::string& str)
{
	std::getline(s, str, '\0');
	if (str.length() > MAX_STRING_SIZE)
		throw content_error("[creg::ReadString] string too long");
}


static void SaveLuaState(CSplitLuaHandle* handle, creg::COutputStreamSerializer& os, std::stringstream& oss)
{
	CLuaStateCollector lsc;
	lsc.Read(handle);
	os.SavePackage(&oss, &lsc, lsc.GetClass());
}


static void LoadLuaState(CSplitLuaHandle* handle, creg::CInputStreamSerializer& is, std::stringstream& iss)
{
	void* plsc;
	creg::Class* plsccls = nullptr;

	if ((handle != nullptr) && handle->syncedLuaHandle.IsValid())
		creg::CopyLuaContext(handle->syncedLuaHandle.GetLuaState());

	is.LoadPackage(&iss, plsc, plsccls);
	assert(plsc && plsccls == CLuaStateCollector::StaticClass());
	CLuaStateCollector* lsc = static_cast<CLuaStateCollector*>(plsc);

	lsc->Write(handle);

	spring::SafeDelete(lsc);
}


void CCregLoadSaveHandler::SerializeGameStateCore(std::stringstream& oss)
{
	// write our own header. SavePackage() will add its own
	WriteString(oss, SpringVersion::GetSync());
	WriteString(oss, gameSetup->setupText);
	WriteString(oss, modName);
	WriteString(oss, mapName);

	Sim::SaveComponents(oss);

	creg::COutputStreamSerializer os;

	// save lua state first as lua unit scripts depend on it
	const int luaStart = oss.tellp();
	SaveLuaState(luaGaia, os, oss);
	SaveLuaState(luaRules, os, oss);
	PrintSize("Lua", ((int)oss.tellp()) - luaStart);

	// save creg state
	const int gameStart = oss.tellp();
	CGameStateCollector gsc;
	os.SavePackage(&oss, &gsc, gsc.GetClass());
	PrintSize("Game", ((int)oss.tellp()) - gameStart);

	smoothGround.SerializeState(oss);
}


void CCregLoadSaveHandler::SaveGame(const std::string& path)
{
#ifdef USING_CREG
	LOG("[LSH::%s] saving game to \"%s\"", __func__, path.c_str());

	// NB: Selection leaves CObject reference as Unit's listener,
	//     But isn't serialized - leak on load.
	selectedUnitsHandler.ClearSelected();

	try {
		std::stringstream oss;

		{
			SerializeGameStateCore(oss);

			// save AI state
			const int aiStart = oss.tellp();

			for (const auto& ai: skirmishAIHandler.GetAllSkirmishAIs()) {
				std::stringstream aiData;
				eoh->Save(&aiData, ai.first);

				std::uint64_t aiSize = aiData.tellp();
				creg::WriteUInt(&oss, aiSize);
				if (aiSize > 0)
					oss << aiData.rdbuf();
			}
			PrintSize("AIs", ((int)oss.tellp()) - aiStart);
		}

		{
			gzFile file = gzopen(dataDirsAccess.LocateFile(path, FileQueryFlags::WRITE).c_str(), "wb5");

			if (file == nullptr) {
				LOG_L(L_ERROR, "[LSH::%s] could not open save-file", __func__);
				return;
			}

			std::string data = std::move(oss).str();
			std::function<void(gzFile, std::string&&)> func = [](gzFile file, std::string&& data) {
				gzwrite(file, data.c_str(), data.size());
				gzflush(file, Z_FINISH);
				gzclose(file);
			};

			// gzFile is just a plain typedef (struct gzFile_s {}* gzFile), can be copied
			// need to keep a reference to the future around or its destructor will block
			ThreadPool::AddExtJob(std::move(std::async(std::launch::async, std::move(func), file, std::move(data))));
		}

		//FIXME add lua state
	} catch (const content_error& ex) {
		LOG_L(L_ERROR, "[LSH::%s] content error \"%s\"", __func__, ex.what());
	} catch (const std::exception& ex) {
		LOG_L(L_ERROR, "[LSH::%s] exception \"%s\"", __func__, ex.what());
	} catch (const char*& exStr) {
		LOG_L(L_ERROR, "[LSH::%s] cstr error \"%s\"", __func__, exStr);
	} catch (const std::string& str) {
		LOG_L(L_ERROR, "[LSH::%s] str error \"%s\"", __func__, str.c_str());
	} catch (...) {
		LOG_L(L_ERROR, "[LSH::%s] unknown error", __func__);
	}
#else //USING_CREG
	LOG_L(L_ERROR, "[LSH::%s] creg is disabled", __func__);
#endif //USING_CREG
}

/// loads the data (map&mod-name,setup-script) needed by PreGame
bool CCregLoadSaveHandler::LoadGameStartInfo(const std::string& path)
{
	midgameSnapshot = (FileSystem::GetExtensionLowerCase(path) == "mgss");

	iss.str("");
	iss.clear();

	if (midgameSnapshot) {
		const std::string fileName = dataDirsAccess.LocateFile(FindSaveFile(path));
		std::ifstream ifs(fileName.c_str(), std::ios::in | std::ios::binary);
		if (!ifs.is_open()) {
			LOG_L(L_ERROR, "[LSH::%s] cannot open midgame snapshot \"%s\"", __func__, path.c_str());
			return false;
		}
		iss << ifs.rdbuf();
	} else {
		CGZFileHandler saveFile(dataDirsAccess.LocateFile(FindSaveFile(path)), SPRING_VFS_RAW_FIRST);

		std::stringbuf* sbuf = iss.rdbuf();
		char buf[4096];
		int len;
		while ((len = saveFile.Read(buf, sizeof(buf))) > 0)
			sbuf->sputn(buf, len);
	}

	std::string saveVersion;
	std::string syncVersion = SpringVersion::GetSync();
	ReadString(iss, saveVersion);

	// check saved engine version against current build
	// in general these will *not* be binary-compatible
	// (so prefer to terminate loading from PreGame)
	if (saveVersion != syncVersion)
		LOG_L(L_WARNING, "[LSH::%s][release=%d] file \"%s\" saved by engine version \"%s\" incompatible with \"%s\"", __func__, SpringVersion::IsRelease(), path.c_str(), saveVersion.c_str(), syncVersion.c_str());

	// read our own header
	ReadString(iss, scriptText);
	ReadString(iss, modName);
	ReadString(iss, mapName);

	CGameSetup::LoadSavedScript(path, scriptText);

	if (midgameSnapshot) {
		// LoadMidgameSnapshot() consumes the header again from the start
		iss.clear();
		iss.seekg(0, std::ios::beg);
	}
	return (saveVersion == syncVersion);
}

/// this should be called on frame 0 when the game has started
void CCregLoadSaveHandler::LoadGame()
{
#ifdef USING_CREG
	if (midgameSnapshot) {
		LoadMidgameSnapshot(iss);
		return;
	}
	ENTER_SYNCED_CODE();
	{
		Sim::LoadComponents(iss);

		creg::CInputStreamSerializer inputStream;

		// load lua state first, as lua unit scripts depend on it
		LoadLuaState(luaGaia, inputStream, iss);
		LoadLuaState(luaRules, inputStream, iss);

		// load creg state
		void* pGSC = nullptr;
		creg::Class* gsccls = nullptr;

		inputStream.LoadPackage(&iss, pGSC, gsccls);
		assert(pGSC && gsccls == CGameStateCollector::StaticClass());

		// the only job of gsc is to collect gamestate data
		CGameStateCollector* gsc = static_cast<CGameStateCollector*>(pGSC);
		spring::SafeDelete(gsc);

		smoothGround.DeserializeState(iss);
	}

	LEAVE_SYNCED_CODE();
#else //USING_CREG
	LOG_L(L_ERROR, "Load failed: creg is disabled");
#endif //USING_CREG
}

/// this should be called on frame 0 when the game has started
void CCregLoadSaveHandler::LoadAIData()
{
#ifdef USING_CREG
	ENTER_SYNCED_CODE();

	// load ai state
	for (const auto& ai: skirmishAIHandler.GetAllSkirmishAIs()) {
		std::uint64_t aiSize;
		creg::ReadUInt(&iss, &aiSize);

		std::vector<char> buffer(aiSize);
		std::stringstream aiData;
		iss.read(buffer.data(), buffer.size());
		aiData.write(buffer.data(), buffer.size());

		eoh->Load(&aiData, ai.first);
	}

	// cleanup
	std::stringstream().swap(iss); // cleanup with capacity deallocation

	LEAVE_SYNCED_CODE();
#else //USING_CREG
	LOG_L(L_ERROR, "Load failed: creg is disabled");
#endif //USING_CREG
}

void CCregLoadSaveHandler::PostLoad()
{
#ifdef USING_CREG
	// midgame snapshots resume the provider's game state directly (the live
	// join path applies them without a PostLoad) instead of starting paused
	// and firing GameLoaded like a standalone creg save
	if (midgameSnapshot)
		return;

	ENTER_SYNCED_CODE();

	// keep the pause set in CGameServer::PostLoad
	gs->paused = true;
	game->paused = true;

	if (gameServer != nullptr) {
		gameServer->isPaused = true;
		gameServer->syncErrorFrame = 0;
	}

	{
		auto lock = CLoadLock::GetUniqueLock();
		eventHandler.GameLoaded();
	}

	LEAVE_SYNCED_CODE();
#else //USING_CREG
	LOG_L(L_ERROR, "Load failed: creg is disabled");
#endif //USING_CREG
}

// "MGSN" + format version 3 (v2 added the per-player net-selection trailer,
// v3 added the smooth height-mesh state and ECS event components)
static constexpr std::uint64_t MIDGAME_SNAPSHOT_MAGIC = 0x000000034953474DULL;

void CCregLoadSaveHandler::SerializeMidgameSnapshot(std::stringstream& oss)
{
#ifdef USING_CREG
	// NB: Selection leaves CObject reference as Unit's listener,
	//     but selectedUnitsHandler is not serialized. Clear it while taking
	//     the snapshot and restore the provider's selection afterwards so
	//     serving a join snapshot does not deselect the provider's units.
	const auto savedSelection = selectedUnitsHandler.SaveSelectionState();
	selectedUnitsHandler.ClearSelected();

	ENTER_SYNCED_CODE();
	try {
		SerializeGameStateCore(oss);

		// pathfinder (QTPFS) midgame state goes right after the core creg
		// state and before the trailer. It shares the stream's active
		// serializers only via the os<< raw byte stream (native endian).
		{
			QTPFS::PathManager* pm = dynamic_cast<QTPFS::PathManager*>(pathManager);
			if (pm != nullptr)
				pm->SerializeMidgameState(oss);
		}

		// CGroundMoveType ignores nextPathId/deletePathId in normal savegames
		// because the QTPFS entity registry is not persisted there. Midgame
		// snapshots do persist it, so carry the moving units' lookahead and
		// pending-delete path ids explicitly; losing them makes restored
		// moving units keep following the old path and diverges from the
		// provider.
		{
			std::vector<const CGroundMoveType*> groundMoveTypes;
			groundMoveTypes.reserve(unitHandler.GetActiveUnits().size());

			for (const CUnit* unit: unitHandler.GetActiveUnits()) {
				const CGroundMoveType* gmt = dynamic_cast<const CGroundMoveType*>(unit->moveType);
				if (gmt != nullptr && (gmt->GetNextPathId() != 0 || gmt->GetDeletePathId() != 0))
					groundMoveTypes.push_back(gmt);
			}

			creg::WriteUInt(&oss, groundMoveTypes.size());
			for (const CGroundMoveType* gmt: groundMoveTypes) {
				creg::WriteUInt(&oss, (std::uint64_t) gmt->owner->id);
				creg::WriteUInt(&oss, (std::uint64_t) gmt->GetNextPathId());
				creg::WriteUInt(&oss, (std::uint64_t) gmt->GetDeletePathId());
			}
		}

		// snapshot trailer: identifies the stream and carries the synced RNG
		// state. gsRNG is not part of any creg object, so the game state core
		// does not capture it (file saves reseed it from the initial game
		// seed on load, a midgame snapshot must continue the exact sequence)
		creg::WriteUInt(&oss, MIDGAME_SNAPSHOT_MAGIC);
		creg::WriteUInt(&oss, (std::uint64_t) gs->frameNum);
		creg::WriteUInt(&oss, gsRNG.GetGenState());
		creg::WriteUInt(&oss, gsRNG.GetGenSeq());
		creg::WriteUInt(&oss, gsRNG.GetInitSeed());
		creg::WriteUInt(&oss, gsRNG.GetLastSeed());

		// per-player network selection state. It is synced (NETMSG_SELECT)
		// and the sim interprets NETMSG_COMMAND packets through it, but it
		// is not part of any creg object, so it must be carried explicitly
		const auto& netSel = selectedUnitsHandler.netSelected;
		creg::WriteUInt(&oss, netSel.size());
		for (const auto& sel: netSel) {
			creg::WriteUInt(&oss, sel.size());
			for (const int unitID: sel)
				creg::WriteUInt(&oss, (std::uint64_t) unitID);
		}

		// the sync-check accumulator is a running hash over all synced
		// assignments since the last 4096-frame boundary; a midgame joiner
		// never saw those frames, so its accumulator cannot match the
		// provider's just from deserialization. Carry the provider's exact
		// accumulator values so the joiner resumes from the same point.
		creg::WriteUInt(&oss, (std::uint64_t) CSyncChecker::GetChecksum());
		creg::WriteUInt(&oss, (std::uint64_t) CSyncChecker::GetPrevChecksum());
	} catch (...) {
		LEAVE_SYNCED_CODE();
		selectedUnitsHandler.RestoreSelectionState(savedSelection);
		throw;
	}
	LEAVE_SYNCED_CODE();
	selectedUnitsHandler.RestoreSelectionState(savedSelection);
#else //USING_CREG
	LOG_L(L_ERROR, "[LSH::%s] creg is disabled", __func__);
#endif //USING_CREG
}

void CCregLoadSaveHandler::LoadMidgameSnapshot(std::stringstream& iss)
{
#ifdef USING_CREG
	midgameSnapshot = true;

	// consume the header strings, the joiner already has its own copies
	// from the game setup sent over the network
	std::string saveVersion, setupText, mod, map;
	ReadString(iss, saveVersion);
	ReadString(iss, setupText);
	ReadString(iss, mod);
	ReadString(iss, map);
	(void)setupText;
	(void)mod;
	(void)map;

	if (game != nullptr)
		game->SetMidgameJoinProgress(0.12f, "Reading snapshot header...");

	// capture the local identity before the snapshot's gu overwrites it
	const int myPlayerNum = gu->myPlayerNum;

	// the snapshot replaces the whole game state, it must be applied before
	// the local sim ran its first frame
	const int preLoadFrame = gs->frameNum;

	ENTER_SYNCED_CODE();
	{
		if (game != nullptr)
			game->SetMidgameJoinProgress(0.16f, "Restoring simulation components...");
		Sim::LoadComponents(iss);

		creg::CInputStreamSerializer inputStream;

		// the joiner may still be mid-load (its own LuaRules/LuaGaia creation
		// has not run yet) when the snapshot arrives. Create empty dry-run
		// handles so the serialized synced Lua VMs have a context to be
		// restored into, mirroring the saved-game flow (which dry-runs LoadLua
		// before LoadGame). Contrary to a normal load a dry run loads no script
		// code and therefore consumes no gsRNG draws.
		if (luaGaia == nullptr)
			CLuaGaia::LoadHandler(true);
		if (luaRules == nullptr)
			CLuaRules::LoadHandler(true);

		if (game != nullptr)
			game->SetMidgameJoinProgress(0.30f, "Restoring Lua state...");

		// Build a trusted reference of the Lua code shipped with the local
		// game/mod before accepting any Lua prototypes from the provider.
		std::shared_ptr<creg::LuaCodeAllowlist> luaCodeAllowlist = BuildLocalLuaCodeAllowlist();
		if (luaGaia != nullptr && luaGaia->syncedLuaHandle.IsValid())
			luaCodeAllowlist->AddCFunctionsFromState(luaGaia->syncedLuaHandle.GetLuaState());
		if (luaRules != nullptr && luaRules->syncedLuaHandle.IsValid())
			luaCodeAllowlist->AddCFunctionsFromState(luaRules->syncedLuaHandle.GetLuaState());
		LOG("[LSH::%s] local Lua code allowlist: %u prototypes, %u C functions",
			__func__, (unsigned)luaCodeAllowlist->Size(), (unsigned)luaCodeAllowlist->CFunctionCount());
		creg::SetRuntimeLuaCodeAllowlist(luaCodeAllowlist);

		// load lua state first, as lua unit scripts depend on it
		{
			ScopedLuaLoadAllowlist allowlistGuard(luaCodeAllowlist.get());
			LoadLuaState(luaGaia, inputStream, iss);
			LoadLuaState(luaRules, inputStream, iss);
		}

		if (game != nullptr)
			game->SetMidgameJoinProgress(0.42f, "Restoring units and map...");
		// load creg state
		void* pGSC = nullptr;
		creg::Class* gsccls = nullptr;

		// unit GroundMoveType::PostLoad would re-request paths and clobber the
		// creg-restored pathID values; suppress it while the pathfinder state
		// blob read below is still missing (midgame snapshot loading).
		IPathManager::midgameSnapshotLoading = true;
		inputStream.LoadPackage(&iss, pGSC, gsccls);
		assert(pGSC && gsccls == CGameStateCollector::StaticClass());

		// the only job of gsc is to collect gamestate data
		CGameStateCollector* gsc = static_cast<CGameStateCollector*>(pGSC);
		spring::SafeDelete(gsc);

		if (game != nullptr)
			game->SetMidgameJoinProgress(0.66f, "Restoring terrain mesh...");
		smoothGround.DeserializeState(iss);

		if (game != nullptr)
			game->SetMidgameJoinProgress(0.74f, "Restoring pathfinder...");
		// restore the pathfinder (QTPFS) midgame state carried right after
		// the core creg state and before the trailer
		{
			QTPFS::PathManager* pm = dynamic_cast<QTPFS::PathManager*>(pathManager);
			if (pm != nullptr)
				pm->DeserializeMidgameState(iss);
		}

		// restore the moving units' path ids that creg does not carry (see
		// SerializeMidgameSnapshot); QTPFS entities are valid again by now
		{
			std::uint64_t numGroundMoveTypes = 0;
			creg::ReadUInt(&iss, &numGroundMoveTypes);

			for (std::uint64_t i = 0; i < numGroundMoveTypes; ++i) {
				std::uint64_t unitID = 0;
				std::uint64_t nextPathId = 0;
				std::uint64_t deletePathId = 0;
				creg::ReadUInt(&iss, &unitID);
				creg::ReadUInt(&iss, &nextPathId);
				creg::ReadUInt(&iss, &deletePathId);

				CUnit* unit = unitHandler.GetUnit((unsigned int) unitID);
				CGroundMoveType* gmt = (unit != nullptr)? dynamic_cast<CGroundMoveType*>(unit->moveType) : nullptr;
				if (gmt == nullptr)
					continue;

				gmt->SetNextPathId((unsigned int) nextPathId);
				gmt->SetDeletePathId((unsigned int) deletePathId);
			}
		}
		IPathManager::midgameSnapshotLoading = false;

		if (game != nullptr)
			game->SetMidgameJoinProgress(0.86f, "Finalizing game state...");
		// read the snapshot trailer
		std::uint64_t magic = 0;
		std::uint64_t frameNum = 0;
		std::uint64_t rngState = 0;
		std::uint64_t rngSeq = 0;
		std::uint64_t rngInitSeed = 0;
		std::uint64_t rngLastSeed = 0;
		creg::ReadUInt(&iss, &magic);
		creg::ReadUInt(&iss, &frameNum);
		creg::ReadUInt(&iss, &rngState);
		creg::ReadUInt(&iss, &rngSeq);
		creg::ReadUInt(&iss, &rngInitSeed);
		creg::ReadUInt(&iss, &rngLastSeed);

		if (magic != MIDGAME_SNAPSHOT_MAGIC)
			throw content_error(std::string("[LSH::") + __func__ + "] bad snapshot magic " + std::to_string(magic));

		// the joiner has not simulated a single frame yet, its gs->frameNum is
		// still -1 (the loaded gs below carries the snapshot's own frameNum)
		if (preLoadFrame != -1)
			throw content_error(std::string("[LSH::") + __func__ + "] snapshot applied after simulation started (frame " + std::to_string(preLoadFrame) + ")");

		// the snapshot's own frame number is carried explicitly in the trailer
		// (as well as in the serialized gs); force it so the joiner continues
		// matching the server keyframe stream instead of restarting from 0
		gs->frameNum = (int32_t) frameNum;
		LOG("[LSH::%s] trailer frame=%u preLoadFrame=%d, gs->frameNum set to %d", __func__, (unsigned) frameNum, preLoadFrame, gs->frameNum);

		if (saveVersion != SpringVersion::GetSync())
			LOG_L(L_WARNING, "[LSH::%s] snapshot from engine version \"%s\" incompatible with \"%s\"", __func__, saveVersion.c_str(), SpringVersion::GetSync().c_str());

		gsRNG.RestoreGenState((CGlobalSyncedRNG::rng_val_type) rngState, (CGlobalSyncedRNG::rng_val_type) rngSeq, (CGlobalSyncedRNG::rng_val_type) rngInitSeed, (CGlobalSyncedRNG::rng_val_type) rngLastSeed);

		// restore per-player network selection state (see the serializer).
		// The provider may have initialized its netSelected array before the
		// joiner connected, so make sure the joiner's own player slot exists.
		std::uint64_t numPlayers = 0;
		creg::ReadUInt(&iss, &numPlayers);
		const std::size_t netSelectionSlots = std::max<std::size_t>(
			numPlayers, std::max<std::size_t>(playerHandler.ActivePlayers(), myPlayerNum + 1));
		selectedUnitsHandler.netSelected.clear();
		selectedUnitsHandler.netSelected.resize(netSelectionSlots);
		for (std::uint64_t p = 0; p < numPlayers; ++p) {
			std::uint64_t numUnits = 0;
			creg::ReadUInt(&iss, &numUnits);
			selectedUnitsHandler.netSelected[p].resize(numUnits);
			for (std::uint64_t u = 0; u < numUnits; ++u) {
				std::uint64_t unitID = 0;
				creg::ReadUInt(&iss, &unitID);
				selectedUnitsHandler.netSelected[p][u] = (int) unitID;
			}
		}

		// resume the provider's sync-check accumulator (see the serializer) so
		// the joiner's post-join keyframe checksums continue from the exact
		// boundary state the provider had when it serialized
		std::uint64_t syncChecksum = 0;
		std::uint64_t prevSyncChecksum = 0;
		creg::ReadUInt(&iss, &syncChecksum);
		creg::ReadUInt(&iss, &prevSyncChecksum);
		CSyncChecker::SetChecksum((unsigned) syncChecksum);
		CSyncChecker::SetPrevChecksum((unsigned) prevSyncChecksum);
	}
	LEAVE_SYNCED_CODE();

	// re-assert the joining client's identity, the snapshot was taken by
	// another client and carried its gu state
	gu->myPlayerNum = myPlayerNum;
	if (CPlayer* me = playerHandler.Player(myPlayerNum)) {
		gu->myTeam = me->team;
		gu->myAllyTeam = teamHandler.AllyTeam(me->team);
		if (!me->IsSpectator() && me->IsReadyToStart()) {
			gu->myPlayingTeam = me->team;
			gu->myPlayingAllyTeam = teamHandler.AllyTeam(me->team);
		} else {
			gu->myPlayingTeam = -1;
			gu->myPlayingAllyTeam = -1;
		}
		gu->spectating = me->IsSpectator();
		gu->spectatingFullView = false;
		gu->spectatingFullSelect = false;
	}
#else //USING_CREG
	LOG_L(L_ERROR, "[LSH::%s] creg is disabled", __func__);
#endif //USING_CREG
}
