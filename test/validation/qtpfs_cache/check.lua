-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
function gadget:GetInfo()
	return {name = "QTPFS cache check", layer = math.huge, enabled = true}
end

if not gadgetHandler:IsSyncedCode() then
	function gadget:GameFrame(frame)
		if frame == 365 then Spring.SendCommands("quitforce") end
	end
	return
end

local scout, blocker
function gadget:GameFrame(frame)
	-- Land near the west edge of All That Glitters v2.2.3.
	local x, z = 640, 1136
	if frame == 1 then
		local function create(name, pos)
			return assert(Spring.CreateUnit(name, pos, Spring.GetGroundHeight(pos, z), z, "east", 0))
		end
		scout = create("armflash", x)
		blocker = create("armsolar", x + 320)
		Spring.GiveOrderToUnit(scout, CMD.MOVE, {x + 876, 0, z}, 0)
	elseif frame == 95 then
		Spring.DestroyUnit(blocker, false, true)
	elseif frame == 180 then
		Spring.GiveOrderToUnit(scout, CMD.MOVE, {x, 0, z}, 0)
	end
	if frame > 0 and frame % 30 == 0 then
		local sx, sy, sz = Spring.GetUnitPosition(scout)
		Spring.Echo(string.format("[QTPFS test] %d %.4f %.4f %.4f", frame, sx, sy, sz))
	end
end
