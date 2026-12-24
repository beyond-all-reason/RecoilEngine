/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "Path.h"

#include <cassert>

#include "Sim/Objects/SolidObject.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "Path.h"
#include "PathSerialize.h"
#include "System/Misc/SpringTime.h"

namespace QTPFS {

void IPath::SerializeState(std::ostream& os) const {
	ser::WriteVal(os, pathID);
	ser::WriteVal(os, static_cast<std::int32_t>(pathType));
	ser::WriteVal(os, nextPointIndex);
	ser::WriteVal(os, repathAtPointIndex);
	ser::WriteVal(os, numPathUpdates);
	ser::WriteVal(os, firstNodeIdOfCleanPath);

	ser::WriteVal(os, hash);
	ser::WriteVal(os, virtualHash);
	ser::WriteVal(os, radius);
	ser::WriteVal(os, synced);
	ser::WriteVal(os, haveFullPath);
	ser::WriteVal(os, havePartialPath);
	ser::WriteVal(os, boundingBoxOverride);
	ser::WriteVal(os, isRawPath);
	ser::WriteVal(os, repathTriggered);

	ser::WriteVal<std::uint64_t>(os, points.size());
	for (const auto& p : points)
		ser::WriteFloat3(os, p);

	ser::WriteVal<std::uint64_t>(os, nodes.size());
	for (const auto& n : nodes) {
		ser::WriteVal(os, n.nodeId);
		ser::WriteVal(os, n.nodeNumber);
		ser::WriteVal(os, n.netPoint.x);
		ser::WriteVal(os, n.netPoint.y);
		ser::WriteVal(os, n.pathPointIndex);
		ser::WriteVal(os, n.xmin);
		ser::WriteVal(os, n.zmin);
		ser::WriteVal(os, n.xmax);
		ser::WriteVal(os, n.zmax);
		ser::WriteVal(os, n.badNode);
	}

	ser::WriteFloat3(os, boundingBoxMins);
	ser::WriteFloat3(os, boundingBoxMaxs);
	ser::WriteFloat3(os, goalPosition);

	ser::WriteVal<std::int32_t>(os, (owner != nullptr) ? owner->id : -1);
	ser::WriteVal<std::int64_t>(os, searchTime.toNanoSecsi());
}

void IPath::DeserializeState(std::istream& is) {
	pathID = ser::ReadVal<unsigned int>(is);
	pathType = static_cast<int>(ser::ReadVal<std::int32_t>(is));
	nextPointIndex = ser::ReadVal<unsigned int>(is);
	repathAtPointIndex = ser::ReadVal<unsigned int>(is);
	numPathUpdates = ser::ReadVal<unsigned int>(is);
	firstNodeIdOfCleanPath = ser::ReadVal<unsigned int>(is);

	hash = ser::ReadVal<PathHashType>(is);
	virtualHash = ser::ReadVal<PathHashType>(is);
	radius = ser::ReadVal<float>(is);
	synced = ser::ReadVal<bool>(is);
	haveFullPath = ser::ReadVal<bool>(is);
	havePartialPath = ser::ReadVal<bool>(is);
	boundingBoxOverride = ser::ReadVal<bool>(is);
	isRawPath = ser::ReadVal<bool>(is);
	repathTriggered = ser::ReadVal<bool>(is);

	const std::uint64_t numPoints = ser::ReadVal<std::uint64_t>(is);
	points.resize(numPoints);
	for (auto& p : points)
		p = ser::ReadFloat3(is);

	const std::uint64_t numNodes = ser::ReadVal<std::uint64_t>(is);
	nodes.resize(numNodes);
	for (auto& n : nodes) {
		n.nodeId = ser::ReadVal<unsigned int>(is);
		n.nodeNumber = ser::ReadVal<unsigned int>(is);
		n.netPoint.x = ser::ReadVal<float>(is);
		n.netPoint.y = ser::ReadVal<float>(is);
		n.pathPointIndex = ser::ReadVal<int>(is);
		n.xmin = ser::ReadVal<int>(is);
		n.zmin = ser::ReadVal<int>(is);
		n.xmax = ser::ReadVal<int>(is);
		n.zmax = ser::ReadVal<int>(is);
		n.badNode = ser::ReadVal<bool>(is);
	}

	boundingBoxMins = ser::ReadFloat3(is);
	boundingBoxMaxs = ser::ReadFloat3(is);
	goalPosition = ser::ReadFloat3(is);

	const std::int32_t ownerId = ser::ReadVal<std::int32_t>(is);
	owner = (ownerId >= 0) ? static_cast<const CSolidObject*>(unitHandler.GetUnit(ownerId)) : nullptr;

	searchTime = spring_time::fromNanoSecs(ser::ReadVal<std::int64_t>(is));
}

} // namespace QTPFS
