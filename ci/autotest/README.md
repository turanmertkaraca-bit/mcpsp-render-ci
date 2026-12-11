# Autotest scripts

The game reads `data/autotest.txt` next to the EBOOT, one directive per line:

| directive | meaning |
| --- | --- |
| `wait <frames>` | hold nothing for N frames |
| `press <NAME>` | tap for 2 frames |
| `hold <NAME> <n>` | hold for n frames (menu auto-repeat fires while held) |
| `mark <name>` | write a `mark` row to `diag.txt` -- a checkpoint the report shows |
| `stick <LX> <LY> [n]` | drive the left analog stick (0..255, 128 centred) for n frames (default 30) |
| `# ...` | comment |

`<NAME>` is either a raw PSP button (`CROSS`, `CIRCLE`, `START`, `DOWN`,
`LTRIGGER`, ...) or a **logical action**: `ACT_INVENTORY`, `ACT_CRAFT`,
`ACT_DROP`, `ACT_THIRDPERSON`.

## Use the logical names

A logical name is resolved through the active control scheme when the directive
runs, so one script follows the player's bindings instead of hard-coding a
button. It also survives the two known input quirks:

* **The LTRIGGER/sentinel bug.** `player.cpp` currently opens the inventory
  only when `LTRIGGER` is pressed *and* the hotbar selection equals the
  sentinel `HOTBAR_SLOTS` (8). The old script scrolled there with `press LEFT`.
  `ACT_INVENTORY` bypasses that branch entirely, so it works before and after
  agent 2's fix. `screens/inventory_workaround.txt` keeps the old dance so the
  buggy path stays exercised.
* **Layout 1/2/3 remapping.** On layout 0 every `ACT_*` is unbound, so
  `controlSchemeButtonFor()` returns 0 and the script injects the logical bit;
  `controlSchemeRemap()` is the identity there, so it reaches the game intact.
  Layouts 1-3 bind other buttons and `controlSchemeRemap()` would strip a bare
  logical bit, so these scripts assume **layout 0 (default)**. On a pad layout
  `ACT_INVENTORY` is a LTRIGGER+RTRIGGER combo, and the script format has no
  "hold two buttons in one frame" directive -- use the workaround script.

## Swapping screens

Scripts are plain files; the harness copies the one named by the workflow's
`autotest` input over `data/autotest.txt`. To capture a different screen, drop
a file here with the same directives, ending in a long `wait` so the leak
slope has idle data:

```
screens/chest.txt, screens/craft.txt, screens/furnace.txt, ...
```

Minimum shape of any new script: reach the screen, `mark` it, hold still for a
few thousand frames, `mark` again. The harness needs the quiet tail to tell
"idle screen" from "hung loop".

## Combo bindings (layouts 1 and 2)

`controlSchemeCombos()` turns LTRIGGER+RTRIGGER held *in the same frame* into
`ACT_INVENTORY` on those layouts. The script format has no "hold two buttons"
directive, so those layouts need either a script-engine change or the
`screens/inventory_workaround.txt` path. Scripts here assume layout 0.

## Movement needs `stick`, not `hold`

In-game movement is **analog only**: `LocalPlayer::aiStep` reads `pad.Lx`/`pad.Ly`.
The d-pad `LEFT`/`RIGHT` are bound to hotbar cycling, so `hold LEFT` moves the
*selection*, not the player. Any script that needs to actually walk -- and in
particular any stability soak, which must cross chunk boundaries to exercise
streaming, eviction and mob spawning -- has to use `stick`.

With 128 centred:

| directive | effect |
| --- | --- |
| `stick 128 0 120` | forward |
| `stick 128 255 120` | backward |
| `stick 0 128 120` | left |
| `stick 255 128 120` | right |
| `stick 128 128 30` | centred (deadzone 0.20, so no drift) |

Values outside 0..255 are clamped, not rejected.
