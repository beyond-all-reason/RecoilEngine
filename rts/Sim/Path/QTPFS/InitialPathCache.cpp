/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "InitialPathCache.h"
#include "NodeLayer.h"
#include "Game/GameVersion.h"
#include "Map/MapInfo.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/Misc/YardmapStatusEffectsMap.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "System/FileSystem/FileSystem.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

#include <bit>
#include <cmath>
#include <filesystem>
#include <type_traits>
#include <zlib.h>

namespace QTPFS {
	static constexpr size_t maxBytes = 512u << 20;
	static constexpr uint32_t formatVersion = 2;

	// Replay splits in allocation order. This lets NodeLayer recreate the pool,
	// node IDs, coordinates and free list without serializing allocator state.
	struct InitialLayer {
		struct Node {
			float cost;
			uint32_t count;
			uint32_t exitOnly;
		};

		std::vector<uint32_t> splits;
		std::vector<Node> nodes;
		std::vector<INode::NeighbourPoints> edges;
		std::vector<SpeedBinType> squares;

		bool Capture(const NodeLayer& layer) {
			const unsigned roots = layer.GetRootNodeCount();
			const int count = layer.GetNodeCount();
			if (count != layer.GetMaxNodesAlloced() || count < int(roots) || (count - roots) % QTNODE_CHILD_COUNT != 0)
				return false;

			splits.resize((count - roots) / QTNODE_CHILD_COUNT, UINT32_MAX);
			nodes.reserve(count);
			for (unsigned i = 0; i < unsigned(count); ++i) {
				const auto& n = *layer.GetPoolNode(i);
				if (!n.IsLeaf()) {
					const unsigned start = n.GetChildBaseIndex() - roots;
					if (start % QTNODE_CHILD_COUNT != 0 || start / QTNODE_CHILD_COUNT >= splits.size())
						return false;
					splits[start / QTNODE_CHILD_COUNT] = i;
				}
				nodes.push_back({n.GetMoveCost(), uint32_t(n.GetNeighbours().size()), n.IsExitOnly()});
				for (const auto& edge: n.GetNeighbours())
					edges.push_back(edge);
			}

			squares.reserve(layer.mapSquareStatusCache.size() * NodeLayer::NODE_CACHE_SECTOR_SIZE);
			for (const auto& sector: layer.mapSquareStatusCache)
				for (const auto& square: sector)
					squares.push_back(square.bin);
			return true;
		}

		bool Valid(unsigned roots) const {
			// Each split consumes an existing leaf and creates exactly four children.
			std::vector<unsigned> sizes(nodes.size(), QTPFS_MAX_NODE_SIZE);
			unsigned next = roots;
			for (const unsigned parent: splits) {
				if (parent >= next || sizes[parent] < 2)
					return false;
				for (unsigned i = 0; i < QTNODE_CHILD_COUNT; ++i)
					sizes[next++] = sizes[parent] / 2;
				sizes[parent] = 0;
			}

			size_t remaining = edges.size();
			for (const auto& n: nodes) {
				if (!(n.cost > 0) || n.exitOnly > 1 || n.count > remaining)
					return false;
				remaining -= n.count;
			}
			for (const auto& e: edges) {
				if (e.nodeId < 0 || size_t(e.nodeId) >= nodes.size())
					return false;
			}
			return remaining == 0;
		}

		void Restore(NodeLayer& layer) const {
			// InitNodeLayer counted every root as open. Keep that invariant until
			// the leaf costs below tell us which of the final leaves are closed.
			for (const unsigned parent: splits) {
				auto* node = layer.GetPoolNode(parent);
				[[maybe_unused]] const bool split = node->Split(layer, node->GetDepth(), true);
				assert(split);
				layer.numOpenNodes += QTNODE_CHILD_COUNT;
			}

			size_t first = 0;
			for (size_t i = 0; i < nodes.size(); ++i) {
				auto& n = *layer.GetPoolNode(i);
				const auto& src = nodes[i];
				n.SetMoveCost(src.cost);
				if (n.IsLeaf() && n.AllSquaresImpassable()) {
					layer.DecreaseOpenNodeCounter();
					layer.IncreaseClosedNodeCounter();
				}
				if (src.exitOnly)
					n.index |= INode::EXIT_ONLY_MASK;
				if (src.count != 0)
					n.neighbours.assign(edges.begin() + first, edges.begin() + first + src.count);
				first += src.count;
			}

			size_t index = 0;
			for (auto& sector: layer.mapSquareStatusCache)
				for (auto& square: sector)
					square.bin = squares[index++];
		}
	};

