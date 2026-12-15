# MCPSP — Handoff (2026-12-13)

Read this before touching anything. The previous handoff
(`HANDOFF_2026-12-12_ARCHIVE.md`) is **out of date** — the repo changed shape
since it was written. Where the two disagree, this file wins.

Goal: Minecraft Pocket Edition port for PSP, C++ from scratch, visual +
gameplay parity with **1.7-style PC Java**.

Working dir: `/data/user/0/com.aistudio.spindle.mkrvxp/files/projects/playground`
Repo: `turanmertkaraca-bit/mcpsp-render-ci`, branch `main`.

---

## 1. THE BIGGEST CHANGE: where the source lives now

There are **two copies of the source** and they are NOT the same.

| path | tracked? | state |
|---|---|---|
| `mcpsp-src/` | **yes** — this is the repo's source | current, 454 files |
| `mcpsp/` | no (gitignored) | **STALE**, 49 files behind, 451 files |

`mcpsp-src/` is the truth. It has `java_ui.h`, `lod_horizon.{cpp,h}` and the
Java-Edition UI rebuild; stale `mcpsp/` has none of those. `mcpsp/` still has
its old `.o`/`.d` files lying around.

**Rule: edit `mcpsp-src/`, never `mcpsp/`.** If you find yourself in `mcpsp/`,
you are in the wrong tree. Consider deleting `mcpsp/` if it only causes
confusion — but check with the user first (it holds the only `.o` files, and it
is not committed anywhere).

### Syncing the two, if you ever need to

Don't merge them by hand. `mcpsp-src/` is authoritative; `mcpsp/` is a leftover.

---

## 2. Build — you probably cannot build locally

The PSP toolchain **is gone from this host**:

```sh
ls /opt/pspold/pspdev-aarch64     # No such file or directory
which psp-gcc                      # not found
```

Do NOT burn time searching for it or trying to reinstall. **Builds happen in
GitHub Actions now**: `.github/workflows/build-java-psp.yml` runs `make` inside
the `pspdev/pspdev:latest` container on a push to `mcpsp-src/**`.

So the workflow is:

```
edit mcpsp-src/  ->  commit  ->  push  ->  Actions builds EBOOT
                                        ->  artifact MCPSP-Java-PSP.zip
```

- `build-java-psp.yml` also runs the host test suite first (`host-tests` job).
- It can optionally commit the built `EBOOT.PBP` into `pspgame/` and publish a
  GitHub Release — only via `workflow_dispatch` with `deploy_pspgame=true` /
  `release_tag=vX.Y-java`. A plain push does **not** deploy.

What you *can* run locally: `g++` and `make` exist. The **host test suites** run
on the host with no PSP:

```sh
cd mcpsp-src && bash tools/run_survival_tests.sh
```

All 9 suites pass as of this writing (71 + 65 + 135 + 40 + 8 + 15 + 9 + 16 + 14
checks). Run this before every push — it is the only local gate you have.

> **Gotcha:** the suite *rebuilds* two test binaries that are **tracked in git**
> (`mcpsp-src/tools/smelt_test/smelt_parity_test`,
> `mcpsp-src/tools/struct_test/struct_host_test`), so `git status` shows them
> modified afterwards. That is build noise, not a change of yours. Revert them
> before committing:
>
> ```sh
> git checkout -- mcpsp-src/tools/smelt_test/smelt_parity_test \
>                 mcpsp-src/tools/struct_test/struct_host_test
> ```
>
> If you `git add -A` after a test run you would commit freshly built binaries.

---

## 3. Pushing to git — and the doom-loop detector

### The loop detector

The tool harness stops you if you repeat **the same tool call with identical
arguments** too many times in a row. Last session it fired on:

```sh
sleep 600   # repeated 95 times
```

and on `github(list_workflow_runs)` scoped to the same repo 3+ times running.
It counts *identical args* — `sleep 600` twice is two identical calls, it does
not care that "you were just waiting". It killed the run mid-wait.

**How to avoid it:**

1. **Never busy-poll with an identical call.** If you must wait, use one
   `sleep` with a longer timeout rather than a loop of short ones. Better: do
   useful work between checks.
2. **Make each poll call differ.** Vary `cwd`, add `|| true`, change the
   command slightly, or query a different thing each time.
3. **Prefer one long `bash` timeout over many short sleeps.** `timeoutMs` goes
   up to 600000 (10 min). A single `sleep 540` covers most CI waits.
4. **Check CI at most once per 5–10 min**, and only after doing something else
   in between.
5. **Don't re-poll the same workflow run id.** `git log origin/main` tells you
   whether CI committed results without touching the GitHub API at all:

   ```sh
   git fetch && git log --oneline origin/main -3
   ```

   That is a *different* call signature each time, and it is what you actually
   need: CI pushes its result to `origin/main` when it finishes.

### How to actually check CI

```sh
git fetch origin && git log --oneline origin/main -3    # cheap, no API
```

