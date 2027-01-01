-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
function gadget:GetInfo()
	return { name = "Generated attack checks", desc = "Attack lifetime and Repeat", author = "OpenAI Codex", layer = math.huge, enabled = true }
end

local rounds = {
	"queued", "death", "lost", "repeat off", "shared", "resume", "shared lost",
	"hidden death", "hidden queued",
}
local duration = 200

if not gadgetHandler:IsSyncedCode() then
	function gadget:GameFrame(frame)
		if frame == 5 then Spring.SendCommands({ "setmaxspeed 20", "setminspeed 20" }) end
		if frame == #rounds * duration + 5 then Spring.SendCommands("quitforce") end
	end
	return
end

local cases = {
	{ name = "ground fight", unit = "armstump", order = CMD.FIGHT },
	{ name = "fighter", unit = "armfig", order = CMD.FIGHT },
	{ name = "bomber", unit = "armthund", order = CMD.FIGHT },
	{ name = "builder", unit = "armcom", order = CMD.FIGHT, internal = true },
	{ name = "ground guard", unit = "armstump", order = CMD.GUARD },
	{ name = "air guard", unit = "armfig", order = CMD.GUARD, internal = true },
	{ name = "ground idle", unit = "armstump", internal = true },
	{ name = "air idle", unit = "armfig", internal = true },
	{ name = "manual", unit = "armstump", order = CMD.ATTACK },
}
local byID, failures = {}, 0
local round

local function check(case, condition, message)
	if condition then return end
	failures = failures + 1
	Spring.Echo("[GeneratedAttacks] FAIL " .. round .. " / " .. case.name .. " / " .. message)
end

local function spawn(name, x, z, team)
	local id = assert(Spring.CreateUnit(name, x, Spring.GetGroundHeight(x, z), z, "east", team))
	Spring.GiveOrderToUnit(id, CMD.FIRE_STATE, { 0 }, 0)
	for i = 1, #UnitDefs[Spring.GetUnitDefID(id)].weapons do
		Spring.SetUnitWeaponState(id, i, { reloadState = 10000 })
	end
	return id
end

local function setup(case, index)
	local x = (1 + (index - 1) % 3) * Game.mapSizeX / 4
	local z = (1 + math.floor((index - 1) / 3)) * Game.mapSizeZ / 4
	case.id = spawn(case.unit, x, z, 0)
	case.target = spawn(case.unit == "armfig" and "corhurc" or "armstump", x + 180, z, 1)
	case.goal = { x, 0, z + 1000 }
	case.done, case.tag, case.successorTag = 0, nil, nil
	byID[case.id] = case
	Spring.SetUnitLosMask(case.target, 0, 15)
	Spring.SetUnitLosState(case.target, 0, 15)
	Spring.GiveOrderToUnit(case.id, CMD.REPEAT, { round == "repeat off" and 0 or 1 }, 0)
	Spring.GiveOrderToUnit(case.id, CMD.MOVE_STATE, { 2 }, 0)
	if case.order == CMD.GUARD then
		case.guardee = spawn("armstump", x, z + 120, 0)
		if case.unit == "armfig" then
			Spring.AddUnitDamage(case.guardee, 1, 0, case.target)
		end
	end
end

local function issue(case)
	if case.order == CMD.GUARD then
		if case.unit == "armstump" then
			Spring.AddUnitDamage(case.guardee, 1, 0, case.target)
		end
		Spring.GiveOrderToUnit(case.id, CMD.GUARD, { case.guardee }, 0)
	elseif case.order == CMD.ATTACK then
		Spring.GiveOrderToUnit(case.id, CMD.ATTACK, { case.target }, 0)
	else
		Spring.GiveOrderToUnit(case.id, CMD.FIRE_STATE, { 2 }, 0)
		if case.order == CMD.FIGHT then
			Spring.GiveOrderToUnit(case.id, CMD.FIGHT, case.goal, 0)
		end
	end
end

function gadget:UnitCmdDone(id, _, _, cmd, params, _, tag)
	local case = byID[id]
	if case and cmd == CMD.ATTACK and tag == case.tag then
		case.done = case.done + 1
	end
end

