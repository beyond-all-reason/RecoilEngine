/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "PathManager.h"

#include <cassert>
#include <istream>
#include <ostream>
#include <sstream>
#include <vector>

#include "Components/Path.h"
#include "Components/PathSpeedModInfo.h"
#include "Components/RemoveDeadPaths.h"
#include "Components/SyncUpdatedPaths.h"
#include "PathCache.h"
#include "PathSearch.h"
#include "PathSerialize.h"
#include "Registry.h"
#include "Utils/DestroyEntityUtils.h"
#include "Utils/SyncUpdatedPathsSystemUtils.h"

#include "System/Ecs/Utils/SystemGlobalUtils.h"
#include "System/Exceptions.h"
#include "System/HashSpec.h"
#include "System/SpringHash.h"
#include "System/Threading/ThreadPool.h"

namespace QTPFS {

// --------------------------------------------------------------------
// Per-entity component bit-mask (used alongside the per-storage dumps to
// validate that the restored entity store matches expectations; the actual
// component data is stored per-storage to preserve EnTT packed order).
// --------------------------------------------------------------------
enum : std::uint32_t {
	CB_IPath                          = 1u << 0,
	CB_UnsyncedIPath                  = 1u << 1,
	CB_ExternallyManagedSyncedIPath   = 1u << 2,
	CB_SearchModeIPath                = 1u << 3,
	CB_SharedPathChain                = 1u << 4,
	CB_PartialSharedPathChain         = 1u << 5,
	CB_PathIsTemp                     = 1u << 6,
	CB_PathIsDirty                    = 1u << 7,
	CB_PathIsToBeUpdated              = 1u << 8,
	CB_PathUpdatedCounterIncrease     = 1u << 9,
	CB_ProcessPath                    = 1u << 10,
	CB_PathRequeueSearch              = 1u << 11,
	CB_PathDelayedDelete              = 1u << 12,
	CB_PathSearchRef                  = 1u << 13,
	CB_NodeLayerSpeedInfoSweep        = 1u << 14,
	CB_RemoveDeadPathsComponent       = 1u << 15,
	CB_PathSpeedModInfoSystemComponent = 1u << 16,
	CB_SyncUpdatedPathsComponent      = 1u << 17,
	CB_PathSearch                     = 1u << 18,
	CB_UnsyncedPathSearch             = 1u << 19,
	CB_ExternallyManagedPathSearch    = 1u << 20,
};

// --------------------------------------------------------------------
// Per-storage serialization helpers.
//
// Component storages are serialized one type at a time, in forward packed
// order (the order the components were emplaced).  Restoring them in the
// same order reproduces the provider's EnTT storage layout exactly, which
// in turn means views/groups iterate in the identical order on the joiner.
// This is required because some QTPFS logic (path search sharing) depends
// on entity iteration order.
// --------------------------------------------------------------------
template<typename T, typename WriteComp>
static void WriteStorage(std::ostream& os, WriteComp&& wc) {
	auto view = registry.view<T>();
	ser::WriteVal<std::uint64_t>(os, view.size());
	for (auto e : view) {
		ser::WriteVal(os, entt::to_integral(e));
		wc(os, view.template get<T>(e));
	}
}

// VOID components have no data: only the entity list is written.
template<typename T>
static void WriteVoidStorage(std::ostream& os) {
	auto view = registry.view<T>();
	ser::WriteVal<std::uint64_t>(os, view.size());
	for (auto e : view)
		ser::WriteVal(os, entt::to_integral(e));
}

template<typename T, typename ReadComp>
static void ReadStorage(std::istream& is, ReadComp&& rc) {
	const std::uint64_t count = ser::ReadVal<std::uint64_t>(is);
	for (std::uint64_t i = 0; i < count; i++) {
		auto e = static_cast<entity>(ser::ReadVal<std::int32_t>(is));
		auto& comp = registry.emplace<T>(e);
		rc(is, comp);
	}
}

template<typename T>
static void ReadVoidStorage(std::istream& is) {
	const std::uint64_t count = ser::ReadVal<std::uint64_t>(is);
	for (std::uint64_t i = 0; i < count; i++) {
		auto e = static_cast<entity>(ser::ReadVal<std::int32_t>(is));
		registry.emplace<T>(e);
	}
}

// The three search component types share the same base serialization; this
// is applied to each concrete type (possibly-empty storages).
static void WriteSearchStorage(std::ostream& os, const PathSearch& ps) {
	using namespace ser;

	WriteVal(os, ps.GetID());
	WriteVal(os, ps.GetTeam());
	WriteVal(os, ps.GetPathType());
	WriteVal(os, ps.GetGoalDistance());
	WriteVal(os, ps.synced);
	WriteVal(os, ps.rawPathCheck);
	WriteVal(os, ps.pathRequestWaiting);
	WriteVal(os, ps.allowPartialSearch);
	WriteVal(os, ps.tryPathRepair);
	WriteVal(os, ps.rejectPartialSearch);
	WriteVal(os, ps.doPartialSearch);
	WriteVal(os, ps.initialized);
	WriteVal(os, entt::to_integral(ps.fullSharedPathHead));
	WriteVal(os, entt::to_integral(ps.partSharedPathHead));
}

static void ReadSearchStorage(std::istream& is, PathSearch& ps) {
	using namespace ser;

	ps.SetID(ReadVal<unsigned int>(is));
	ps.SetTeam(ReadVal<unsigned int>(is));
	ps.SetPathType(ReadVal<int>(is));
	ps.SetGoalDistance(ReadVal<float>(is));
	ps.synced = ReadVal<bool>(is);
	ps.rawPathCheck = ReadVal<bool>(is);
	ps.pathRequestWaiting = ReadVal<bool>(is);
	ps.allowPartialSearch = ReadVal<bool>(is);
	ps.tryPathRepair = ReadVal<bool>(is);
	ps.rejectPartialSearch = ReadVal<bool>(is);
	ps.doPartialSearch = ReadVal<bool>(is);
	ps.initialized = ReadVal<bool>(is);
	ps.fullSharedPathHead = static_cast<entity>(ReadVal<std::int32_t>(is));
	ps.partSharedPathHead = static_cast<entity>(ReadVal<std::int32_t>(is));

	// In-flight searches are finished+destroyed before serialization, so the
	// only searches left in the snapshot are freshly-requeued ones (they will
	// be re-initialized by the next ExecuteQueuedSearches pass).
	assert(!ps.initialized);
}

// --------------------------------------------------------------------
// State-dump checksum helpers (non-mutating).  These reproduce, section by
// section, the exact byte stream SerializeMidgameState would emit, but hash it
// into a per-section uint32 instead of storing it.  A host/joiner state dump
// can then be compared to locate any QTPFS divergence (see DumpState.cpp).
// --------------------------------------------------------------------
// Hash the exact byte stream a write-fn produces into a single uint32.  The
// bytes are collected into an in-memory string (the real serializer writes the
// same bytes to a file) and hashed once with spring::LiteHash.
template<typename WriteFn>
static std::uint32_t SectionChecksum(WriteFn&& writeFn) {
	std::ostringstream ss;
	writeFn(ss);
	const std::string& data = ss.str();
	return spring::LiteHash(data.data(), static_cast<unsigned>(data.size()));
}

// Hash a component storage the same way WriteStorage serializes it (forward
// packed order: count, then per-entity id + component bytes).
template<typename T, typename WriteComp>
static std::uint32_t StorageChecksum(WriteComp&& wc) {
	return SectionChecksum([&](std::ostream& s) {
		auto view = registry.view<T>();
		ser::WriteVal<std::uint64_t>(s, view.size());
		for (auto e : view) {
			ser::WriteVal(s, entt::to_integral(e));
			wc(s, view.template get<T>(e));
		}
	});
}

// VOID components carry no data: hash the count + entity list only.
template<typename T>
static std::uint32_t VoidStorageChecksum() {
	return SectionChecksum([&](std::ostream& s) {
		auto view = registry.view<T>();
		ser::WriteVal<std::uint64_t>(s, view.size());
		for (auto e : view)
			ser::WriteVal(s, entt::to_integral(e));
	});
}

// --------------------------------------------------------------------
// Serialization
// --------------------------------------------------------------------
void PathManager::SerializeMidgameState(std::ostream& os) {
	using namespace ser;

	// ------------------------------------------------------------------
	// Finish any in-flight background searches so the serialized registry is
	// quiescent.  This performs exactly the same operations SyncUpdatedPaths
	// System::Update would run at the start of the next frame, so no synced
	// outcome changes; it just moves them forward into the serialization
	// hitch.  Doing this here (rather than trying to serialize raw search
	// state) avoids (a) racing the background threads that may still be
	// writing search results and (b) serializing non-trivial search internals.
	// ------------------------------------------------------------------
	{
		auto& syncComp = systemGlobals.GetSystemComponent<SyncUpdatedPathsComponent>();
		if (syncComp.backgroundTask) {
			wait_for_mt_background(syncComp.backgroundTask);
			syncComp.backgroundTask.reset();
		}

		auto pathSearchView = registry.group<PathSearch, ProcessPath>();
		for (auto searchEntity : pathSearchView) {
			assert(registry.valid(searchEntity));
			assert(registry.all_of<PathSearch>(searchEntity));

			PathSearch* search = &pathSearchView.get<PathSearch>(searchEntity);
			FinishPathSearch(this, search);

			if (registry.valid(searchEntity))
				DestroyPathSearchEntity(searchEntity);
		}
	}

	WriteVal(os, PFS_MAGIC);
	WriteVal(os, PFS_VERSION);

	// Scalar state
	WriteVal(os, searchStateOffset);
	WriteVal(os, numPathRequests);
	WriteVal(os, pfsCheckSum);
	WriteVal(os, deadPathsToUpdatePerFrame);
	WriteVal(os, recalcDeadPathUpdateRateOnFrame);
	WriteVal(os, refreshDirtyPathRateFrame);
	WriteVal(os, updateDirtyPathRate);
	WriteVal(os, updateDirtyPathRemainder);
	WriteVal(os, rootSize);
	WriteVal(os, entt::to_integral(systemEntity));

	// Node layers
	WriteVal<std::uint64_t>(os, nodeLayers.size());
	for (const auto& layer : nodeLayers)
		layer.SerializeState(os);

	// Damage track
	WriteVal(os, nodeLayersMapDamageTrack.width);
	WriteVal(os, nodeLayersMapDamageTrack.height);
	WriteVal(os, nodeLayersMapDamageTrack.cellSize);
	WriteVal<std::uint64_t>(os, nodeLayersMapDamageTrack.mapChangeTrackers.size());
	for (const auto& ct : nodeLayersMapDamageTrack.mapChangeTrackers) {
		WriteVal<std::uint64_t>(os, ct.damageMap.size());
		for (size_t i = 0; i < ct.damageMap.size(); i++)
			WriteVal<std::uint8_t>(os, ct.damageMap[i] ? 1 : 0);
		WriteVal<std::uint64_t>(os, ct.damageQueue.size());
		for (const auto& v : ct.damageQueue)
			WriteVal(os, v);
	}

	// Update priority order
	WriteVal<std::uint64_t>(os, nodeLayerUpdatePriorityOrder.size());
	for (const auto v : nodeLayerUpdatePriorityOrder)
		WriteVal(os, v);

	// Path cache dirty paths
	WriteVal<std::uint64_t>(os, pathCache.dirtyPaths.size());
	for (const auto& layerDirty : pathCache.dirtyPaths) {
		WriteVal<std::uint64_t>(os, layerDirty.size());
		for (const auto& dp : layerDirty) {
			WriteVal(os, entt::to_integral(dp.pathEntity));
			WriteVal(os, dp.autoRepathTrigger);
			WriteVal(os, dp.nodesAreCleanFromNodeId);
			WriteVal(os, dp.clearSharing);
			WriteVal(os, dp.clearPath);
		}
	}

	// Shared path maps
	WriteVal<std::uint64_t>(os, sharedPaths.size());
	for (const auto& [hash, e] : sharedPaths) {
		WriteVal(os, hash);
		WriteVal(os, entt::to_integral(e));
	}
	WriteVal<std::uint64_t>(os, partialSharedPaths.size());
	for (const auto& [hash, e] : partialSharedPaths) {
		WriteVal(os, hash);
		WriteVal(os, entt::to_integral(e));
	}

	// ------------------------------------------------------------------
	// Registry entity store.  Writing the raw `entities` vector (including
	// tombstones) and the free-list head means `registry.assign` on the
	// joiner restores the exact provider entity store; subsequent create()
	// calls then recycle identical entity ids (essential: a stray requeued
	// search must own the same ids on both sides).
	// ------------------------------------------------------------------
	WriteVal<std::uint64_t>(os, registry.size());
	{
		const auto* store = registry.data();
		for (std::size_t i = 0; i < registry.size(); i++)
			WriteVal(os, entt::to_integral(store[i]));
	}
	WriteVal(os, entt::to_integral(registry.released()));

	// ------------------------------------------------------------------
	// Per-component storages (forward packed order).  The order these types
	// are written must stay in sync with the reader below.
	// ------------------------------------------------------------------
	WriteStorage<IPath>(os, [](std::ostream& stream, const IPath& p) {
		p.SerializeState(stream);
	});
	WriteStorage<UnsyncedIPath>(os, [](std::ostream& stream, const UnsyncedIPath& p) {
		p.SerializeState(stream);
	});
	WriteStorage<ExternallyManagedSyncedIPath>(os, [](std::ostream& stream, const ExternallyManagedSyncedIPath& p) {
		p.SerializeState(stream);
	});
	WriteStorage<SearchModeIPath>(os, [](std::ostream& stream, const SearchModeIPath& p) {
		p.SerializeState(stream);
	});

	WriteStorage<SharedPathChain>(os, [](std::ostream& stream, const SharedPathChain& c) {
		WriteVal(stream, entt::to_integral(c.prev));
		WriteVal(stream, entt::to_integral(c.next));
	});
	WriteStorage<PartialSharedPathChain>(os, [](std::ostream& stream, const PartialSharedPathChain& c) {
		WriteVal(stream, entt::to_integral(c.prev));
		WriteVal(stream, entt::to_integral(c.next));
	});

	// VOID components: entity list only
	WriteVoidStorage<PathIsTemp>(os);
	WriteVoidStorage<PathIsDirty>(os);
	WriteVoidStorage<PathIsToBeUpdated>(os);
	WriteVoidStorage<PathUpdatedCounterIncrease>(os);
	WriteVoidStorage<ProcessPath>(os);

	WriteStorage<PathRequeueSearch>(os, [](std::ostream& stream, const PathRequeueSearch& c) {
		WriteVal(stream, c.value);
	});
	WriteStorage<PathDelayedDelete>(os, [](std::ostream& stream, const PathDelayedDelete& c) {
		WriteVal(stream, c.value);
	});
	WriteStorage<PathSearchRef>(os, [](std::ostream& stream, const PathSearchRef& c) {
		WriteVal(stream, entt::to_integral(c.value));
	});

	WriteStorage<NodeLayerSpeedInfoSweep>(os, [](std::ostream& stream, const NodeLayerSpeedInfoSweep& sw) {
		WriteVal(stream, sw.updateMaxNodes);
		WriteVal(stream, sw.updateCurMaxSpeed);
		WriteVal(stream, sw.updateCurSumSpeed);
		WriteVal(stream, sw.updateNumLeafNodes);
		WriteVal(stream, sw.layerNum);
		WriteVal(stream, sw.updateInProgress);
	});
	WriteStorage<RemoveDeadPathsComponent>(os, [](std::ostream& stream, const RemoveDeadPathsComponent& c) {
		WriteVal(stream, c.refreshRate);
		WriteVal(stream, c.refreshOffset);
		WriteVal(stream, c.deleteAll);
	});
	WriteStorage<PathSpeedModInfoSystemComponent>(os, [](std::ostream& stream, const PathSpeedModInfoSystemComponent& c) {
		for (const auto& psi : c.relSpeedModinfos) {
			WriteVal(stream, psi.mean);
			WriteVal(stream, psi.max);
		}
		WriteVal(stream, c.refreshTimeInFrames);
		WriteVal(stream, c.startRefreshOnFrame);
		WriteVal(stream, c.refeshDelayInFrames);
		WriteVal(stream, c.state);
	});
	WriteStorage<SyncUpdatedPathsComponent>(os, [](std::ostream&, const SyncUpdatedPathsComponent&) {
		// backgroundTask was drained+reset above; restored as null.
	});

	WriteStorage<PathSearch>(os, [](std::ostream& stream, const PathSearch& ps) {
		WriteSearchStorage(stream, ps);
	});
	WriteStorage<UnsyncedPathSearch>(os, [](std::ostream& stream, const UnsyncedPathSearch& ps) {
		WriteSearchStorage(stream, ps);
	});
	WriteStorage<ExternallyManagedPathSearch>(os, [](std::ostream& stream, const ExternallyManagedPathSearch& ps) {
		WriteSearchStorage(stream, ps);
	});
}

// --------------------------------------------------------------------
// Deserialization
// --------------------------------------------------------------------
void PathManager::DeserializeMidgameState(std::istream& is) {
	using namespace ser;

	const std::uint32_t magic = ReadVal<std::uint32_t>(is);
	const std::uint32_t version = ReadVal<std::uint32_t>(is);

	if (magic != PFS_MAGIC)
		throw content_error("[QTPFS::PathManager] bad PFS blob magic");
	if (version != PFS_VERSION)
		throw content_error("[QTPFS::PathManager] unsupported PFS blob version " + std::to_string(version));

	// Scalar state
	searchStateOffset = ReadVal<unsigned int>(is);
	numPathRequests = ReadVal<unsigned int>(is);
	pfsCheckSum = ReadVal<std::uint32_t>(is);
	deadPathsToUpdatePerFrame = ReadVal<int>(is);
	recalcDeadPathUpdateRateOnFrame = ReadVal<int>(is);
	refreshDirtyPathRateFrame = ReadVal<std::int32_t>(is);
	updateDirtyPathRate = ReadVal<std::int32_t>(is);
	updateDirtyPathRemainder = ReadVal<std::int32_t>(is);
	rootSize = ReadVal<int>(is);
	systemEntity = static_cast<entity>(ReadVal<std::int32_t>(is));

	// Node layers (must match provider's moveDef count)
	const std::uint64_t numLayers = ReadVal<std::uint64_t>(is);
	assert(numLayers == nodeLayers.size());
	for (auto& layer : nodeLayers)
		layer.DeserializeState(is);

	// Damage track
	nodeLayersMapDamageTrack.width = ReadVal<int>(is);
	nodeLayersMapDamageTrack.height = ReadVal<int>(is);
	nodeLayersMapDamageTrack.cellSize = ReadVal<int>(is);
	const std::uint64_t numTrackers = ReadVal<std::uint64_t>(is);
	nodeLayersMapDamageTrack.mapChangeTrackers.resize(numTrackers);
	for (auto& ct : nodeLayersMapDamageTrack.mapChangeTrackers) {
		const std::uint64_t mapSize = ReadVal<std::uint64_t>(is);
		ct.damageMap.resize(mapSize);
		for (size_t i = 0; i < mapSize; i++)
			ct.damageMap[i] = (ReadVal<std::uint8_t>(is) != 0);
		const std::uint64_t queueSize = ReadVal<std::uint64_t>(is);
		ct.damageQueue.resize(queueSize);
		for (auto& v : ct.damageQueue)
			v = ReadVal<int>(is);
	}

	// Update priority order
	const std::uint64_t prioritySize = ReadVal<std::uint64_t>(is);
	nodeLayerUpdatePriorityOrder.resize(prioritySize);
	for (auto& v : nodeLayerUpdatePriorityOrder)
		v = ReadVal<unsigned char>(is);

	// Path cache dirty paths
	const std::uint64_t numDirtyLayers = ReadVal<std::uint64_t>(is);
	pathCache.dirtyPaths.resize(numDirtyLayers);
	for (auto& layerDirty : pathCache.dirtyPaths) {
		const std::uint64_t numDirty = ReadVal<std::uint64_t>(is);
		layerDirty.resize(numDirty);
		for (auto& dp : layerDirty) {
			dp.pathEntity = static_cast<entity>(ReadVal<std::int32_t>(is));
			dp.autoRepathTrigger = ReadVal<int>(is);
			dp.nodesAreCleanFromNodeId = ReadVal<int>(is);
			dp.clearSharing = ReadVal<bool>(is);
			dp.clearPath = ReadVal<bool>(is);
		}
	}

	// Shared path maps
	sharedPaths.clear();
	{
		const std::uint64_t count = ReadVal<std::uint64_t>(is);
		for (std::uint64_t i = 0; i < count; i++) {
			auto hash = ReadVal<PathHashType>(is);
			auto e = static_cast<entity>(ReadVal<std::int32_t>(is));
			sharedPaths[hash] = e;
		}
	}
	partialSharedPaths.clear();
	{
		const std::uint64_t count = ReadVal<std::uint64_t>(is);
		for (std::uint64_t i = 0; i < count; i++) {
			auto hash = ReadVal<PathHashType>(is);
			auto e = static_cast<entity>(ReadVal<std::int32_t>(is));
			partialSharedPaths[hash] = e;
		}
	}

	// ------------------------------------------------------------------
	// Registry entity store.  Replace the joiner's own entity store (built
	// during its normal Init) with the provider's exact store: raw entity
	// values (including destroyed/tombstone slots) + free-list head.  After
	// this, create() recycles the same ids as the provider.
	// ------------------------------------------------------------------
	{
		const std::uint64_t storeSize = ReadVal<std::uint64_t>(is);
		std::vector<std::int32_t> store(storeSize);
		for (auto& raw : store)
			raw = ReadVal<std::int32_t>(is);
		const std::int32_t freeListHead = ReadVal<std::int32_t>(is);

		// assign() requires a registry with no alive entities.
		std::vector<std::int32_t> oldEntities;
		registry.each([&](entity e) {
			oldEntities.push_back(entt::to_integral(e));
		});
		for (auto raw : oldEntities) {
			auto e = static_cast<entity>(raw);
			if (registry.valid(e))
				registry.destroy(e);
		}

		registry.assign(store.begin(), store.end(), static_cast<entity>(freeListHead));
	}

	// ------------------------------------------------------------------
	// Per-component storages, in the same order written by the serializer.
	// ------------------------------------------------------------------
	ReadStorage<IPath>(is, [](std::istream& stream, IPath& p) {
		p.DeserializeState(stream);
	});
	ReadStorage<UnsyncedIPath>(is, [](std::istream& stream, UnsyncedIPath& p) {
		p.DeserializeState(stream);
	});
	ReadStorage<ExternallyManagedSyncedIPath>(is, [](std::istream& stream, ExternallyManagedSyncedIPath& p) {
		p.DeserializeState(stream);
	});
	ReadStorage<SearchModeIPath>(is, [](std::istream& stream, SearchModeIPath& p) {
		p.DeserializeState(stream);
	});

	ReadStorage<SharedPathChain>(is, [](std::istream& stream, SharedPathChain& c) {
		c.prev = static_cast<entity>(ReadVal<std::int32_t>(stream));
		c.next = static_cast<entity>(ReadVal<std::int32_t>(stream));
	});
	ReadStorage<PartialSharedPathChain>(is, [](std::istream& stream, PartialSharedPathChain& c) {
		c.prev = static_cast<entity>(ReadVal<std::int32_t>(stream));
		c.next = static_cast<entity>(ReadVal<std::int32_t>(stream));
	});

	// VOID components: entity list only
	ReadVoidStorage<PathIsTemp>(is);
	ReadVoidStorage<PathIsDirty>(is);
	ReadVoidStorage<PathIsToBeUpdated>(is);
	ReadVoidStorage<PathUpdatedCounterIncrease>(is);
	ReadVoidStorage<ProcessPath>(is);

	ReadStorage<PathRequeueSearch>(is, [](std::istream& stream, PathRequeueSearch& c) {
		c.value = ReadVal<bool>(stream);
	});
	ReadStorage<PathDelayedDelete>(is, [](std::istream& stream, PathDelayedDelete& c) {
		c.value = ReadVal<int>(stream);
	});
	ReadStorage<PathSearchRef>(is, [](std::istream& stream, PathSearchRef& c) {
		c.value = static_cast<entity>(ReadVal<std::int32_t>(stream));
	});

	ReadStorage<NodeLayerSpeedInfoSweep>(is, [](std::istream& stream, NodeLayerSpeedInfoSweep& sw) {
		sw.updateMaxNodes = ReadVal<int>(stream);
		sw.updateCurMaxSpeed = ReadVal<float>(stream);
		sw.updateCurSumSpeed = ReadVal<float>(stream);
		sw.updateNumLeafNodes = ReadVal<float>(stream);
		sw.layerNum = ReadVal<int>(stream);
		sw.updateInProgress = ReadVal<bool>(stream);
	});
	ReadStorage<RemoveDeadPathsComponent>(is, [](std::istream& stream, RemoveDeadPathsComponent& c) {
		c.refreshRate = ReadVal<int>(stream);
		c.refreshOffset = ReadVal<int>(stream);
		c.deleteAll = ReadVal<bool>(stream);
	});
	ReadStorage<PathSpeedModInfoSystemComponent>(is, [](std::istream& stream, PathSpeedModInfoSystemComponent& c) {
		for (auto& psi : c.relSpeedModinfos) {
			psi.mean = ReadVal<float>(stream);
			psi.max = ReadVal<float>(stream);
		}
		c.refreshTimeInFrames = ReadVal<int>(stream);
		c.startRefreshOnFrame = ReadVal<int>(stream);
		c.refeshDelayInFrames = ReadVal<int>(stream);
		c.state = ReadVal<int>(stream);
	});
	ReadStorage<SyncUpdatedPathsComponent>(is, [](std::istream&, SyncUpdatedPathsComponent&) {
		// backgroundTask stays null (the provider drained it before writing).
	});

	ReadStorage<PathSearch>(is, [](std::istream& stream, PathSearch& ps) {
		ReadSearchStorage(stream, ps);
	});
	ReadStorage<UnsyncedPathSearch>(is, [](std::istream& stream, UnsyncedPathSearch& ps) {
		ReadSearchStorage(stream, ps);
	});
	ReadStorage<ExternallyManagedPathSearch>(is, [](std::istream& stream, ExternallyManagedPathSearch& ps) {
		ReadSearchStorage(stream, ps);
	});
}

// --------------------------------------------------------------------
// State-dump checksums (non-mutating).
//
// Mirrors the section order of SerializeMidgameState exactly, but instead of
// finishing in-flight searches and writing the bytes to a real stream, each
// section is hashed into a uint32 and printed.  This lets a host/joiner state
// dump be diffed to locate the first QTPFS section that diverges.  It must
// NOT mutate any pathfinder state (no search drain/finish).
// --------------------------------------------------------------------
void PathManager::DumpStateChecksums(std::ostream& os) {
	using namespace ser;

	std::uint32_t overall = 0xfade1eaf;
	auto tap = [&](const char* name, std::uint32_t cs) {
		os << "  qtpfs " << name << ": " << cs << "\n";
		overall = spring::hash_combine(cs, overall);
	};

	// Scalar state
	tap("scalars", SectionChecksum([&](std::ostream& s) {
		WriteVal(s, searchStateOffset);
		WriteVal(s, numPathRequests);
		WriteVal(s, pfsCheckSum);
		WriteVal(s, deadPathsToUpdatePerFrame);
		WriteVal(s, recalcDeadPathUpdateRateOnFrame);
		WriteVal(s, refreshDirtyPathRateFrame);
		WriteVal(s, updateDirtyPathRate);
		WriteVal(s, updateDirtyPathRemainder);
		WriteVal(s, rootSize);
		WriteVal(s, entt::to_integral(systemEntity));
	}));

	// Node layers
	tap("nodeLayers", SectionChecksum([&](std::ostream& s) {
		WriteVal<std::uint64_t>(s, nodeLayers.size());
		for (const auto& layer : nodeLayers)
			layer.SerializeState(s);
	}));

	// Damage track
	tap("damageTrack", SectionChecksum([&](std::ostream& s) {
		WriteVal(s, nodeLayersMapDamageTrack.width);
		WriteVal(s, nodeLayersMapDamageTrack.height);
		WriteVal(s, nodeLayersMapDamageTrack.cellSize);
		WriteVal<std::uint64_t>(s, nodeLayersMapDamageTrack.mapChangeTrackers.size());
		for (const auto& ct : nodeLayersMapDamageTrack.mapChangeTrackers) {
			WriteVal<std::uint64_t>(s, ct.damageMap.size());
			for (size_t i = 0; i < ct.damageMap.size(); i++)
				WriteVal<std::uint8_t>(s, ct.damageMap[i] ? 1 : 0);
			WriteVal<std::uint64_t>(s, ct.damageQueue.size());
			for (const auto& v : ct.damageQueue)
				WriteVal(s, v);
		}
	}));

	// Update priority order
	tap("priorityOrder", SectionChecksum([&](std::ostream& s) {
		WriteVal<std::uint64_t>(s, nodeLayerUpdatePriorityOrder.size());
		for (const auto v : nodeLayerUpdatePriorityOrder)
			WriteVal(s, v);
	}));

	// Path cache dirty paths
	tap("dirtyPaths", SectionChecksum([&](std::ostream& s) {
		WriteVal<std::uint64_t>(s, pathCache.dirtyPaths.size());
		for (const auto& layerDirty : pathCache.dirtyPaths) {
			WriteVal<std::uint64_t>(s, layerDirty.size());
			for (const auto& dp : layerDirty) {
				WriteVal(s, entt::to_integral(dp.pathEntity));
				WriteVal(s, dp.autoRepathTrigger);
				WriteVal(s, dp.nodesAreCleanFromNodeId);
				WriteVal(s, dp.clearSharing);
				WriteVal(s, dp.clearPath);
			}
		}
	}));

	// Shared path maps
	tap("sharedPaths", SectionChecksum([&](std::ostream& s) {
		WriteVal<std::uint64_t>(s, sharedPaths.size());
		for (const auto& [hash, e] : sharedPaths) {
			WriteVal(s, hash);
			WriteVal(s, entt::to_integral(e));
		}
	}));
	tap("partialSharedPaths", SectionChecksum([&](std::ostream& s) {
		WriteVal<std::uint64_t>(s, partialSharedPaths.size());
		for (const auto& [hash, e] : partialSharedPaths) {
			WriteVal(s, hash);
			WriteVal(s, entt::to_integral(e));
		}
	}));

	// Registry entity store
	tap("registryStore", SectionChecksum([&](std::ostream& s) {
		WriteVal<std::uint64_t>(s, registry.size());
		const auto* store = registry.data();
		for (std::size_t i = 0; i < registry.size(); i++)
			WriteVal(s, entt::to_integral(store[i]));
		WriteVal(s, entt::to_integral(registry.released()));
	}));

	// Per-component storages (mirror SerializeMidgameState order)
	tap("IPath", StorageChecksum<IPath>([](std::ostream& s, const IPath& p) {
		p.SerializeState(s);
	}));
	tap("UnsyncedIPath", StorageChecksum<UnsyncedIPath>([](std::ostream& s, const UnsyncedIPath& p) {
		p.SerializeState(s);
	}));
	tap("ExternallyManagedSyncedIPath", StorageChecksum<ExternallyManagedSyncedIPath>([](std::ostream& s, const ExternallyManagedSyncedIPath& p) {
		p.SerializeState(s);
	}));
	tap("SearchModeIPath", StorageChecksum<SearchModeIPath>([](std::ostream& s, const SearchModeIPath& p) {
		p.SerializeState(s);
	}));
	tap("SharedPathChain", StorageChecksum<SharedPathChain>([](std::ostream& s, const SharedPathChain& c) {
		WriteVal(s, entt::to_integral(c.prev));
		WriteVal(s, entt::to_integral(c.next));
	}));
	tap("PartialSharedPathChain", StorageChecksum<PartialSharedPathChain>([](std::ostream& s, const PartialSharedPathChain& c) {
		WriteVal(s, entt::to_integral(c.prev));
		WriteVal(s, entt::to_integral(c.next));
	}));

	tap("PathIsTemp", VoidStorageChecksum<PathIsTemp>());
	tap("PathIsDirty", VoidStorageChecksum<PathIsDirty>());
	tap("PathIsToBeUpdated", VoidStorageChecksum<PathIsToBeUpdated>());
	tap("PathUpdatedCounterIncrease", VoidStorageChecksum<PathUpdatedCounterIncrease>());
	tap("ProcessPath", VoidStorageChecksum<ProcessPath>());

	tap("PathRequeueSearch", StorageChecksum<PathRequeueSearch>([](std::ostream& s, const PathRequeueSearch& c) {
		WriteVal(s, c.value);
	}));
	tap("PathDelayedDelete", StorageChecksum<PathDelayedDelete>([](std::ostream& s, const PathDelayedDelete& c) {
		WriteVal(s, c.value);
	}));
	tap("PathSearchRef", StorageChecksum<PathSearchRef>([](std::ostream& s, const PathSearchRef& c) {
		WriteVal(s, entt::to_integral(c.value));
	}));

	tap("NodeLayerSpeedInfoSweep", StorageChecksum<NodeLayerSpeedInfoSweep>([](std::ostream& s, const NodeLayerSpeedInfoSweep& sw) {
		WriteVal(s, sw.updateMaxNodes);
		WriteVal(s, sw.updateCurMaxSpeed);
		WriteVal(s, sw.updateCurSumSpeed);
		WriteVal(s, sw.updateNumLeafNodes);
		WriteVal(s, sw.layerNum);
		WriteVal(s, sw.updateInProgress);
	}));
	tap("RemoveDeadPathsComponent", StorageChecksum<RemoveDeadPathsComponent>([](std::ostream& s, const RemoveDeadPathsComponent& c) {
		WriteVal(s, c.refreshRate);
		WriteVal(s, c.refreshOffset);
		WriteVal(s, c.deleteAll);
	}));
	tap("PathSpeedModInfoSystemComponent", StorageChecksum<PathSpeedModInfoSystemComponent>([](std::ostream& s, const PathSpeedModInfoSystemComponent& c) {
		for (const auto& psi : c.relSpeedModinfos) {
			WriteVal(s, psi.mean);
			WriteVal(s, psi.max);
		}
		WriteVal(s, c.refreshTimeInFrames);
		WriteVal(s, c.startRefreshOnFrame);
		WriteVal(s, c.refeshDelayInFrames);
		WriteVal(s, c.state);
	}));
	tap("SyncUpdatedPathsComponent", StorageChecksum<SyncUpdatedPathsComponent>([](std::ostream&, const SyncUpdatedPathsComponent&) {
		// backgroundTask is non-serializable and intentionally omitted.
	}));

	tap("PathSearch", StorageChecksum<PathSearch>([](std::ostream& s, const PathSearch& ps) {
		WriteSearchStorage(s, ps);
	}));
	tap("UnsyncedPathSearch", StorageChecksum<UnsyncedPathSearch>([](std::ostream& s, const UnsyncedPathSearch& ps) {
		WriteSearchStorage(s, ps);
	}));
	tap("ExternallyManagedPathSearch", StorageChecksum<ExternallyManagedPathSearch>([](std::ostream& s, const ExternallyManagedPathSearch& ps) {
		WriteSearchStorage(s, ps);
	}));

	os << "  qtpfs overall: " << overall << "\n";
}

} // namespace QTPFS