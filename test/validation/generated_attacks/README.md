# Generated attack regression test

Run from the engine checkout with a Linux headless build, its base content,
a BAR development checkout and Quicksilver Remake 1.24. Choose a new output
directory. The runner links the game and map into an isolated data directory,
adds a test gadget and writes the engine log to `console.log` there.

```sh
python3 test/validation/generated_attacks/run.py \
    ./build-amd64-linux/spring-headless ./attack-test \
    --game /path/to/Beyond-All-Reason \
    --map /path/to/quicksilver_remake_1.24.sd7
```

The gadget exercises ground, fighter, bomber and builder Fight, ground and
air Guard, ground and air idle targeting, and a direct Attack as a control.
It checks the attack tag, internal flag, completion count, parent order and
Repeat state. Weapons are held on reload so only the test can kill a target.
The runner exits successfully when all nine rounds finish with
`[GeneratedAttacks] PASS`.

## Manual check

1. Enable Repeat on a tank and give it a long Fight order past an enemy.
   Wait until an Attack appears ahead of Fight.
2. Pause the tank with Wait and destroy the enemy. Inspect the queue.
   Wait and Fight should remain, with no attack against the deleted unit.
3. Resume and let the tank acquire another target. Move that target out of
   sight and radar range while keeping it alive. After the attack times out,
   Fight should continue without a separate Attack at the end of the queue.
4. Repeat with Guard, damaging the guarded unit to trigger retaliation.
   As a control, issue Attack directly against a live target and lose contact.
   That order should still repeat.
