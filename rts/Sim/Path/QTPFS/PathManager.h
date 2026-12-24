/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef QTPFS_PATHMANAGER_HDR
#define QTPFS_PATHMANAGER_HDR

#include <vector>

#include "Sim/Misc/ModInfo.h"
#include "Sim/Path/IPathManager.h"
#include "NodeLayer.h"
#include "PathCache.h"
#include "PathSearch.h"
#include "System/UnorderedMap.hpp"

struct MoveDef;
struct SRectangle;
class CSolidObject;


namespace QTPFS {
	struct QTNode;
	class PathManager: public IPathManager {
		friend class RequestPathInternalSystem;

		struct ResolvedPath {
			entt::basic_registry<QTPFS::entity>* reg;   // &registry or &externalRegistry
			QTPFS::entity entity;                        // path entity within reg
			IPath* path;                                 // live path, or nullptr
		};

	public:
		// must not be larger than the smallest evenly divisible size of maps.
		static constexpr unsigned int DAMAGE_MAP_BLOCK_SIZE = 16;

		struct MapChangeTrack {
			std::vector<bool> damageMap;
			std::deque<int> damageQueue;
		};
		struct NodeLayersChangeTrack {
			std::vector<MapChangeTrack> mapChangeTrackers;
			int width = 0;
			int height = 0;
			int cellSize = 0;
		};

		PathManager();
		~PathManager();

		static void InitStatic();

		std::int32_t GetPathFinderType() const override { return QTPFS_TYPE; }
		std::uint32_t GetPathCheckSum() const override { return pfsCheckSum; }

		std::int64_t Finalize() override;
		std::int64_t PostFinalizeRefresh() override;

		void SerializeMidgameState(std::ostream& os) override;
		void DeserializeMidgameState(std::istream& is) override;
		void DumpStateChecksums(std::ostream& os) override;

		bool PathUpdated(unsigned int pathID) override;
		void ClearPathUpdated(unsigned int pathID) override;

		bool AllowShortestPath() override { return true; }

		void TerrainChange(unsigned int x1, unsigned int z1,  unsigned int x2, unsigned int z2, unsigned int type) override;
		void Update() override;
		void UpdatePath(const CSolidObject* owner, unsigned int pathID) override;
		void DeletePath(unsigned int pathID, bool force = false) override;
		void DeletePathEntity(entt::basic_registry<QTPFS::entity> &reg, QTPFS::entity pathEntity);

		unsigned int RequestPath(
			CSolidObject* object,
			const MoveDef* moveDef,
			float3 sourcePos,
			float3 targetPos,
			float radius,
			bool synced,
			bool immediateResult = false
		) override;

		float3 NextWayPoint(
			const CSolidObject*, // owner
			unsigned int pathID,
			unsigned int, // numRetries
			float3 point,
			float radius,
			bool synced
		) override;

		bool CurrentWaypointIsUnreachable(unsigned int pathID) override;
		bool NextWayPointIsUnreachable(unsigned int pathID) override;

		void GetPathWayPoints(
			unsigned int pathID,
			std::vector<float3>& points,
			std::vector<int>& starts
		) const override;

		int2 GetNumQueuedUpdates() const override;


		const NodeLayer& GetNodeLayer(unsigned int pathType) const { return nodeLayers[pathType]; }
		const NodeLayersChangeTrack& GetMapDamageTrack() const { return nodeLayersMapDamageTrack; };

		const spring::unordered_map<unsigned int, PathSearchTrace::Execution*>& GetPathTraces() const { return pathTraces; }

		void RemovePathFromShared(QTPFS::entity entity);
		void RemovePathFromPartialShared(QTPFS::entity entity);

	private:
		void MapChanged(int x1, int z1, int x2, int z2);

		void ThreadUpdate();
		void Load();

		std::uint64_t GetMemFootPrint() const;

