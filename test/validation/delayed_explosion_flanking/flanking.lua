-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
function gadget:GetInfo()
	return { name = "Delayed explosion flanking regression", layer = 1000000, enabled = true }
end

if not gadgetHandler:IsSyncedCode() then
	function gadget:RecvFromSynced(name)
		if name == "flanking_test_done" then Spring.SendCommands("quitforce") end
	end
	return
end

local cases = { "immediate", "delayed", "reused", "moving", "ownerless", "self" }
local targets, hits = {}, {}
local blastFrame = 30

local function spawn(name, x, id)
	local u = assert(Spring.CreateUnit(name, x, 500, 800, 0, 0, false, false, id))
	Spring.MoveCtrl.Enable(u)
	Spring.MoveCtrl.SetPosition(u, x, 500, 800)
	return u
end

local function runCase(name, x)
	local target = spawn("corshiva", x)
	targets[target] = name
	Spring.SetUnitFlanking(target, "mode", 1)
	Spring.SetUnitFlanking(target, "dir", 0, 0, 1)
	-- Give the immediate and delayed hits the same accumulated mobility.
	Spring.SetUnitFlanking(target, "moveFactor", 0)
	Spring.SetUnitFlanking(target, "minDamage", 0.5)
	Spring.SetUnitFlanking(target, "maxDamage", 1.5)

	local sourceX = x - 150
	if name == "moving" or name == "ownerless" or name == "self" then
		local owner
		if name == "moving" then owner = spawn("armspy", sourceX) end
		if name == "self" then owner = target end
		Spring.SpawnExplosion(sourceX, 500, 800, 0, 0, 0, {
			owner = owner, damages = 100, explosionSpeed = 8,
			damageAreaOfEffect = 180, edgeEffectiveness = 1,
		})
		if name == "moving" then Spring.MoveCtrl.SetPosition(owner, x + 150, 500, 800) end
		return
	end

	local spy = spawn("armspy", sourceX)
	Spring.SetUnitWeaponDamages(spy, "selfDestruct", "explosionSpeed", name == "immediate" and 100 or 8)
	Spring.DestroyUnit(spy, true, false, nil, name == "reused")
	if name == "reused" then
		assert(spawn("armspy", x + 150, spy) == spy)
	end
end

function gadget:UnitDamaged(id, def, team, damage, paralyzer, weapon, projectile, attacker)
	local name = targets[id]
	if not name then return end
	local dirX = Spring.GetUnitFlanking(id, "dir")
	local delay = Spring.GetGameFrame() - blastFrame
	Spring.Echo("[Flanking]", name, delay, damage, dirX, attacker)
	hits[name] = { delay = delay, damage = damage, x = dirX, attacker = attacker }
end

local function check()
	for _, name in ipairs(cases) do assert(hits[name], "missing hit: " .. name) end
	local direct = hits.immediate
	assert(direct.delay == 0 and direct.x < -0.9 and direct.attacker, "immediate self-D")
	for _, name in ipairs({ "delayed", "reused" }) do
		local hit = hits[name]
		assert(hit.delay > 2 and hit.attacker == nil, name .. " attribution")
		assert(math.abs(hit.damage - direct.damage) < 0.01, name .. " damage")
		assert(math.abs(hit.x - direct.x) < 0.001, name .. " direction")
	end
	assert(hits.moving.x > 0.9 and hits.moving.attacker, "live attacker position")
	for _, name in ipairs({ "ownerless", "self" }) do
		assert(hits[name].x == 0 and hits[name].damage == 100, name)
	end
end

function gadget:GameFrame(frame)
	if frame == blastFrame then
		for i, name in ipairs(cases) do runCase(name, 512 * i) end
	elseif frame == blastFrame + 30 then
		local ok, err = pcall(check)
		Spring.Echo("[Flanking] " .. (ok and "PASS" or "FAIL " .. tostring(err)))
		SendToUnsynced("flanking_test_done")
	end
end
