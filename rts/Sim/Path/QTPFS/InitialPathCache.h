/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include <string>
#include <vector>

#include "System/Sync/SHA512.hpp"

namespace QTPFS {
	struct InitialLayer;
	struct NodeLayer;

	// A disposable snapshot of the initial tree for one map and game.
	class InitialPathCache {
	public:
		InitialPathCache();
		~InitialPathCache();

		bool Load(const sha512::raw_digest& map, const sha512::raw_digest& game, unsigned rootSize, unsigned count);
		void Restore(unsigned index, NodeLayer& layer);
		bool Save(const std::vector<NodeLayer>& layers);
		void Prune(unsigned maxMiB) const;
		const std::string& GetFile() const { return file; }

	private:
		bool Read();
		bool Write(const std::vector<NodeLayer>& layers);

		sha512::raw_digest key = {};
		std::string file;
		unsigned roots = 0;
		std::vector<InitialLayer> snapshots;
	};
}
