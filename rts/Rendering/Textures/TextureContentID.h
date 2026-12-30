/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef TEXTURE_CONTENT_ID_H
#define TEXTURE_CONTENT_ID_H

#include <atomic>
#include <cstdint>

/**
 * A number for what a texture shows. As long as it stays the same, so do the pixels.
 * OpenGL names can not tell, they are reused and a texture can be drawn into.
 */
namespace TextureContentID {
	// the content can change without notice
	static constexpr uint64_t UNKNOWN = 0;
	// no texture at all
	static constexpr uint64_t NO_TEXTURE = 1;

	// set for good when something can write into textures that can not be told apart
	inline std::atomic<bool> allUnknown = {false};

	inline uint64_t New() {
		static std::atomic<uint64_t> lastID = {NO_TEXTURE};
		return ++lastID;
	}
}

#endif /* TEXTURE_CONTENT_ID_H */
