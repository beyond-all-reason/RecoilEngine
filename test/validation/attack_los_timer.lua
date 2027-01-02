-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
-- Run as a synced gadget with two enemy ally teams and no other vision nearby.
function gadget:GetInfo()
	return {name = "Attack LOS timer validation", author = "OpenAI Codex", layer = 1000000, enabled = true}
end

if not gadgetHandler:IsSyncedCode() then
	return
end

local attacker, target, allyTeam

function gadget:GameFrame(frame)
	if frame == 30 then
		local ground = Spring.GetGroundHeight(1280, 5392)
		attacker = assert(Spring.CreateUnit("corthud", 1280, ground, 5392, 0, 0))
		ground = Spring.GetGroundHeight(1280, 5632)
		target = assert(Spring.CreateUnit("correap", 1280, ground, 5632, 0, 1))
		allyTeam = Spring.GetUnitAllyTeam(attacker)
		Spring.SetUnitSensorRadius(attacker, "los", 0)
		Spring.GiveOrderToUnit(attacker, CMD.FIRE_STATE, {0}, 0)
	elseif frame == 90 then
		local state = Spring.GetUnitLosState(target, allyTeam)
		assert(not state.los and not state.radar, "unexpected pre-existing visibility")
		Spring.SetUnitLosMask(target, allyTeam, 1)
		Spring.SetUnitLosState(target, allyTeam, 1)
		Spring.GiveOrderToUnit(attacker, CMD.ATTACK, {target}, 0)
	elseif frame == 150 then
		local state = Spring.GetUnitLosState(target, allyTeam)
		assert(state.los and not state.radar, "expected LOS without radar")
		local command, _, _, parameter = Spring.GetUnitCurrentCommand(attacker)
		assert(command == CMD.ATTACK and parameter == target, "visible mobile target was lost")
		Spring.Echo("[AttackLosTimer] PASS")
	end
end
