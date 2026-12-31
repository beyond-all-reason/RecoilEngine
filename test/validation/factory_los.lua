-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
-- Run as a synced gadget in BAR on All That Glitters v2.2.3 with teams 0 and 1
-- on opposite ally teams and no other vision near (1280, 5632). See #4047.
function gadget:GetInfo()
	return {name = "Factory LOS regression", author = "OpenAI Codex", layer = 1000000, enabled = true}
end

if not gadgetHandler:IsSyncedCode() then
	function gadget:RecvFromSynced(name)
		if name == "factory_los_done" then Spring.SendCommands("quitforce") end
	end
	return
end

local factory, observer, allyTeam

local function check(originVisible, platformVisible)
	-- The north-facing Cortex lab straddles the boundary between two LOS squares.
	assert(Spring.IsPosInLos(1280, 176, 5632, allyTeam) == originVisible, "unexpected origin LOS")
	assert(Spring.IsPosInLos(1282, 176, 5630, allyTeam) == platformVisible, "unexpected platform LOS")
	local expected = originVisible or platformVisible
	assert(Spring.IsUnitInLos(factory, allyTeam) == expected, "incorrect factory LOS")
	assert((Spring.GetUnitLosState(factory, allyTeam).los or false) == expected, "incorrect stored LOS")
end

local function run(frame)
	if frame == 30 then
		factory = assert(Spring.CreateUnit("corlab", 1280, 176, 5632, 2, 1))
		observer = assert(Spring.CreateUnit("corthud", 1329, 225, 5296, 2, 0))
		allyTeam = Spring.GetUnitAllyTeam(observer)
		Spring.GiveOrderToUnit(observer, CMD.FIRE_STATE, {0}, 0)
		Spring.MoveCtrl.Enable(observer)
		Spring.MoveCtrl.SetPosition(observer, 1329, 225, 5296)
	elseif frame == 90 then
		check(false, true) -- idle before the first order
		Spring.SetTeamResource(1, "m", 1000)
		Spring.SetTeamResource(1, "e", 1000)
		Spring.GiveOrderToUnit(factory, -UnitDefNames.cornecro.id, {}, 0)
	elseif frame == 190 then
		local unit = assert(Spring.GetUnitIsBuilding(factory), "expected a unit on the platform")
		assert(Spring.IsUnitInLos(unit, allyTeam), "unit on the platform should be visible")
		check(false, true)
		local order = Spring.GetFactoryCommands(factory, 1)[1]
		Spring.GiveOrderToUnit(factory, CMD.REMOVE, {order.tag}, CMD.OPT_CTRL)
	elseif frame == 570 then
		assert(not Spring.GetUnitIsBuilding(factory), "expected an idle factory")
		check(false, true)
		Spring.MoveCtrl.SetPosition(observer, 1329, 225, 6000)
	elseif frame == 640 then
		check(true, false)
		Spring.SetUnitSensorRadius(observer, "los", 0)
	elseif frame == 710 then
		check(false, false)
	end
end

function gadget:GameFrame(frame)
	local ok, err = pcall(run, frame)
	if not ok or frame == 710 then
		Spring.Echo("[FactoryLOS] " .. (ok and "PASS" or "FAIL " .. err))
		SendToUnsynced("factory_los_done")
		gadgetHandler:RemoveGadget(self)
	end
end