		typedef void (PathManager::*MemberFunc)(
			unsigned int threadNum,
			unsigned int numThreads,
			const SRectangle& rect
		);
		typedef spring::unordered_map<unsigned int, unsigned int> PathTypeMap;
		typedef spring::unordered_map<unsigned int, unsigned int>::iterator PathTypeMapIt;
		typedef spring::unordered_map<unsigned int, PathSearchTrace::Execution*> PathTraceMap;
		typedef spring::unordered_map<unsigned int, PathSearchTrace::Execution*>::iterator PathTraceMapIt;
		typedef spring::unordered_map<PathHashType, QTPFS::entity> SharedPathMap;
		typedef spring::unordered_map<PathHashType, QTPFS::entity>::iterator SharedPathMapIt;
		typedef spring::unordered_map<PathHashType, QTPFS::entity> PartialSharedPathMap;
		typedef spring::unordered_map<PathHashType, QTPFS::entity>::iterator PartialSharedPathMapIt;

		typedef std::vector<PathSearch*> PathSearchVect;
		typedef std::vector<PathSearch*>::iterator PathSearchVectIt;

		void InitNodeLayersThreaded(const SRectangle& rect);
		void InitNodeLayer(unsigned int layerNum, const SRectangle& r);
		void InitRootSize(const SRectangle& r);
		void UpdateNodeLayer(unsigned int layerNum, const SRectangle& r, int currentThread);

		bool InitializeSearch(entt::basic_registry<QTPFS::entity> &reg, QTPFS::entity searchEntity);
		void RemovePathSearch(entt::basic_registry<QTPFS::entity> &reg, QTPFS::entity pathEntity);

		ResolvedPath ResolvePath(QTPFS::entity externalId) const;

		void ReadyQueuedSearches();
		void ProcessPathSearch(int i, bool shouldBeRaw);
		void ExecuteQueuedSearches();
		void QueueDeadPathSearches();

		unsigned int QueueSearch(
			entt::basic_registry<QTPFS::entity> &reg,
			const CSolidObject* object,
			const MoveDef* moveDef,
			const float3& sourcePoint,
			const float3& targetPoint,
			const float radius,
			const bool synced,
			const bool externalRequest,
			const bool allowRawSearch
		);

	public:
		unsigned int RequeueSearch(
			IPath* oldPath,
			const bool allowRawSearch,
			const bool allowPartialSearch,
			const bool allowRepair
		);

	private:
        bool ExecuteSearch(
            entt::basic_registry<QTPFS::entity> &reg,
            PathSearch *search,
            NodeLayer &nodeLayer,
            unsigned int pathType,
            bool immediateSearch);

        bool CanPathSearchContinue(QTPFS::PathSearch *search, QTPFS::IPath *path, QTPFS::entity &partialChainHeadEntity, QTPFS::entity pathEntity, QTPFS::entity &chainHeadEntity, bool &forceFullPath);

        unsigned int ExecuteImmediateSearch(unsigned int pathId);

		bool IsFinalized() const { return isFinalized; }

	public:
		std::vector<NodeLayer> nodeLayers;

	private:
		PathCache pathCache;

		// per thread data
		std::vector<SearchThreadData> searchThreadData;
		std::vector<UpdateThreadData> updateThreadData;
		std::vector<unsigned char> nodeLayerUpdatePriorityOrder;

		PathTraceMap pathTraces;
		SharedPathMap sharedPaths;
		PartialSharedPathMap partialSharedPaths;

		// std::vector<unsigned int> numCurrExecutedSearches;
		// std::vector<unsigned int> numPrevExecutedSearches;

		NodeLayersChangeTrack nodeLayersMapDamageTrack;

		int deadPathsToUpdatePerFrame = 1;
		int recalcDeadPathUpdateRateOnFrame = 0;
		int rootSize = 0;

		static unsigned int LAYERS_PER_UPDATE;
		static unsigned int MAX_TEAM_SEARCHES;

		unsigned int searchStateOffset;
		unsigned int numPathRequests;

		std::int32_t refreshDirtyPathRateFrame = QTPFS_LAST_FRAME;
		std::int32_t updateDirtyPathRate = 0;
		std::int32_t updateDirtyPathRemainder = 0;

		std::uint32_t pfsCheckSum;

		QTPFS::entity extReserveEntity = entt::null;
		QTPFS::entity systemEntity = entt::null;

		bool isFinalized = false;

		static constexpr size_t INITIAL_PATH_RESERVE = 256;
        void AddToPathShares(QTPFS::IPath *path, QTPFS::PathSearch *search, QTPFS::entity &pathEntity);
    };
}

#endif

