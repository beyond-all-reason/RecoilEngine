-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
function gadget:GetInfo()
	return {
		name = "Reclaimable toggle test",
		desc = "Toggle and report per-object reclaimability",
		author = "RecoilEngine",
		layer = 1000000,
		enabled = true,
	}
end

if not gadgetHandler:IsSyncedCode() then
	function gadget:RecvFromSynced(name, objectType, objectID, state, err)
		if name ~= "reclaimable_toggle_report" then
			return
		end

		if err ~= nil then
			Spring.Echo("[ReclaimableTest]", err, objectType, objectID)
			return
		end

		Spring.Echo("[ReclaimableTest]", objectType, objectID, "isReclaimable =", state)
	end

	return
end

local function Report(objectType, objectID, state, err)
	SendToUnsynced("reclaimable_toggle_report", objectType, objectID, state, err)
end

function gadget:RecvLuaMsg(message, playerID)
	local objectType, objectID = message:match("^reclaimable_toggle:([uf]):(%d+)$")
	if objectType == nil then
		return false
	end

	local _, active, spectator = Spring.GetPlayerInfo(playerID, false)
	if not active or spectator then
		return true
	end

	objectID = tonumber(objectID)
	local objectName = (objectType == "u") and "unit" or "feature"
	local getReclaimable, setReclaimable

	if objectType == "u" then
		getReclaimable, setReclaimable = Spring.GetUnitReclaimable, Spring.SetUnitReclaimable
	else
		getReclaimable, setReclaimable = Spring.GetFeatureReclaimable, Spring.SetFeatureReclaimable
	end

	if type(getReclaimable) ~= "function" or type(setReclaimable) ~= "function" then
		Report(objectName, objectID, nil, "Reclaimability Lua API is missing; rebuild the engine with these changes")
		return true
	end

	local currentState = getReclaimable(objectID)

	if currentState == nil then
		Report(objectName, objectID, nil, "Object is invalid or not visible")
		return true
	end

	setReclaimable(objectID, not currentState)

	local newState = getReclaimable(objectID)
	if newState == nil then
		Report(objectName, objectID, nil, "Could not read reclaimability after update")
		return true
	end

	Report(objectName, objectID, newState)
	return true
end
