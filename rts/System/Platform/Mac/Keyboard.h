/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef MAC_KEYBOARD_H
#define MAC_KEYBOARD_H

#include <vector>

#include <SDL_events.h>
#include <SDL_keyboard.h>

namespace MacKeyboard {
	// before SDL_Init
	void DisableAutoFill();
	// after the window exists
	void Init();

	bool SwapsCommandOption();
	// The text shortcut applies only while dispatching the current key down.
	extern bool commandEdit;
	bool IsCommandEdit(const SDL_Keysym& key);
	// This exchange is its own inverse, including for synthetic key releases.
	SDL_Scancode SwapCommandOption(SDL_Scancode code);
	void TranslateEvent(SDL_Event& event);
	SDL_Keymod TranslateMods(SDL_Keymod mods);

	// keys held down that SDL's own keyboard state does not know about
	const std::vector<SDL_Scancode>& GetHeldKeys();
};

#endif // MAC_KEYBOARD_H
