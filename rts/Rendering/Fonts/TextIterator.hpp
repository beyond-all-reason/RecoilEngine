/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include <variant>

#include "ustring.h"
#include "System/Color.h"

struct FontColors {
	SColor textColor;
	SColor outlineColor;
};

using CharVariant = std::variant<char32_t, SColor, FontColors>;

struct CharEvent {
	int startIdx;
	int endIdx;

	CharVariant value;
};

struct TextIteratorHandler {
	virtual bool OnColorCode(const CharEvent& e) { return true; }
	virtual bool OnColorCodeEx(const CharEvent& e) { return true; }
	virtual bool OnColorReset(const CharEvent& e) { return true; }
	virtual bool OnNewline(const CharEvent& e) { return true; }
	virtual bool OnPrintable(const CharEvent& e) { return true; }
	virtual bool OnSpace(const CharEvent& e) { return OnPrintable(e); }
	virtual void OnEnd() {}
};

class TextIterator {
private:
	const spring::u8string& text;
	TextIteratorHandler& handler;
	int currentPos = 0;
public:
	TextIterator(const spring::u8string& text, TextIteratorHandler& handler)
		: text(text)
		, handler(handler)
	{}

	void Execute(bool requireTextAfterColor = false);
private:
	bool ExtractColor(CharEvent& e) const;
	bool ExtractColorEx(CharEvent& e) const;
};
