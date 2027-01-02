/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include <set>
#include <tuple>
#include <vector>

#include <RmlUi/Core.h>
#include <RmlUi/Core/FileInterface.h>

#include "System/Sync/SHA512.hpp"

namespace RmlGui
{

/**
 * Lives as long as the RmlUi instance. Lua states bind and unbind (e.g. LuaUI per game) and each
 * loads its fonts again, but RmlUi would register the same face once more every time. Faces are
 * keyed by content, so a different file behind the same path (another game) is still loaded.
 */
class FontCache
{
public:
	bool Load(const Rml::String& path, bool fallback = false,
		Rml::Style::FontWeight weight = Rml::Style::FontWeight::Auto, int faceIndex = 0)
	{
		auto* files = Rml::GetFileInterface();
		const auto file = files->Open(path);
		if (!file)
			return false;

		std::vector<uint8_t> bytes(files->Length(file));
		const auto read = files->Read(bytes.data(), bytes.size(), file);
		files->Close(file);
		if (read != bytes.size())
			return false;

		sha512::raw_digest digest;
		sha512::calc_digest(bytes, digest);
		const Key key{digest, fallback, weight, faceIndex};
		if (loaded.contains(key))
			return true;

		// failed loads are not remembered
		if (!Rml::LoadFontFace(path, fallback, weight, faceIndex))
			return false;
		loaded.insert(key);
		return true;
	}

private:
	using Key = std::tuple<sha512::raw_digest, bool, Rml::Style::FontWeight, int>;
	std::set<Key> loaded;
};

} // namespace RmlGui
