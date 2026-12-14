/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "LineEdit.h"

#include <SDL3/SDL_keyboard.h>

#include "Rendering/GlobalRendering.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Fonts/glFont.h"
#include "System/Misc/SpringTime.h"


namespace agui
{

static LineEdit* focusedEdit = nullptr;

LineEdit::LineEdit(GuiElement* parent)
	: GuiElement(parent)
	, crypt(false)
	, cursorPos(0)
{
}

LineEdit::~LineEdit()
{
	SetFocus(false);
}

void LineEdit::SetFocus(bool focus)
{
	if (focus == (focusedEdit == this))
		return;

	if (focus) {
		if (focusedEdit != nullptr)
			focusedEdit->SetFocus(false);
		focusedEdit = this;
		SDL_Window* window = globalRendering->GetWindow();
		startedTextInput = !SDL_TextInputActive(window) && SDL_StartTextInput(window);
	} else {
		focusedEdit = nullptr;
		if (startedTextInput)
			SDL_StopTextInput(globalRendering->GetWindow());
		startedTextInput = false;
	}
}

void LineEdit::SetCrypt(bool focus)
{
	crypt = focus;
}

void LineEdit::SetContent(const std::string& line, bool moveCursor)
{
	content = line;
	if (moveCursor) {
		cursorPos = content.size();
	}
}

#ifdef HEADLESS
void LineEdit::DrawSelf() {}
#else
void LineEdit::DrawSelf()
{
	const float opacity = Opacity();
	DrawBox(GL_QUADS, { 1.0f, 1.0f, 1.0f, opacity });

	glLineWidth(1.49f);
	if (focusedEdit == this) {
		DrawBox(GL_LINE_LOOP, { 0.0f, 0.0f, 0.0f, opacity });
	} else {
		DrawBox(GL_LINE_LOOP, { 0.5f, 0.5f, 0.5f, opacity });
	}

	std::string tempText;
	if (crypt) {
		tempText.resize(content.size(), '*');
	} else {
		tempText = content;
	}

	const float textCenter = pos[1] + size[1]/2;
	if (focusedEdit == this) {
		// draw the caret
		const std::string caretStr = tempText.substr(0, cursorPos);
        float caretWidth = font->GetSize() * font->GetTextWidth(caretStr) / float(screensize[0]);

		char c = tempText[cursorPos];
		if (c == 0) { c = ' '; }

		float cursorHeight = font->GetSize() * font->GetLineHeight() / float(screensize[1]);
		float cw = font->GetSize() * font->GetCharacterWidth(c) /float(screensize[0]);
		float csx = pos[0] + 0.01 + caretWidth;
		float f = 0.5f * (1.0f + fastmath::sin(spring_now().toMilliSecsf() * 0.015f));
		glColor4f(f, f, f, opacity);
		glRectf(csx, textCenter + cursorHeight/2, csx + cw, textCenter - cursorHeight/2);
		glColor4f(0.0f, 0.0f, 0.0f, 1.0f); // black
	}

	font->SetTextColor(); //default
	font->glPrint(pos[0] + 0.01, textCenter, 1.0, FONT_VCENTER | FONT_SCALE | FONT_NORM, tempText);
}
#endif

bool LineEdit::HandleEventSelf(const SDL_Event& ev)
{
	switch (ev.type) {
		case SDL_EVENT_MOUSE_BUTTON_DOWN: {
			SetFocus(MouseOver(int(ev.button.x), int(ev.button.y)));
			if (focusedEdit == this)
				return true;
			break;
		}
		case SDL_EVENT_TEXT_INPUT: {
			if (focusedEdit != this)
				break;
			content.insert(cursorPos, ev.text.text);
			cursorPos += strlen(ev.text.text);
			return true;
		}
		case SDL_EVENT_KEY_DOWN: {
			if (focusedEdit != this) {
				break;
			}
			switch(ev.key.key)
			{
				case SDLK_BACKSPACE: {
					if (cursorPos > 0) {
						content.erase(--cursorPos, 1);
					}
					break;
				}
				case SDLK_DELETE: {
					if (cursorPos < content.size()) {
						content.erase(cursorPos, 1);
					}
					break;
				}
				case SDLK_ESCAPE: {
					SetFocus(false);
					break;
				}
				case SDLK_RIGHT: {
					if (cursorPos < content.size()) {
						++cursorPos;
					}
					break;
				}
				case SDLK_LEFT: {
					if (cursorPos > 0) {
						--cursorPos;
					}
					break;
				}
				case SDLK_HOME: {
					cursorPos = 0;
					break;
				}
				case SDLK_END: {
					cursorPos = content.size();
					break;
				}
				case SDLK_RETURN: {
					DefaultAction();
					return true;
				}
			}
			break;
		}
	}
	return false;
}

} // namespace agui
