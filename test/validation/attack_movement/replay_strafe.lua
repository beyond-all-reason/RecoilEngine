-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
-- Test overlay only. Match the native recording to actual unit lifetimes.
function gadget:GetInfo()
	return { name = "Replay native strafe sides", layer = -1000002, enabled = true }
end

if not gadgetHandler:IsSyncedCode() then
	return false
end

local births = VFS.Include("test/native_strafe_births.lua")
local sides = {}
function gadget:UnitCreated(unitID)
	local row = births[Spring.GetGameFrame()]
	sides[unitID] = row and row[unitID]
end

function gadget:UnitDestroyed(unitID)
	sides[unitID] = nil
end

function gadget:Initialize()
	GG.ReplayInitialStrafeSide = function(unitID)
		local side = sides[unitID]
		assert(side ~= nil, "missing native strafe side for unit " .. unitID .. " at frame " .. Spring.GetGameFrame())
		Spring.Echo("[AttackStrafe] replayed", Spring.GetGameFrame(), unitID, side)
		return side
	end
end

function gadget:Shutdown()
	GG.ReplayInitialStrafeSide = nil
end
