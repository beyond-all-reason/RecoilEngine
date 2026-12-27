/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef _GAME_H
#define _GAME_H

#include <atomic>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <vector>

#include "GameController.h"
#include "GameJobDispatcher.h"
#include "GameInputReceiver.h"
#include "Net/Protocol/SnapshotHttpServer.h"
#include "Rendering/WorldDrawer.h"
#include "System/UnorderedMap.hpp"
#include "System/creg/creg_cond.h"
#include "System/Misc/SpringTime.h"

class LuaParser;
class ILoadSaveHandler;
class ChatMessage;


class CGame : public CGameController
{
private:
	CR_DECLARE_STRUCT(CGame)

public:
	CGame(const std::string& mapFileName, const std::string& modName, ILoadSaveHandler* saveFile);
	virtual ~CGame();
	void KillLua(bool dtor);

public:
	enum GameDrawMode {
		gameNotDrawing     = 0,
		gameNormalDraw     = 1,
		gameShadowDraw     = 2,
		gameReflectionDraw = 3,
		gameRefractionDraw = 4,
		gameDeferredDraw   = 5,
	};

	struct PlayerTrafficInfo {
		int total = 0;

		spring::unordered_map<int, int> packets;
	};

public:
	void Load(const std::string& mapName);

	/// show GameEnd-window, calculate mouse movement etc.
	void GameEnd(const std::vector<unsigned char>& winningAllyTeams, bool timeout = false);

private:
	void AddTimedJobs();

	void LoadMap(const std::string& mapName);
	void LoadDefs(LuaParser* defsParser);
	void PreLoadSimulation(LuaParser* defsParser);
	void PostLoadSimulation(LuaParser* defsParser);
	void PreLoadRendering();
	void PostLoadRendering();
	void LoadInterface();
	void LoadLua(bool onlySynced, bool onlyUnsynced);
	void LoadSkirmishAIs();
	void LoadFinalize();
	void PostLoad();

	void KillMisc();
	void KillRendering();
	void KillInterface();
	void KillSimulation();

public:
	bool IsDoneLoading() const { return loadDone; }
	bool IsClientPaused() const { return paused; }
	bool IsSimLagging(float maxLatency = 500.0f) const;
	bool IsSavedGame() const { return (saveFileHandler != nullptr); }
	bool IsGameOver() const { return gameOver; }

	const spring::unordered_map<int, PlayerTrafficInfo>& GetPlayerTraffic() const {
		return playerTraffic;
	}
	void AddTraffic(int playerID, int packetCode, int length);

	/// Send a message to other players (allows prefixed messages with e.g. "a:...")
	void SendNetChat(std::string message, int destination = -1);

	bool ProcessCommandText(const std::string& command);
	bool ProcessAction(const Action& action, bool isRepeat = false);

	void ReloadCOB(const std::string& msg, int player);
	void ReloadCEGs(const std::string& tag);

	void StartSkip(int toFrame);
	void EndSkip();

	void ParseInputTextGeometry(const std::string& geo);

	void Save(std::string&& fileName, std::string&& saveArgs);
	/// queues a raw midgame-snapshot serialization to be written to
	/// <fileName> at the end of the current simulation frame
	void QueueMidgameSnapshotFile(const std::string& fileName);

	/// updates the loading progress shown while a midgame snapshot is being
	/// applied (called from the snapshot restore code; no-op otherwise)
	void SetMidgameJoinProgress(float progress, const char* stage);

	void ResizeEvent() override;

	void SetDrawMode(GameDrawMode mode) { gameDrawMode = mode; }
	GameDrawMode GetDrawMode() const { return gameDrawMode; }

	bool ActionPressed(const Action& action, bool isRepeat);
	bool ActionReleased(const Action& action);

	const ActionList& GetLastActionList();
private:
	bool Draw() override;
	bool Update() override;
	bool UpdateUnsynced(const spring_time currentTime);

	void DrawMidgameJoinOverlay();
	void DrawSkip(bool blackscreen = true);
	void DrawInputReceivers();
	void DrawInputText();
	void DrawInterfaceWidgets();

	/// Format and display a chat message received over network
	void HandleChatMsg(const ChatMessage& msg);

	/// Called when a key is released by the user
	int KeyPressed(int keyCode, int scanCode, bool isRepeat) override;
	/// Called when the key is pressed by the user (can be called several times due to key repeat)
	int KeyReleased(int keyCode, int scanCode) override;

	CInputReceiver* GetInputReceiver() override;

	/// Called when the keymap changes (language or keyboard switch)
	int KeyMapChanged() override;
	///
	int TextInput(const std::string& utf8Text) override;
	int TextEditing(const std::string& utf8Text, unsigned int start, unsigned int length) override;

	/// synced actions (received from server) go in here
	void ActionReceived(const Action& action, int playerID);

	uint32_t GetNumQueuedSimFrameMessages(uint32_t maxFrames);
	float GetNetMessageProcessingTimeLimit() const;

	void SendClientProcUsage();
	void ClientReadNet();
	void UpdateNumQueuedSimFrames();
	void UpdateNetMessageProcessingTimeLeft();
	void SimFrame();
	void StartPlaying();

	/// midgame join: this client was asked by the server to snapshot the
	/// running game for a new joiner (serialize at the next frame boundary,
	/// compress + upload to the host in a worker thread)
	void HandleMidgameSnapshotRequest();

