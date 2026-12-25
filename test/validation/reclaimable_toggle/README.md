# Reclaimable toggle test utility

This interactive utility requires an engine build with the reclaimability Lua
getters and setters.

Install `reclaimable_toggle.lua` in the test game's
`luarules/gadgets/` directory and `reclaimable_toggle_widget.lua` in its
`LuaUI/Widgets/` directory. Start a game with LuaRules and LuaUI enabled.

Point at a unit or feature and press **Ctrl+Alt+R** to toggle its
`isReclaimable` value. If the cursor is over terrain instead, the first
selected unit is toggled. The current state (or a read error) is reported in
the game log/console with the `[ReclaimableTest]` prefix. Feature reads follow
the engine's normal visibility checks, so test with a visible feature.
