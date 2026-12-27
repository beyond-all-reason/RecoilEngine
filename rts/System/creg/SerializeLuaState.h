/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef CR_LUA_TYPES_H
#define CR_LUA_TYPES_H

#include "creg_cond.h"
#include "LuaInclude.h"

#include <memory>
#include <string>

namespace creg {
	void SerializeLuaState(creg::ISerializer* s, lua_State** L);
	void SerializeLuaThread(creg::ISerializer* s, lua_State** L);
	void RegisterCFunction(const char* name, lua_CFunction f);
	void AutoRegisterCFunctions(const std::string& handle, lua_State* L);
	void UnregisterAllCFunctions();
	void CopyLuaContext(lua_State* L);

	// Set of Lua prototypes compiled from trusted local sources (mod/map/base
	// Lua files).  Used to verify synced Lua state restored from a midgame
	// snapshot and to constrain synced loadstring() to code that already
	// exists in the local game content.
	class LuaCodeAllowlist
	{
	public:
		LuaCodeAllowlist();
		~LuaCodeAllowlist();
		LuaCodeAllowlist(const LuaCodeAllowlist&) = delete;
		LuaCodeAllowlist& operator=(const LuaCodeAllowlist&) = delete;

		void AddSource(const std::string& source, const std::string& chunkName);
		void AddCFunctionsFromState(lua_State* L);
		size_t Size() const;
		size_t CFunctionCount() const;

	private:
		struct Impl;
		std::unique_ptr<Impl> impl;

		friend bool ValidateLuaProtoForLoad(const void* proto, const LuaCodeAllowlist* allowlist);
		friend bool ValidateLuaClosureOnStack(lua_State* L, int index, const LuaCodeAllowlist* allowlist);
		friend bool ValidateLuaCFunctionForLoad(lua_CFunction f, const LuaCodeAllowlist* allowlist);
	};

	bool ValidateLuaProtoForLoad(const void* proto, const LuaCodeAllowlist* allowlist);
	bool ValidateLuaClosureOnStack(lua_State* L, int index, const LuaCodeAllowlist* allowlist);
	bool ValidateLuaCFunctionForLoad(lua_CFunction f, const LuaCodeAllowlist* allowlist);

	// Enable code allowlist verification for the next Lua state load.
	void SetActiveLuaCodeAllowlist(const LuaCodeAllowlist* allowlist);
	const LuaCodeAllowlist* GetActiveLuaCodeAllowlist();

	// Retained for runtime loadstring() validation in restored synced handles.
	void SetRuntimeLuaCodeAllowlist(std::shared_ptr<LuaCodeAllowlist> allowlist);
	const std::shared_ptr<LuaCodeAllowlist>& GetRuntimeLuaCodeAllowlist();
	void ClearRuntimeLuaCodeAllowlist();

	// Returns false if the function at stack index is not backed by a trusted
	// local prototype (or if no allowlist is installed).
	bool ValidateLuaClosureOnStack(lua_State* L, int index);
}

#endif //CR_BASIC_TYPES_H
