/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include <string>

#include "LuaInputReceiver.h"
#include "System/EventHandler.h"
#ifdef __APPLE__
#include "Game/UI/KeyBindings.h"
#include "System/Input/KeyInput.h"
#include "System/Platform/Mac/Keyboard.h"
#include "System/ScopedResource.h"
#endif


CLuaInputReceiver::CLuaInputReceiver()
: CInputReceiver(MANUAL)
{
}


CLuaInputReceiver::~CLuaInputReceiver() = default;


CLuaInputReceiver* CLuaInputReceiver::GetInstance()
{
	static CLuaInputReceiver instance;

	return &instance;
}


bool CLuaInputReceiver::KeyPressed(int keyCode, int scanCode, bool isRepeat)
{
#ifdef __APPLE__
	// Keep game bindings on Alt. Chobby reads mods.ctrl and BAR chat polls
	// Spring.GetModKeyState(), so both need Ctrl during the Lua call.
	const spring::ScopedResource restoreMods(MacKeyboard::commandEdit, [](bool active) {
		if (active)
			KeyInput::Update(keyBindings.GetFakeMetaKey());
	});
	if (MacKeyboard::commandEdit) {
		KeyInput::SetKeyModState(KMOD_ALT | KMOD_SHIFT | KMOD_GUI, false);
		KeyInput::SetKeyModState(KMOD_CTRL, true);
	}
#endif
	return eventHandler.KeyPress(keyCode, scanCode, isRepeat);
}


bool CLuaInputReceiver::KeyReleased(int keyCode, int scanCode)
{
	return eventHandler.KeyRelease(keyCode, scanCode);
}


bool CLuaInputReceiver::MousePress(int x, int y, int button)
{
	return eventHandler.MousePress(x, y, button);
}


void CLuaInputReceiver::MouseMove(int x, int y, int dx, int dy, int button)
{
	eventHandler.MouseMove(x, y, dx, dy, button);
}


void CLuaInputReceiver::MouseRelease(int x, int y, int button)
{
	eventHandler.MouseRelease(x, y, button);
}


bool CLuaInputReceiver::IsAbove(int x, int y)
{
	return eventHandler.IsAbove(x, y);
}


std::string CLuaInputReceiver::GetTooltip(int x, int y)
{
	return eventHandler.GetTooltip(x, y);
}


void CLuaInputReceiver::Draw()
{
	return eventHandler.DrawScreen();
}
