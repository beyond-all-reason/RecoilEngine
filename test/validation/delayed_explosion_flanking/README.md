# Delayed explosion flanking

Regression for [Recoil #4033](https://github.com/beyond-all-reason/RecoilEngine/issues/4033).
Use a disposable BAR development game with default damage settings. Place
`flanking.lua` in its `luarules/gadgets/` directory and start a local game on
Supreme Isthmus v2.1 with a player on team 0 and `deathmode=neverend`.
The gadget ends the game automatically. Look for `[Flanking] PASS` in
`infolog.txt`.

The test detonates Ghosts at the same distance from separate Shivas. Only the
shockwave speed changes between the immediate and delayed hits. The targets
use a fixed amount of flanking mobility and a minimum damage factor of 0.5
to make the damage difference visible. Both hits must produce the same EMP
damage and direction, even when a new unit takes the deleted Ghost's ID.

A moving attacker must still use its position at impact. Ownerless blasts
and self-damage must leave the target's flanking direction unchanged.
