/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef QTPFS_PATH_SERIALIZE_HDR
#define QTPFS_PATH_SERIALIZE_HDR

#include <cstddef>
#include <cstdint>
#include <istream>
#include <ostream>

#include "System/float3.h"

namespace QTPFS {
namespace ser {

inline void WriteBytes(std::ostream& os, const void* data, size_t size) {
	os.write(static_cast<const char*>(data), size);
}

inline void ReadBytes(std::istream& is, void* data, size_t size) {
	is.read(static_cast<char*>(data), size);
}

template<typename T>
void WriteVal(std::ostream& os, const T& val) {
	WriteBytes(os, &val, sizeof(val));
}

template<typename T>
T ReadVal(std::istream& is) {
	T val{};
	ReadBytes(is, &val, sizeof(val));
	return val;
}

inline void WriteFloat3(std::ostream& os, const float3& v) {
	WriteVal<float>(os, v.x);
	WriteVal<float>(os, v.y);
	WriteVal<float>(os, v.z);
}

inline float3 ReadFloat3(std::istream& is) {
	float3 v;
	v.x = ReadVal<float>(is);
	v.y = ReadVal<float>(is);
	v.z = ReadVal<float>(is);
	return v;
}

// PFS blob layout: a framed sub-section of the midgame snapshot stream that
// the provider writes between the creg game state and the snapshot trailer,
// and the joiner reads right after the creg package (and before the trailer).
// The magic doubles as a sync-guard: dumping the pathfinder state and the
// net-selection + gsRNG trailer both start with a distinct value, so a
// version/size mismatch fails loudly instead of silently misaligning.
static constexpr std::uint32_t PFS_MAGIC = 0x50534351; // "QCSP"
static constexpr std::uint32_t PFS_VERSION = 2;

}
}

#endif