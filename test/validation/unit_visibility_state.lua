-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
-- Run in BAR with teams 0 and 1 opposed and no team 0 sensors near (2048, 2048).
function gadget:GetInfo()
	return {name = "Unit visibility state validation", author = "OpenAI Codex", layer = 1000000, enabled = true}
end

if not gadgetHandler:IsSyncedCode() then
	return
end

local target, allyTeam

local function check(expected)
	assert(Spring.GetUnitVisibilityState(target, allyTeam) == expected, "unexpected effective visibility")
	assert(Spring.IsUnitInLos(target, allyTeam) == false, "natural LOS changed")
	assert(Spring.IsUnitInRadar(target, allyTeam) == false, "natural radar changed")
	assert(Spring.IsUnitInAirLos(target, allyTeam) == false, "natural AirLOS changed")
end

function gadget:GameFrame(frame)
	if frame == 30 then
		allyTeam = assert(Spring.GetTeamAllyTeamID(0))
		target = assert(Spring.CreateUnit("correap", 2048, Spring.GetGroundHeight(2048, 2048), 2048, 0, 1))
	elseif frame == 90 then
		check(0) -- hidden
		Spring.SetUnitLosMask(target, allyTeam, 15)
		Spring.SetUnitLosState(target, allyTeam, 2)
		check(1) -- unidentified radar dot
		Spring.SetUnitLosState(target, allyTeam, 14)
		check(2) -- identified radar dot
		Spring.SetUnitLosState(target, allyTeam, 1)
		check(3) -- visible through forced LOS, without radar
		Spring.SetUnitUseAirLos(target, true)
		check(3) -- forced LOS still applies
		Spring.SetUnitLosState(target, allyTeam, 4)
		check(0) -- remembered unit outside LOS and radar
		Spring.SetUnitLosMask(target, allyTeam, 0)
		check(0)
		assert(Spring.GetUnitVisibilityState(-1, allyTeam) == 0, "invalid unit must be hidden")
		Spring.Echo("[UnitVisibilityState] PASS")
	end
end
