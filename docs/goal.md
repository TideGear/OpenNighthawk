# OpenNighthawk project goal

**Limit this file to 9,000 characters.** Check the UTF-8 character count after edits with `py -c "from pathlib import Path; print(len(Path('docs/goal.md').read_text(encoding='utf-8')))"`. Trim before adding. Keep changing detail in the linked records.

Preserve DOS F-117A Nighthawk Stealth Fighter 2.0 in a lockstep-verified Windows recompilation and decompilation. Keep fixes-off behavior faithful and supported source installs read-only. Ship source-only setup. Keep game data, decoded assets, generated translations, ROMs, and private captures local under the [provenance rules](provenance.md). Follow [README.md](../README.md) and [recomplauncher.json](../recomplauncher.json).

## Current priority

Start at the stopping point in [handoff.md](../handoff.md), which keeps tasks, settings and evidence; reconcile dated notes with code.

**Current (11 Dec).** Released `v2026.12.09-2` (R95, R96); R97, R98, R100 fixed. R101 met 10 Dec: copy one picture ahead on its own thread, 2D picture beside the GPU setup, taskbar fixed; eight visible flights 60.0, none over 33.4 ms. 11 Dec: R102 clean dot-to-model swap with glide, precise far dots, half-pixel box and tracer (owner review); the airair slow picture is the copy's peak. Later 11 Dec: the copy's pool at 12 threads (20f028fe); airair's "1.13% late" were all inside the replay's seek (copy ahead off by design): counted from the seek's end, airair and long2 60.0 with none over 20.9 ms (most 18.3 and 19.1 ms). Towards 120 the copy's peak (about 14 ms at airair 6.92 G, 8.3 needed) is the open item; three lossless cuts gained nothing (docs/gpu-compositor.md Step 4). R103 speech fixed (`adlib-speech = dac`). Next: R104 map triangle (GitHub #5), then a cheaper copy towards 120 and zero added latency; R94 and R95 need other people's hardware or word. A3 scan spots not pursued (R99).

**Other open rows** in [owner-issues.md](owner-issues.md), adding no cost 4K/60 cannot carry. Prove each by "Picture correctness" and run `private/step6/gate.sh` alone. Review clips are headless.

**Remastered 4K/60+ (R39 closed, owner 7 Dec).** Quiet PresentMon `-Mode quick` on `84385B8B...` (`bg 1.67–2.54%`) qualified all 4 flights on try #1 (`0` drops across `113,689` frames, `0` multi-frame stalls outside Tab readbacks, `1` mid-flight `33.3 ms` miss in 32 min, `MsGPUActive` post-5s `p50 6.41–6.61 / p99 6.83–6.98 ms`); post-R90 `airair` `5.5–6.0 G` unsynced 4K `max 16.25 ms` (`0 >16.7`). Owner waived the 42-run visible matrix and 0.16 s 3D-entry ticks and closed **R39** ([GPU compositor audit](gpu-compositor.md)).

**Baseline.** The DOS loop and Phase 1 translation are established; their parity gates are regression checks.

## Whole-project scope

Use the [roadmap](roadmap.md) and topic records for the full inventory. Use `py tools/progress.py` for current scores and `--stale` to revisit affected estimates. A rounded score never closes a missing proof.

- **P1.** Keep the full DOS game loop, timing profiles, input, saves, devices and audio testable. Prove translated instructions against the interpreter and whole-game behavior against the independent references in the parity audit.
- **P2.** Track all-code naming, gameplay route coverage, and second-read accounting outside routes as separate obligations. Validate census inputs and base every claimed match on the required original-routine lockstep, instruction coverage, caught mutations and applicable route hashes. Fixture-only work earns no route credit. Keep declined bodies, unresolved static ranges, machine-option error paths and probable-dead code open until proved. Apply the original-by-design rules or dead/data certificates; include encoded code, the packed stub and indirect, interrupt, overlay and self-modifying paths. Use [progress.md](progress.md), [static-code-review.md](static-code-review.md), the census and the reviewed reference table for exact closure rules.
- **P3 gameplay and presentation.** Keep switchable fixes, recorded cadence and fix sets, save warnings, and fixes-off parity. Preserve recommended real-time play and explicit opt-in for QUIZ. Keep Presentation and Fixes independent. Preserve Original VGA scanout and N=1 redraw equality on corresponding game frames. Verify Remastered framing, depth, decals, extended scenery, coastlines, interpolation, HUD and MFDs, and CPU fallback. Remastered may differ in rasterization where picture and motion are preserved.
- **P3 host and distribution.** Cover settings, SETUP input, controller/HOTAS and remapping, key release across overlays, replays, screenshots, CRT and accessibility. Verify audio from guest call to mixed output across applicable DOS drivers and hybrid paths, including front end and debrief. Keep the [Phase 3 backlog](p3-handoff.md) in scope, including couch startup/exit, portable data, rotating logs, INI documentation, optional asset import and planned Mac visuals and lighting. Verify upgrade, retry and portable installs for Steam and GOG with isolated data. Test launcher changes through RecompLauncher.
- **P4.** Record human play and listening checks, independent references and physical hardware coverage. Label proxy measurements, missing hardware and open owner judgments.

## What counts as done

**Picture correctness.** Read the original routines and trace their output into the compositor. Reproduce the defect at recorded clocks with known settings and build. Compare against the original and the verified Remastered reference appropriate to the view. Check affected draw order, clipping, depth, palette and timing, including before/during/after short-lived effects and occlusion in both directions. Use distinct presented frames, scanner checks and live pacing where relevant. Require identical machine hashes for presentation-only work and document intentional picture differences.

**4K/60 acceptance.** Run the full fast path in a visible 3840 × 2160 window with vsync enabled and `F117_HIDDEN_WINDOW` unset. Use the seven-flight suite in the current handoff, including takeoff, demanding late flight, long and busy flights, and both theatre routes. Run four quiet runs per flight across two times of day and two under `private/partb/load.sh light`. Reject quiet runs with average background CPU above 3%. Time runs alone with a frozen build and exact settings recorded. Report the first five seconds separately and each billion-clock stretch afterward. Require CPU and GPU work below 10 ms, zero intervals over 16.7 ms after warm-up and zero over 33 ms including warm-up. Report quiet and loaded separately with frame-time percentiles, plus an unsynced throughput run.

**Regression gate.** Run focused checks and the applicable full gates against the candidate build. Check machine parity, picture guards and scanner evidence, and [host acceptance](host-acceptance.md) through the real app. For threading changes, also check copy isolation, repeatability and crashes. If the target proves unreachable, report failing routes, clocks, counts, traced bottlenecks and measured options.

## How to work

- Read the code, capture a baseline, and change one cause at a time. Exercise normal input, including SETUP answers, in end-to-end checks. Diagnose slow frames with `F117_SLOW_FRAME_TRACE` and `F117_WORKER_TIMING`. Prefer removing measured work to moving cost or latency between frames.
- Do not waste wall time. Iterate on hidden runs skipped to the moment, run independent checks side by side, overlap builds with long jobs and reuse evidence. Run timing alone; take the owner's screen only for visible timing that counts, and say so first.
- Build from PowerShell with `cmd.exe /c ".\tools\build.cmd"`. Keep C: tidy: put scratch work, captures and archives in fresh folders under `D:/F117A-Scratch-Files` with isolated saves (C: where speed matters), and delete them when done. Run long jobs in the background with a watcher. Check for leftover processes and stop only the PIDs identified as part of the run.
- Keep [README.md](../README.md) up to date with every change a player or a builder would notice.
- Record verified findings in the relevant audit, update owner-visible issue status, and keep the current handoff actionable. Record builds, inputs, commands, measurements and what remains unverified. Use `py tools/progress.py --title` for commit prefixes. Stage explicit paths, verify the staged diff, preserve owner edits, and commit and push verified changes under the owner's identity without AI attribution.
- Bring picture comparisons to the owner before changing visual defaults. Release only with explicit owner approval, always packaged properly for RecompLauncher via `tools/package-source.py` with a valid root `recomplauncher.json` checked against the RecompLauncher JSON Schema.

## Where the current facts live

| File | What it owns |
| --- | --- |
| [owner-issues.md](owner-issues.md) | Owner and player reports and confirmations |
| [renderer-motion-audit.md](renderer-motion-audit.md) and [wide-margin-audit.md](wide-margin-audit.md) | Picture evidence |
| [gpu-compositor.md](gpu-compositor.md) | Performance evidence |
| [parity-audit.md](parity-audit.md) and [bugs.md](bugs.md) | Original parity and switchable fixes |

To resume, use `/goal Follow docs/goal.md. Resume from the current stopping point in handoff.md.`
