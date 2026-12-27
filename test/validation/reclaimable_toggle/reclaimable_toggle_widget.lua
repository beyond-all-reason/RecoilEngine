-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
function widget:GetInfo()
	return {
		name = "Reclaimable toggle test",
		desc = "Ctrl+Alt+R toggles reclaimability on the traced object or selected unit",
		author = "RecoilEngine",
		layer = 0,
		enabled = true,
	}
end

local toggleKey = Spring.GetKeyCode("r")

function widget:Initialize()
	Spring.Echo("[ReclaimableTest] Ctrl+Alt+R toggles the unit or feature under the cursor.")
	Spring.Echo("[ReclaimableTest] With no object under the cursor, it toggles the first selected unit.")
end

function widget:KeyPress(key)
	if key ~= toggleKey then
		return false
	end

	local alt, ctrl = Spring.GetModKeyState()
	if not (alt and ctrl) then
		return false
	end

	local mouseX, mouseY = Spring.GetMouseState()
	local objectType, objectID = Spring.TraceScreenRay(mouseX, mouseY)

	if objectType ~= "unit" and objectType ~= "feature" then
		local selectedUnits = Spring.GetSelectedUnits()
		if #selectedUnits == 0 then
			Spring.Echo("[ReclaimableTest] No unit or feature targeted.")
			return true
		end

		objectType, objectID = "unit", selectedUnits[1]
	end

	local objectCode = (objectType == "unit") and "u" or "f"
	Spring.SendLuaRulesMsg(("reclaimable_toggle:%s:%d"):format(objectCode, objectID))
	return true
end
