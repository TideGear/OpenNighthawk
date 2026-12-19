# OpenNighthawk project goal

**Limit this file to 9,000 characters.** Check the UTF-8 character count after edits with `py -c "from pathlib import Path; print(len(Path('docs/goal.md').read_text(encoding='utf-8')))"`. Trim before adding. Keep changing detail in the linked records.

Preserve DOS F-117A Nighthawk Stealth Fighter 2.0 in a lockstep-verified Windows recompilation and decompilation. Keep fixes-off behavior faithful and supported source installs read-only. Ship source-only setup. Keep game data, decoded assets, generated translations, ROMs, and private captures local under the [provenance rules](provenance.md). Follow [README.md](../README.md) and [recomplauncher.json](../recomplauncher.json).

## Current priority

Start at the stopping point in [handoff.md](../handoff.md), which keeps tasks, settings and evidence; reconcile dated notes with code.

**Current work (14 Dec).** Preserve the verified 4K/60 path, R102 HUD, [R103 audio](r103-audio.md), R104 and R105 SEA. R106 applies to both Remastered modes per owner. Use Original and matched code as references while preserving Remastered shoreline corrections. High-refresh mode defaults off. See [120 Hz plan](r101-120-plan.md). The earlier sweep lacked the far vertex shader. Real GPU draws verified. R106 visually approved. Release held for [Airair 4K/60 misses](frame-benchmark.md#14-december-release-checks). Fix and verify before publishing. Then resume 120 Hz tuning. Long2 and Airair exceed budget, Today is marginal. Preserve the 8.33 ms worker target. R106 Runway check matched all 24 changed pixels at Maximum against Remastered at Original distance. Preserve both historical and R106 references per [renderer checks](../tools/renderer_bench/README.md). Physical display is 4K/60 only.

**Remastered 4K/60+ (R39 closed, owner 7 Dec).** Quiet PresentMon `-Mode quick` on `84385B8B...` (`bg 1.67–2.54%`) qualified all 4 flights on try #1 (`0` drops across `113,689` frames, `0` multi-frame stalls outside Tab readbacks, `1` mid-flight `33.3 ms` miss in 32 min, `MsGPUActive` post-5s `p50 6.41–6.61 / p99 6.83–6.98 ms`); post-R90 `airair` `5.5–6.0 G` unsynced 4K `max 16.25 ms` (`0 >16.7`). Owner waived the 42-run visible matrix and 0.16 s 3D-entry ticks and closed **R39** ([GPU compositor audit](gpu-compositor.md)).

**Baseline.** The DOS loop and Phase 1 translation are established; their parity gates are regression checks.

## Whole-project scope

Use the [roadmap](roadmap.md) and topic records for the full inventory. Use `py tools/progress.py` for current scores and `--stale` to revisit affected estimates. A rounded score never closes a missing proof.

- **P1.** Keep the full DOS game loop, timing profiles, input, saves, devices and audio testable. Prove translated instructions against the interpreter and whole-game behavior against the independent references in the parity audit.
- **P2.** Track all-code naming, gameplay route coverage, and second-read accounting outside routes as separate obligations. Validate census inputs and base every claimed match on the required original-routine lockstep, instruction coverage, caught mutations and applicable route hashes. Fixture-only work earns no route credit. Keep declined bodies, unresolved static ranges, machine-option error paths and probable-dead code open until proved. Apply the original-by-design rules or dead/data certificates; include encoded code, the packed stub and indirect, interrupt, overlay and self-modifying paths. Use [progress.md](progress.md), [static-code-review.md](static-code-review.md), the census and the reviewed reference table for exact closure rules.
- **P3 gameplay and presentation.** Keep switchable fixes, recorded cadence and fix sets, save warnings, and fixes-off parity. Preserve recommended real-time play and explicit opt-in for QUIZ. Keep Presentation and Fixes independent. Preserve Original VGA scanout and N=1 redraw equality on corresponding game frames. Verify Remastered framing, depth, decals, extended scenery, coastlines, interpolation, HUD and MFDs, and CPU fallback. Remastered may differ in rasterization where picture and motion are preserved.
- **P3 pace and settings (owner, 18 Dec).** Default (fixes on): the smoothest play that neither runs too fast nor breaks game logic. Fixes off: the original's pace and logic as on ideal period hardware (an era PC, held to 86Box), not a modern PC's speed. Players may override either and break things on purpose. Settings stay understandable to non-technical players; technical controls live under Advanced. The setup wizard asks only Recommended or Original and says every choice can be changed later in the ` menu.
- **P3 host and distribution.** Cover settings, SETUP input, controller/HOTAS and remapping, key release across overlays, replays, screenshots, CRT and accessibility. Verify audio from guest call to mixed output across applicable DOS drivers and hybrid paths, including front end and debrief. Keep the [Phase 3 backlog](p3-handoff.md) in scope, including couch startup/exit, portable data, rotating logs, INI documentation, optional asset import and planned Mac visuals and lighting. Verify upgrade, retry and portable installs for Steam and GOG with isolated data. Test launcher changes through RecompLauncher.
- **P4.** Record human play and listening checks, independent references and physical hardware coverage. Label proxy measurements, missing hardware and open owner judgments.

## What counts as done

**Picture correctness.** Read the original routines and trace their output into the compositor. Reproduce the defect at recorded clocks with known settings and build. Compare against the original and the verified Remastered reference appropriate to the view. Check affected draw order, clipping, depth, palette and timing, including before/during/after short-lived effects and occlusion in both directions. Use distinct presented frames, scanner checks and live pacing where relevant. Require identical machine hashes for presentation-only work and document intentional picture differences.

**4K/60 acceptance (R101).** Use default Remastered, Maximum distance, 3840 × 2160, vsync and all eight flights in the handoff. Ask before visible runs. Separate seek, first five seconds, flight and transitions. Report every interval exceeding 1.25 frame budgets, including isolated hitches. Only the 2D-to-3D transition is exempt. Target 60 fps with zero hitches during 3D play, including warm-up, no audio starvation or lost game time. Report CPU, GPU, synchronization and software latency separately. A hidden run cannot qualify display pacing.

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