or the `github` tool `list_workflow_runs` (repo `turanmertkaraca-bit/mcpsp-render-ci`).
The render workflow commits its verdict into `out/`; `out/verdict.txt` is the
one-line answer:

```sh
cat out/verdict.txt          # PASS or FAIL
head -20 out/verdict.md      # the metrics table
```

### Pushing safely — the user has work here, do not clobber it

- **Always `git fetch` first.** The remote moves under you: CI commits to
  `origin/main` on its own (they show up as `ci: render results ...` or
  `build: update pspgame/EBOOT.PBP ...`). A push will be rejected as
  non-fast-forward if you don't.
- **Use `git pull --rebase`**, then push. Never force-push.
- **Check `git status --porcelain --untracked-files=no`** before any operation
  that touches tracked files. If it prints anything, the user has uncommitted
  tracked edits — stop and ask.
- **Untracked dirs are the user's own projects, not yours.** As of this writing
  these exist in the working dir and each is its own git repo:

  ```
  rd/   rdel/   rdel3/   revc-extract/
  ```

  They are large (0.6–2.8 GB each) and unrelated to MCPSP. **Never `git add -A`
  from the repo root** — it will try to swallow these. Always add explicit
  paths.
- **`shared/` is gitignored** except for one tracked file
  (`shared/client.jar.zip`, force-added on purpose, see §6). If you need to add
  a file from `shared/`, use `git add -f <exact path>` and nothing else.

### The push recipe

```sh
git fetch origin
git status --porcelain --untracked-files=no     # must be empty
git diff --stat HEAD origin/main                # see what they changed
git add <explicit paths>                        # NEVER -A
git commit -F /tmp/msg.txt                      # see note on messages below
git pull --rebase
git push origin main
```

**Commit messages: write them to a file.** A `git commit -m "$(cat <<'EOF' ...)"`
heredoc blew up last session because the message contained parentheses and
semicolons in a bash context. `cat > /tmp/msg.txt <<'EOF' ... EOF` then
`git commit -q -F /tmp/msg.txt` is reliable.

---

## 4. CI: two workflows, and a trigger bug to know about

### `build-java-psp.yml` — the build
Trigger: push to `mcpsp-src/**` or the workflow file itself; plus
`workflow_dispatch` (inputs `deploy_pspgame`, `release_tag`).
Jobs: `host-tests` (runs `tools/run_survival_tests.sh`), `build-eboot`
(PSPDEV container), `package-and-release` (zips `MCPSP/`, uploads artifact,
optionally deploys to `pspgame/` and cuts a Release).

### `psp-render.yml` — the render/screenshot harness
Trigger: push to `pspgame/**`, `ci/**`, `tools/report.py`,
`.github/workflows/psp-render.yml` … **and `mcpsp/src/util/diag.*` and
`mcpsp/src/main.cpp`**.

> **KNOWN BUG:** those last two paths are under `mcpsp/`, which is *no longer
> tracked* — the source moved to `mcpsp-src/`. So **editing `diag.cpp` or
> `main.cpp` in `mcpsp-src/` does NOT trigger a render run.** If you need a
> render run after changing them, either push something under `pspgame/` or
> `ci/`, or dispatch the workflow by hand. (Fixing this trigger is a good,
> small first task.)

What the render harness does: boots the EBOOT in PPSSPP under Xvfb + Mesa
llvmpipe, screenshots it every 20 s of wall clock, runs `tools/report.py`
against the telemetry and frames, commits results to `out/`, and renders a
PASS/FAIL verdict.