	static bool ReadPathInputs(std::vector<uint32_t>& out) {
		const int w = mapDims.mapx, h = mapDims.mapy;
		if (size_t(w) * h > 4u * 1024 * 1024)
			return false;
		out.reserve(w * h * 2);
		out.push_back(w);
		out.push_back(h);
		out.push_back(moveDefHandler.GetCheckSum());
		auto add = [&](float f) { out.push_back(std::bit_cast<uint32_t>(f)); };
		const auto& rules = mapInfo->pfs.qtpfs_constants;
		out.push_back(rules.minNodeSizeX);
		out.push_back(rules.minNodeSizeZ);
		out.push_back(rules.maxNodeDepth);
		out.push_back(rules.numSpeedModBins);
		add(rules.minSpeedModVal);
		add(rules.maxSpeedModVal);
		// Include the effective speed multipliers at the time the layer is built.
		for (const auto& type: mapInfo->terrainTypes) {
			add(type.tankSpeed);
			add(type.kbotSpeed);
			add(type.hoverSpeed);
			add(type.shipSpeed);
		}
		const auto* heights = readMap->GetMaxHeightMapSynced();
		const auto* slopes = readMap->GetSlopeMapSynced();
		const auto* terrain = readMap->GetTypeMapSynced();
		for (int i = 0; i < mapDims.hmapx * mapDims.hmapy; ++i) {
			add(slopes[i]);
			out.push_back(terrain[i]);
		}
		const ObjectCollisionMapHelper yard;
		for (int i = 0; i < w * h; ++i) {
			if (!std::isfinite(heights[i]))
				return false;
			add(heights[i]);
			if (out.size() > 16u * 1024 * 1024)
				return false;
			const auto cell = groundBlockingObjectMap.GetCellUnsafeConst(i);
			if (cell.size() == 0 && !yard.IsExitOnlyAt(i % w, i / w))
				continue;
			// Object IDs vary with the seed. Tag occupied squares by position.
			out.push_back(0x7fc00000);
			out.push_back(i);
			out.push_back(yard.IsExitOnlyAt(i % w, i / w));
			out.push_back(cell.size());
			for (size_t j = 0; j < cell.size(); ++j) {
				const CSolidObject& ob = *cell[j];
				if (!ob.immobile || ob.moveDef != nullptr)
					return false;
				add(ob.pos.y);
				add(ob.height);
				add(ob.crushResistance);
				out.push_back(ob.IsInWater() | (ob.IsUnderWater()<<1) | (ob.crushable<<2) |
					(ob.IsBlocking()<<3) | (ob.pos.IsInBounds()<<4) |
					(ob.HasCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS)<<5));
			}
		}
		return true;
	}

	InitialPathCache::InitialPathCache() = default;
	InitialPathCache::~InitialPathCache() = default;

	bool InitialPathCache::Load(const sha512::raw_digest& map, const sha512::raw_digest& game, unsigned rootSize, unsigned count) {
		if (rootSize != QTPFS_MAX_NODE_SIZE || mapDims.mapx % rootSize != 0 || mapDims.mapy % rootSize != 0)
			return false;

		std::vector<uint32_t> inputs;
		if (!ReadPathInputs(inputs))
			return false;
		roots = (mapDims.mapx / rootSize) * (mapDims.mapy / rootSize);
		inputs.insert(inputs.end(), {formatVersion, count, roots, rootSize, sizeof(InitialLayer::Node),
			sizeof(INode::NeighbourPoints), sizeof(NodeLayer::NodeSpeedBinCache), POOL_TOTAL_SIZE});
		inputs.insert(inputs.end(), map.begin(), map.end());
		inputs.insert(inputs.end(), game.begin(), game.end());
		const auto& version = SpringVersion::GetFull();
		inputs.insert(inputs.end(), version.begin(), version.end());
		inputs.push_back(version.size());
		sha512::calc_digest(reinterpret_cast<const uint8_t*>(inputs.data()), inputs.size() * sizeof(uint32_t), key.data());

		// FileSystem::GetCacheDir() is relative to the engine write directory.
		// The short names select a slot. The full input digest validates it.
		const char sep = FileSystem::GetNativePathSeparator();
		file = FileSystem::GetCacheDir() + sep + "paths" + sep + "qtpfs-" +
			sha512::dump_digest(map).substr(0, 16) + "-" + sha512::dump_digest(game).substr(0, 16) + ".gz";
		snapshots.resize(count);
		if (Read())
			return true;

		snapshots.clear();
		return false;
	}

	void InitialPathCache::Restore(unsigned index, NodeLayer& layer) {
		snapshots[index].Restore(layer);
		snapshots[index] = {};
	}

	bool InitialPathCache::Save(const std::vector<NodeLayer>& layers) {
		if (file.empty())
			return false;
		bool saved = false;
		try {
			saved = FileSystem::CreateDirectory(FileSystem::GetDirectory(file)) && Write(layers);
		} catch (const std::filesystem::filesystem_error& e) {
			LOG_L(L_WARNING, "[QTPFS] Cannot create cache directory: %s", e.what());
		}
		LOG("[QTPFS] Initial cache miss, %s", saved ? "saved" : "not saved");
		return saved;
	}

	// Native fixed-width records only. Check bounds before allocation and
	// validate every layer and the file CRC before touching live state.
	struct CacheStream {
		gzFile fp;
		bool writing;
		size_t remaining = maxBytes;

		template<typename T>
		bool Transfer(T* ptr, size_t count) {
			static_assert(std::is_trivially_copyable_v<T>);
			if (count > remaining / sizeof(T))
				return false;
			if (count == 0)
				return true;
			const int bytes = int(sizeof(T) * count);
			if ((writing ? gzwrite(fp, ptr, bytes) : gzread(fp, ptr, bytes)) != bytes)
				return false;
			remaining -= bytes;
			return true;
		}

		template<typename T>
		bool Vector(std::vector<T>& data, size_t count) {
			if (count > remaining / sizeof(T))
				return false;
			if (!writing)
				data.resize(count);
			return data.size() == count && Transfer(data.data(), count);
		}

		bool Layer(InitialLayer& l, unsigned roots) {
			uint32_t header[] = {uint32_t(l.nodes.size()), uint32_t(l.edges.size())};
			if (!Transfer(header, 2) || header[0] < roots || header[0] > POOL_TOTAL_SIZE ||
				(header[0] - roots) % QTNODE_CHILD_COUNT != 0 || header[1] > 16ull * header[0])
				return false;
			return Vector(l.splits, (header[0] - roots) / QTNODE_CHILD_COUNT) &&
				Vector(l.nodes, header[0]) && Vector(l.edges, header[1]) &&
				Vector(l.squares, size_t(mapDims.mapx) * mapDims.mapy) && l.Valid(roots);
		}
	};

	bool InitialPathCache::Read() {
		std::error_code ec;
		if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(file, ec)))
			return false;

		gzFile fp = gzopen(file.c_str(), "rb");
		if (fp == nullptr)
			return false;

		CacheStream in{fp, false};
		sha512::raw_digest stored;
		bool ok = !gzdirect(fp) && in.Transfer(stored.data(), stored.size()) && stored == key;
		for (auto& layer: snapshots) {
			if (!ok)
				break;
			ok = in.Layer(layer, roots);
		}
		// Read through the gzip trailer to check its CRC and reject truncated data.
		uint8_t extra;
		ok = ok && gzread(fp, &extra, 1) == 0 && gzeof(fp);
		return gzclose(fp) == Z_OK && ok;
	}

	bool InitialPathCache::Write(const std::vector<NodeLayer>& layers) {
		// Exclusive creation and same-directory rename keep concurrent starts
		// from observing partial files, even if both processes miss.
		const std::string temp = file + "." + std::to_string(spring_gettime().toNanoSecsi()) + ".tmp";
		gzFile fp = gzopen(temp.c_str(), "wb1x");
		if (fp == nullptr)
			return false;

		CacheStream out{fp, true};
		bool ok = out.Transfer(key.data(), key.size());
		for (const auto& layer: layers) {
			InitialLayer snapshot;
			if (!ok || !snapshot.Capture(layer) || !out.Layer(snapshot, roots)) {
				ok = false;
				break;
			}
		}
		if (gzclose(fp) == Z_OK && ok) {
			std::error_code ec;
			std::filesystem::rename(temp, file, ec);
			if (!ec)
				return true;
		}
		FileSystem::Remove(temp);
		return false;
	}
}
