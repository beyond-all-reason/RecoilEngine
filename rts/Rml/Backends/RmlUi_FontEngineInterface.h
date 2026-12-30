// This file is part of the Spring engine (GPL v2 or later), see LICENSE.html

#ifndef RMLUI_FONTENGINEINTERFACE_H
#define RMLUI_FONTENGINEINTERFACE_H

#include <memory>
#include <vector>

#include "lib/RmlUi/Source/Core/FontEngineDefault/FontEngineInterfaceDefault.h"

struct FontFileBytes;

/**
  RmlUi's default font engine, plus the fonts that the engine's own text finds for characters
  that no font loaded into RmlUi has (see CFontTexture and the UseFontConfigSystemFonts setting).
 */
class RmlFontEngineInterface : public Rml::FontEngineInterfaceDefault
{
public:
	int GetStringWidth(Rml::FontFaceHandle handle, Rml::StringView string, const Rml::TextShapingContext& textShapingContext, Rml::Character priorCharacter) override;

private:
	bool LoadMissingFonts(Rml::FontFaceHandle handle, Rml::StringView string);

	// RmlUi reads the glyphs from this memory, so it has to outlive Rml::Shutdown()
	std::vector<std::shared_ptr<FontFileBytes>> loadedFonts;
};
#endif  // RMLUI_FONTENGINEINTERFACE_H
