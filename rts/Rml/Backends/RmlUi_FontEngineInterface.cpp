// This file is part of the Spring engine (GPL v2 or later), see LICENSE.html

#include "RmlUi_FontEngineInterface.h"

#include <algorithm>

#include <RmlUi/Core/StringUtilities.h>

#include "Rendering/Fonts/glFont.h"
#include "System/Log/ILog.h"
#include "lib/RmlUi/Source/Core/FontEngineDefault/FontFaceHandleDefault.h"

int RmlFontEngineInterface::GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView string, const Rml::TextShapingContext& textShapingContext, Rml::Character priorCharacter)
{
	// RmlUi measures every text before it generates its geometry, and looks up the glyphs while doing so
	const int width = FontEngineInterfaceDefault::GetStringWidth(handle, string, textShapingContext, priorCharacter);

	if (!LoadMissingFonts(handle, string))
		return width;

	return FontEngineInterfaceDefault::GetStringWidth(handle, string, textShapingContext, priorCharacter);
}

bool RmlFontEngineInterface::LoadMissingFonts(Rml::FontFaceHandle handle, Rml::StringView string)
{
	// the default fallback font has all of ASCII
	if (std::all_of(string.begin(), string.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; }))
		return false;

	const auto& glyphs = reinterpret_cast<const Rml::FontFaceHandleDefault*>(handle)->GetGlyphs();

	std::vector<char32_t> missing;
	Rml::String missingText;
	bool missingCJK = false;
	for (auto it = Rml::StringIteratorU8(string); it; ++it) {
		const Rml::Character character = *it;
		if (static_cast<char32_t>(character) < 0x80 || character == Rml::Character::Replacement || glyphs.contains(character))
			continue;

		missing.push_back(static_cast<char32_t>(character));
		missingText += Rml::StringUtilities::ToUTF8(character);
		missingCJK |= (missing.back() >= 0x3000 && missing.back() < 0xA000);
	}

	if (missing.empty() || smallFont == nullptr)
		return false;

	// RmlUi measures word by word, but the first font found serves all later words too. Fonts with the most
	// wanted characters are preferred, so ask for one that has kana, simplified and traditional Chinese.
	if (missingCJK)
		missingText += "\u306E\u4EEC\u5011";

	auto lock = CFontTexture::sync.GetScopedLock();
	smallFont->ScanForWantedGlyphs(spring::u8string(missingText));

	bool loaded = false;
	for (const char32_t c : missing) {
		const GlyphInfo& glyph = smallFont->GetGlyph(c);
		if (glyph.index == 0 || glyph.face == nullptr)
			continue;

		const auto& memory = glyph.face->memory;
		if (std::find(loadedFonts.begin(), loadedFonts.end(), memory) != loadedFonts.end())
			continue;

		loadedFonts.push_back(memory);
		// a family of its own, so that no style sheet matches it and no other font is replaced by it
		const Rml::String family = "engine fallback font " + std::to_string(loadedFonts.size());
		const Rml::Span<const Rml::byte> data(memory->data(), memory->size());
		// the default fallback font is bold too; Auto would register every weight of a variable font, thinnest first
		if (!LoadFontFace(data, 0, family, Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Bold, true) &&
		    !LoadFontFace(data, 0, family, Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Auto, true))
			continue;

		LOG_L(L_INFO, "[RmlUi] Loaded the engine's font for U+%04X (%u KB) as \"%s\"", static_cast<unsigned int>(c), static_cast<unsigned int>(memory->size() / 1024), family.c_str());
		loaded = true;
	}

	return loaded;
}