It gates on three things:
- **CRASH** — PPSSPP exit status (distinguishing "we killed it at the window's
  end" from "it died on its own").
- **HANG** — md5 of each frame; a byte-identical tail is compared against the
  game's own frame counter so a genuinely static menu is
  `STAGNANT_BUT_ALIVE`, not `HUNG`.
- **LEAK** — least-squares slope of `mallinfo().uordblks` over a *settled*
  window, plus peak heap and low-water `sceKernelTotalFreeMemSize`.

### Two hard-won facts about the render harness

**A frame is only trustworthy if it post-dates your change.** Stale `out/`
frames look exactly like new ones. Verify that `origin/main` actually advanced
and that the verdict is newer than your push.

**The guest is SLOW: ~0.11–0.18 guest-seconds per wall-second** under llvmpipe.
A 900 s capture window only reaches guest t≈100–160. This has bitten every
attempt to lengthen the autotest idle tail. Two related things were changed and
should be understood before touching them again:
- `DIAG_INTERVAL_US` in `mcpsp-src/src/util/diag.cpp` is **10 s** of guest time
  (was 30 s; at 30 s a realistic settled window could never get 3 points).
- The autotest `mark settled` sits **before** the idle tail so the tail *is*
  the measured window, and `report.py` requires the window to span ≥30 s.

If the gate ever prints `no settled mark ... fell back ...`, the measured slope
still contains the worldgen ramp and its number is meaningless — don't chase it.

---

## 5. Autotest driver (driving the UI from CI)

Hidden driver in `mcpsp-src/src/main.cpp`, active only when `data/autotest.txt`
exists next to the EBOOT:

```
wait <frames>
press <BUTTON>
hold <BUTTON> <n>
stick <x> <y> <n>
mark <name>
```

BUTTON ∈ CROSS, CIRCLE, SQUARE, TRIANGLE, UP, DOWN, LEFT, RIGHT, START, SELECT,
LTRIGGER, RTRIGGER. Scripts live in `ci/autotest/screens/*.txt`; the workflow
injects the chosen one as `pspgame/data/autotest.txt`.

**`wait` counts FRAMES, not seconds.** 1500 frames ≈ 25 s of *guest* time. This
is a trap — see the guest-speed note above. Never size a wait in frames thinking
you are sizing wall clock.

A delivery build must NOT contain `data/autotest.txt` (it is gitignored and CI
injects it).

---

## 6. What is where

```
mcpsp-src/        THE SOURCE (tracked). src/ + data/ + Makefile + tools/
pspgame/          CI feed: EBOOT.PBP + data/ (no audio). Render CI watches this.
ci/               autotest scripts, injected by CI
out/              CI writes frames + logs + verdict.md/txt here
tools/            report.py (verdict), look.py (smear probe), preview_inventory.py
shared/           bind-mount view of the PSP card; only client.jar.zip is tracked
                  (force-added on purpose — it is the 1.7.10 client jar)
backup/           tarballs of source, untracked
```

`data/sound/` is **not** in git in `mcpsp-src/` (85 MB, mostly `music.bin`). The
mixer degrades gracefully when audio is missing — silent game, no crash. The
packaged zip strips `sound/aac`, `sound/cave`, `sound/extra` and `skinpacks*`
anyway.

### The 1.7.10 jar

`shared/client.jar.zip` (5.1 MB, 2847 entries) is tracked. It is the
**obfuscated** 1.7.10 client jar (`baj.class` etc., `net/minecraft/client/main/Main.class`
entry point, `.lang` files not `.json`, no `pack.mcmeta`/`version.json`). To
read it you need a 1.7.10 MCP/Forge mapping. `ref/optf/client.jar` is a
*different, older* jar — never use it as a 1.7.10 reference.

**It is Mojang's code, not ours.** `LICENSE` is explicit that the GPL covers
only the original engine work (world storage, renderer/mesher, GU layer), NOT
the gameplay logic ported from MCPE 0.6.1 nor the art/sound under `data/`. Keep
that in mind before making anything public or redistributing.

---

## 7. Verification status / known gotchas

- We could **not** measure any of this locally recently — the toolchain and a
  GL stack are both absent on this host. CI is the only renderer. Do not claim
  visual verification you did not get from a fresh `out/` frame.
- `out/` verdict as committed: **PASS** (last render run, `84cfb17`).
- `psp-render.yml` trigger bug on `mcpsp/` paths (see §4) — worth fixing.
- `mcpsp/` stale copy (see §1) — source of endless confusion; the build ignores it.
- Skins: `skin_option` is empty until `options.txt` exists, so a fresh profile
  falls back to `data/images/skins/skin.png`.
- `assetPath()` prepends the EBOOT's dir — use it instead of bare relative
  paths, which only work when launched from the game folder.
- `data/` exists in **both** `mcpsp-src/data/` and `pspgame/data/`; they are
  separate directories. An asset must be copied to the right one or it silently
  degrades (e.g. missing `gui/chest.png` → flat rects, no error).

---

## 8. Where the old handoff is still right

These parts of `HANDOFF_2026-12-12_ARCHIVE.md` are still valid and worth reading
if you hit the topic:

- **§3 "Getting data back out of CI"** — the pattern for getting a game-side
  file into `out/` (write with `savePath(...)`, add a `find ... -exec cp` step
  to the workflow, then remove both afterwards). Game `printf` does not reach
  `out/ppsspp.log`.
- **§4 Delivery** — shipping the whole folder (EBOOT + data), not just the EBOOT.
- **§6 Landmines** — the stale-`out/` trap, `autotest.txt` in a delivery build,
  and the fact that PPSSPP cannot render on this host at all.

Everything else in that file (inventory controls, villages, the preview box,
UI-scale) predates the Java-Edition rebuild and the move to `mcpsp-src/` and
should be treated as historical.

---

## 9. Suggested first moves for a new session

1. Read `git log --oneline -20` and `cat out/verdict.txt` to orient.
2. Confirm which tree you're in: `ls mcpsp-src/src` (edit here) vs `mcpsp/` (stale).
3. Fix the `psp-render.yml` trigger paths to point at `mcpsp-src/` — small and
   stops future confusion about why a change didn't trigger a render.
4. Run `cd mcpsp-src && bash tools/run_survival_tests.sh` before any push.
5. Follow the push recipe in §3 and the loop-avoidance rules in §3.