	/// midgame join: this client is receiving a snapshot, applied once the
	/// HTTP download finished (returns false if the apply failed, in which
	/// case the game has been ended)
	bool ApplyMidgameSnapshot();

	/// midgame join: polls the background download and applies the snapshot
	/// when it is ready (called every frame from CGame::Update)
	void PollMidgameSnapshot();

	void FlushPendingMidgameSnapshotFile();

public:
	GameDrawMode gameDrawMode = gameNotDrawing;

	unsigned char gameID[16];

	int lastSimFrame = -1;
	int lastNumQueuedSimFrames = -1;

	// number of Draw() calls per 1000ms
	unsigned int numDrawFrames = 0;

	spring_time frameStartTime;
	spring_time lastSimFrameTime;
	spring_time lastDrawFrameTime;
	spring_time lastFrameTime;
	spring_time lastReadNetTime; ///< time of previous ClientReadNet() call
	spring_time lastNetPacketProcessTime;
	spring_time lastReceivedNetPacketTime;
	spring_time lastSimFrameNetPacketTime;
	spring_time lastUnsyncedUpdateTime;
	spring_time skipLastDrawTime;

	float updateDeltaSeconds = 0.0f;
	/// Time in seconds, stops at game end
	float totalGameTime = 0.0f;

	int chatSound = -1;

	bool hideInterface = false;
	bool showFPS = true;
	bool showClock = true;
	bool showSpeed = true;

	bool skipping = false;
	bool playing = false;
	bool paused = false; // unsynced

	/// Prevents spectator msgs from being seen by players
	bool noSpectatorChat = false;

	// to smooth out SimFrame calls
	float msgProcTimeLeft = 0.0f;  ///< How many SimFrame() calls we still may do.
	float consumeSpeedMult = 1.0f; ///< How fast we should eat NETMSG_NEWFRAMEs.


	#if 0
	int skipStartFrame = 0;
	int skipEndFrame = 0;
	int skipTotalFrames = 0;
	float skipSeconds = 0.0f;
	bool skipSoundmute = false;
	float skipOldSpeed = 0.0f;
	float skipOldUserSpeed = 0.0f;
	#endif


	/**
	 * @see CGameServer#speedControl
	 */
	int speedControl = -1;

	// 0 := 1/f rate, 1 := 30/s rate
	int luaGCControl = 0;

private:
	JobDispatcher jobDispatcher;

	CWorldDrawer worldDrawer;

	/// <playerID, <packetCode, total bytes> >
	spring::unordered_map<int, PlayerTrafficInfo> playerTraffic;

	/// for reloading the savefile
	ILoadSaveHandler* saveFileHandler;

	CGameInputReceiver gameInputReceiver;

	std::atomic<bool> loadDone = {false};
	std::atomic<bool> gameOver = {false};

	// the provider uploads the compressed snapshot to the host over HTTP, the
	// joiner downloads it from there; the UDP game stream only carries the
	// election request, the "snapshot ready" notification and the confirmation
	struct MidgameSnapshotProvider {
		bool requested = false;   ///< server asked for a snapshot
		bool busy = false;        ///< serialize/compress/upload in flight
		int joinerPlayerNum = -1; ///< player the snapshot is being provided for
		int32_t frameNum = -1;    ///< frame the snapshot was taken at
		std::shared_ptr<std::vector<uint8_t>> compressed;  ///< filled by the worker
		// 0 = worker still compressing/uploading, 1 = upload finished ok,
		// 2 = compression or upload failed
		std::shared_ptr<std::atomic<int>> postedState;
		uint32_t uncompressedSize = 0;
	};
	MidgameSnapshotProvider snapshotProvider;

	// joiner side of a midgame join snapshot transfer
	struct MidgameSnapshotJoiner {
		bool requested = false;   ///< a download is in flight (or pending apply)
		bool waiting = false;     ///< server announced a running game, snapshot not ready yet
		bool applyPending = false; ///< download finished; show the loading screen before applying
		bool applying = false;    ///< restore/loading phase in progress
		int32_t frameNum = -1;
		uint32_t compressedSize = 0;
		uint32_t crc32 = 0;
		std::vector<uint8_t> buffer;
		/// download progress as of the last emitted log line, in bytes
		uint32_t dlProgressLoggedBytes = 0;
		/// smoothed download speed for the progress overlay
		spring_time dlSampleTime;
		uint32_t dlSampleBytes = 0;
		float dlBytesPerSec = 0.0f;
		/// apply progress for the loading overlay
		float applyProgress = 0.0f;
		std::string applyStage;
		/// background download state, polled by PollMidgameSnapshot() and drawn
		/// by the midgame-join overlay
		std::shared_ptr<SnapshotHttpClient::SnapshotDownload> dl;
		/// set once the restored synced state (incl. LuaRules/LuaGaia VMs) has
		/// been applied; the joiner's own load then skips the fresh LuaRules/
		/// LuaGaia rebuild, which would otherwise consume gsRNG draws the
		/// provider only made once during its initial load
		bool applied = false;
	};
	MidgameSnapshotJoiner snapshotJoiner;

	std::string pendingMidgameSnapshotFile;
};


extern CGame* game;

#endif // _GAME_H

