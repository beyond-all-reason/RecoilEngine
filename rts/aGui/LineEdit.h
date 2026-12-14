/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include <string>

#include "GuiElement.h"

namespace agui
{

class LineEdit : public GuiElement
{
public:
	LineEdit(GuiElement* parent = NULL);
	~LineEdit() override;

	std::string GetContent() const
	{
		return content;
	};
	void SetContent(const std::string& line, bool moveCursor = true);

	void SetFocus(bool focus);
	void SetCrypt(bool focus);

	OnClickVoidType DefaultAction;

private:
	virtual void DrawSelf();
	virtual bool HandleEventSelf(const SDL_Event& ev);

	bool startedTextInput = false;
	bool crypt;
	std::string content;
	unsigned cursorPos;
};

}