local function interrupt(case)
	local front = Spring.GetUnitCommands(case.id, 1)[1]
	if not front or front.id ~= CMD.ATTACK or front.params[1] ~= case.target then
		check(case, false, "expected attack on " .. case.target .. ", got " .. (front and (front.id .. " " .. tostring(front.params[1])) or "empty"))
		return
	end
	case.tag = front.tag
	check(case, (front.options.internal or false) == (case.internal or false), "internal flag changed")
	Spring.GiveOrderToUnit(case.id, CMD.FIRE_STATE, { 0 }, 0)
	if round == "queued" or round == "hidden queued" or round == "shared" or round == "resume" then
		Spring.GiveOrderToUnit(case.id, CMD.WAIT, {}, 0)
		local successor
		if round == "shared" then
			Spring.GiveOrderToUnit(case.id, CMD.INSERT, { -1, CMD.ATTACK, 0, case.target }, CMD.OPT_ALT)
			local x, _, z = Spring.GetUnitPosition(case.target)
			successor = spawn(case.unit == "armfig" and "corhurc" or "armstump", x, z + 100, 1)
			Spring.SetUnitLosMask(successor, 0, 15)
			Spring.SetUnitLosState(successor, 0, 15)
			Spring.GiveOrderToUnit(case.id, CMD.INSERT, { 2, CMD.ATTACK, 0, successor }, CMD.OPT_ALT)
		end
		local queue = Spring.GetUnitCommands(case.id, -1)
		check(case, queue[1].id == CMD.WAIT and queue[2] and queue[2].tag == case.tag, "attack missing behind wait")
		if round == "shared" then
			check(case, queue[#queue].id == CMD.ATTACK and queue[#queue].params[1] == case.target, "shared attack missing")
			check(case, queue[3] and queue[3].params[1] == successor, "live attack missing")
			case.successorTag = queue[3] and queue[3].tag
		end
		if round == "resume" then
			Spring.GiveOrderToUnit(case.id, CMD.WAIT, {}, 0)
		end
	elseif round == "shared lost" then
		-- Let the first attack finish while the same target is still queued behind WAIT.
		Spring.GiveOrderToUnit(case.id, CMD.INSERT, { 1, CMD.WAIT, 0 }, CMD.OPT_ALT)
		Spring.GiveOrderToUnit(case.id, CMD.INSERT, { 2, CMD.ATTACK, 0, case.target }, CMD.OPT_ALT)
	end
	local lost = round == "lost" or round == "repeat off" or round == "resume" or round == "shared lost"
	if lost or round == "hidden death" or round == "hidden queued" then
		Spring.SetUnitLosState(case.target, 0, 0)
		local los = Spring.GetUnitLosState(case.target, 0)
		check(case, not los.los and not los.radar, "target still visible")
	end
	if not lost then
		Spring.DestroyUnit(case.target, false, true)
	end
end

local function verify(case)
	if not case.tag then return end
	local queue = Spring.GetUnitCommands(case.id, -1)
	local attacks, parent = 0, false
	for _, cmd in ipairs(queue) do
		if cmd.id == CMD.ATTACK then attacks = attacks + 1 end
		if cmd.id == case.order then parent = true end
	end
	local repeatManual = (round == "lost" or round == "resume") and case.order == CMD.ATTACK
	local paused = round == "queued" or round == "hidden queued" or round == "shared"
	check(case, attacks == ((repeatManual or round == "shared") and 1 or 0), "attacks remaining " .. attacks)
	check(case, case.done == (paused and 0 or 1), "callbacks for original tag " .. case.done)
	check(case, Spring.GetUnitStates(case.id)["repeat"] == (round ~= "repeat off"), "Repeat state changed")
	if round == "shared" then
		check(case, queue[1] and queue[1].tag == case.successorTag, "skipped live attack after wait")
	elseif paused or round == "shared lost" then
		check(case, queue[1] and queue[1].id == CMD.WAIT, "lost wait")
	end
	if case.order == CMD.FIGHT or case.order == CMD.GUARD then
		check(case, parent, "lost parent")
	end
end

function gadget:GameFrame(frame)
	if frame < 1 or frame > #rounds * duration then return end
	local step = (frame - 1) % duration + 1
	if step == 1 then
		round = rounds[math.ceil(frame / duration)]
		byID = {}
		for _, id in ipairs(Spring.GetAllUnits()) do Spring.DestroyUnit(id, false, true) end
	elseif step == 10 then
		for i, case in ipairs(cases) do setup(case, i) end
	elseif step == 60 then
		for _, case in ipairs(cases) do issue(case) end
	elseif step == 90 then
		for _, case in ipairs(cases) do interrupt(case) end
	elseif step == 120 and round == "shared" then
		for _, case in ipairs(cases) do
			local queue = Spring.GetUnitCommands(case.id, -1)
			check(case, queue[1].id == CMD.WAIT and queue[2] and queue[2].tag == case.successorTag, "wrong order behind wait")
			Spring.GiveOrderToUnit(case.id, CMD.WAIT, {}, 0)
		end
	elseif step == 175 and round == "shared lost" then
		for _, case in ipairs(cases) do
			local queue = Spring.GetUnitCommands(case.id, -1)
			check(case, queue[1].id == CMD.WAIT and queue[2] and queue[2].params[1] == case.target, "lost shared order")
			Spring.DestroyUnit(case.target, false, true)
		end
	elseif step == duration then
		for _, case in ipairs(cases) do verify(case) end
		Spring.Echo("[GeneratedAttacks] finished " .. round)
		if frame == #rounds * duration and failures == 0 then Spring.Echo("[GeneratedAttacks] PASS") end
	end
end
