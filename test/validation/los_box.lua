-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
-- Run as a synced gadget in BAR on All That Glitters v2.2.3 with opposing teams
-- 0 and 1 and no other vision nearby. Set the following on corlab only:
-- losboxscales = "16 32", losboxoffsets = "-8 16"
-- Equivalent BAR modoption for a start script:
-- tweakunits=e2NvcmxhYj17bG9zYm94c2NhbGVzPSIxNiAzMiIsbG9zYm94b2Zmc2V0cz0iLTggMTYifX0_;
function gadget:GetInfo()
	return {name = "Ground LOS box regression", author = "OpenAI Codex", layer = 1000000, enabled = true}
end

if not gadgetHandler:IsSyncedCode() then
	function gadget:RecvFromSynced(name)
		if name == "los_box_done" then Spring.SendCommands("quitforce") end
	end
	return
end

local lab, observer, allyTeam

local function createLab(name, facing)
	return assert(Spring.CreateUnit(name, 1280, 176, 5632, facing, 1))
end

local function check(label, origin, platform, visible)
	assert(Spring.IsPosInLos(1280, 176, 5632, allyTeam) == origin, label .. " origin LOS")
	assert(Spring.IsPosInLos(1282, 176, 5630, allyTeam) == platform, label .. " platform LOS")
	assert(Spring.IsUnitInLos(lab, allyTeam) == visible, label .. " direct LOS")
	assert((Spring.GetUnitLosState(lab, allyTeam).los or false) == visible, label .. " stored LOS")
end

local function run(frame)
	if frame == 30 then
		observer = assert(Spring.CreateUnit("corthud", 1329, 225, 5296, 2, 0))
		allyTeam = Spring.GetUnitAllyTeam(observer)
		Spring.GiveOrderToUnit(observer, CMD.FIRE_STATE, {0}, 0)
		Spring.MoveCtrl.Enable(observer)
		Spring.MoveCtrl.SetPosition(observer, 1329, 225, 5296)
		lab = createLab("armlab", 2)
	elseif frame == 90 then
		check("default", false, true, false)
		Spring.DestroyUnit(lab, false, true)
	elseif frame == 100 then
		lab = createLab("corlab", 1)
	elseif frame == 160 then
		-- East covers [1280,1312) x [5632,5648), entirely in the hidden cell.
		check("east", false, true, false)
		Spring.DestroyUnit(lab, false, true)
	elseif frame == 170 then
		lab = createLab("corlab", 2)
	elseif frame == 230 then
		-- North covers [1280,1296) x [5600,5632), in the visible cell.
		check("north", false, true, true)
		Spring.SetTeamResource(1, "m", 1000)
		Spring.SetTeamResource(1, "e", 1000)
		Spring.GiveOrderToUnit(lab, -UnitDefNames.cornecro.id, {}, 0)
	elseif frame == 330 then
		local unit = assert(Spring.GetUnitIsBuilding(lab), "expected a unit on the platform")
		assert(Spring.IsUnitInLos(unit, allyTeam), "unit on the platform should be visible")
		check("production", false, true, true)
		Spring.MoveCtrl.SetPosition(observer, 1329, 225, 6000)
	elseif frame == 400 then
		check("origin only", true, false, true)
		Spring.SetUnitSensorRadius(observer, "los", 0)
	elseif frame == 470 then
		check("lost contact", false, false, false)
		return true
	end
end

function gadget:GameFrame(frame)
	local ok, done = pcall(run, frame)
	if not ok or done then
		Spring.Echo("[LosBox] " .. (ok and "PASS" or "FAIL " .. done))
		SendToUnsynced("los_box_done")
		gadgetHandler:RemoveGadget(self)
	end
end
