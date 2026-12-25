-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html
-- In LuaUI or LuaMenu, call VFS.Include("font_wrap.lua")(font) with a loaded font.
return function(font)
	local rgb = string.char(17, 10, 250, 250)
	local extended = string.char(18, 1, 2, 3, 4, 5, 6, 7, 8)
	local green = Engine.textColorCodes.Color .. string.char(0, 255, 0)
	local reset = string.char(8)

	local function check(label, text, expected, lines)
		local wrapped, count = font:WrapText(text, 10000)
		assert(count == (lines or 1), label .. " line count")
		assert(wrapped == (expected or text), label .. " wrapped bytes")
	end

	check("plain", "AB")
	check("newline in RGB", "A" .. rgb .. "B")
	check("UTF-8 before RGB", "é" .. rgb .. "B")
	check("text and outline RGBA", "A" .. extended .. "B")
	check("reset", "A" .. rgb .. "B" .. reset .. "C")
	check("zero channels", green .. "LMB")
	check("line break", "é" .. rgb .. "B\nC", "é" .. rgb .. "B\r\nC", 2)
end
