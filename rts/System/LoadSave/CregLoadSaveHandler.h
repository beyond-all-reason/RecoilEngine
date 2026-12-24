/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef CREG_LOAD_SAVE_HANDLER_H
#define CREG_LOAD_SAVE_HANDLER_H

#include <string>
#include <sstream>
#include "LoadSaveHandler.h"

class CCregLoadSaveHandler : public ILoadSaveHandler
{
public:
	CCregLoadSaveHandler();
	~CCregLoadSaveHandler();

	bool LoadGameStartInfo(const std::string& path) override;
	void LoadGame() override;
	void LoadAIData() override;
	void PostLoad() override;
	void SaveGame(const std::string& path) override;
	bool IsMidgameSnapshot() const override { return midgameSnapshot; }

	// midgame join snapshot: in-memory savegame taken at a frame boundary
	// by a client running the sim, streamed to a joining client.
	// must be called on the sim thread right after a SimFrame() call.
	void SerializeMidgameSnapshot(std::stringstream& oss);

	// applies a midgame snapshot to a freshly loaded game (map loaded,
	// sim still at pre-simframe state). re-asserts the local player's
	// identity, which the snapshot (taken by another client) overwrites.
	void LoadMidgameSnapshot(std::stringstream& iss);

protected:
	// serialization core shared by .ssf save files and midgame join snapshots:
	// header strings, ECS components, Lua state, creg game state
	void SerializeGameStateCore(std::stringstream& oss);

	std::stringstream iss;
	bool midgameSnapshot = false;
};

#endif // CREG_LOAD_SAVE_HANDLER_H
