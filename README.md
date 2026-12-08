# MCPSP render harness

PPSSPP under xvfb + llvmpipe on a GitHub runner, to capture screenshots of the
Minecraft Pocket Edition PSP port without a PSP or a local GPU.

`pspgame/` holds the EBOOT and the assets it needs at runtime (no audio: 85 MB
and the mixer degrades gracefully when the packs are missing).

Workflow: `.github/workflows/psp-render.yml` (workflow_dispatch + push).
