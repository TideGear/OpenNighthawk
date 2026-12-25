# Terrain masking: a plan for an optional feature

**Status, 24 December 2026, 18:30: approved in full by the owner (16:56 to 16:59); stages 3 and 4 are written on the branch `terrain` and only partly checked. None of it is in master, and it stays out of the release `v2026.12.24`.**

## Where the work stands

**Written** (branch `terrain`, worktree `D:/f117-wt/terrain`, generated code in `C:/Users/Tideg/f117-recomp-local/gen-terrain`; build with `tools\build.cmd -DF117R_GEN_DIR=C:/Users/Tideg/f117-recomp-local/gen-terrain`; it built without errors at 18:07):

- `src/fixes/sight.c`: the line test. `src/fixes/fixes.c`: the option `TERRAIN` with 16 hooks (addresses in [bugs.md](bugs.md)), all six places.
- The setting `terrain-masking = original|realistic`, `--terrain-masking`, the settings menu row, the launcher's setting, and the question on the first start (`src/host/ask.c`, `terrain_ask` in `main.c`). It never asks with a hidden window, a dummy video driver, autotests, replays or without a settings file; `F117_ASK_SCRIPT` forces and answers it in tests.
- The setup wizard's explanation and question. README, settings.md, setup-user-guide.md, bugs.md, f117a.example.ini.

**To tell the owner:** unattended setup writes `realistic` for a new install, but `original` with `-PlayStyle original`; an unattended update leaves a missing choice open, so the game asks once at its first start.

**Checked:** the wizard, 15 of 15 cases with a stand-in for the build (`D:/F117A-Scratch-Files/tmp/tm/wiz/wiz.py`: yes, no, Enter, a typo, kept settings, unattended, launcher). `test_settings` passes.

**Not checked yet, in this order:**

1. Rebuild: `int7.py` changed the question's wording, `test_ask.c` (its limit for the last text line failed before the change) and `check_terrain.c` (it took over two minutes and was stopped before it printed a result; a theatre is now copied from prepared bytes). Then `test_ask`, `check_terrain D:/GOG/F-117A` (all groups, both engines; it has never finished), `test_settings`, `tests/test_fix_defaults.py --app ... --runner ...`, `tools/settings_acceptance.py`.
2. The game's line test against the Python one: `check_terrain D:/GOG/F-117A lines > L`, then `D:/F117A-Scratch-Files/tmp/tm/cmpnew.py L`.
3. Whole missions, off and on: in `D:/F117A-Scratch-Files/tmp/diff/`, `JOBS=jobst.txt bash runt.sh all "green regular veteran elite"`, the same with `tm` (on) and `tmsq` (on, and the weak squares count as ordinary land). `flyt.py` records alarms (jumps of the countdown `[3D90]`), seconds under alarm, seconds seen (`[B080]`, the number of units that had the jet in the last pass), launches, hits, mission done. Results in `outt/`. Never run yet.
4. Flights that hide on purpose: `hide.py TAG LEVEL THEATRE TENSION TYPE SEED FIXSET 600`; `plan.py` finds a low way with mountains between the jet and the radars. Results in `outh/`. Never run yet.
5. **The weak squares** (strength 0 and 4): decide from 3 and 4. If they are to count as ordinary land, the hook belongs at `55F2` (after `and ax,0Ch`): treat 0 and 4 as 8. Only `5582` reads those two bits; the grid's other bits are the ground colour (3) and the SA-14 troops (10h).
6. Photo and laser-bomb missions in hills; D167, D168, D170, D174, SA14 and D4 with it on.
7. The first-start question with keyboard, mouse and gamepad, windowed and full screen (hidden by script first; ask before a visible run). One full run of the real wizard.
8. Pictures for the owner: one hidden and one visible case, with the map.
9. 4K/60 on the eight flights, off and on, against the release build: `D:/F117A-Scratch-Files/hitch1219/hitch8.py` (visible: ask right before).
10. Merge into master (the Watch fix, R135, is in both and identical), owner-issues row R136, full gate, push, CI, ONTests, handoff, report.

## Origin

Drawn up for the owner on 21 December 2026 and kept only in that session's log until
23 December, when the owner asked for it. It is a new realism feature, not a bug fix, so it has its own setting.
The same evening the owner said they are interested in possibly building it, and asked for it to be kept in mind during the second read: see the last section.

## What the game does now

No radar in the game checks whether a mountain stands between it and you. Each theatre is a grid of 16 x 16 squares, 32 km each, and every square
has a radar strength: 0, 4, 8 or 12. Only the square **your jet is in** counts (VGAME `5582`), from every direction and at every height.

| Situation | Result today |
|---|---|
| A mountain directly between you and a radar | No effect |
| Hiding low behind a mountain in an ordinary square | The radar sees you as well as ever |
| Flying through a square marked as mountains (4) | Every radar signal is a third as strong as over water |
| Flying at 30,000 feet over a square marked 0 | No radar signal at all |

The original routine was run 768 times with different sensors, heights and neighbouring squares. It read one square each time, always the jet's own.

The numbers follow the scenery, but only roughly:

| Strength | Squares | Tallest thing in the square is a mountain |
|---|---:|---:|
| 0 | 20 | 17 (85%) |
| 4 | 210 | 184 (88%) |
| 8 | 1,371 | 567 (41%) |
| 12 | 703 | 25 (4%) |

So the designers did mean mountains to hide you. That is why D6, our change to the twenty zero squares, was retired. `tools/d6_terrain.py` lists every square.

## The proposal

One setting, **Terrain masking**, with two choices:

| Choice | What it does |
|---|---|
| Original (default) | The game's own grid, unchanged |
| Realistic | A mountain between you and a radar, a heat-seeker or an enemy pilot blocks its view, for both sides |

It would work the same in the Original, Enhanced and Remastered pictures, and be stored in recordings, so that replays stay exact.

### Rules

1. **The same world for both sides.** What hides you from them hides them from you.
2. **Losing sight is not forgetting.** An alarm already raised stays raised, and a missile's launcher loses you only while its view is blocked.
3. **No invented difficulty.** No stronger radars, faster missiles or extra enemies to make up for it. Measure first.
4. **Mountains and hills only.** Clouds, flat ground patches, trees and single buildings do not block a radar.

### What changes where

| Part of the game | Change |
|---|---|
| Ground radars (`528D`) and aircraft radars (`63F2`) | No new detection through a mountain. A high-flying fighter can see over one |
| Seeing you by eye (`6559`) | Blocked by mountains |
| Radar missiles | They already need their launcher to track you beyond 8 km (`71C8`), so a blocked launcher stops guiding them |
| Heat-seekers (`7243`) | They cannot follow you through a mountain |
| Your own target lock and cameras | Blocked in the same way |

### The hard question: the old grid

Keeping the grid **and** adding real blocking would count the same mountain twice. Dropping it would lose the difference between water, plains and woods.

**Recommendation:** keep the grid for open country and water (8 and 12), but in Realistic mode treat 0 and 4 as ordinary land, because the mountains
themselves then do the hiding. High above a mountain you would be seen; behind it you would not. Try it first with the grid untouched, to have something to compare with.

## What has changed since December 21

- **D170 (built)** ended detection without a radar signal. In the 20 zero squares no radar can detect you any more, at any height, so these squares are now perfect
  cover. That makes the question above matter more.
- **D167 and D125 (approved, wave 2)** make missiles and other aircraft meet mountains reliably. The first draft of this plan had that as a stage of its own. It is no
  longer needed here.
- **D168 and D174 (built)** settle which missiles need their launcher, which the table above relies on.

## Stages

Each stage stands alone and can be stopped after.

1. **A height map.** Work out each theatre's mountain heights once, when it loads, from the game's own scenery files. A single "is this point inside a mountain?" test with
   the game's own code takes 0.4 to 0.8 ms, far too slow for many points along many lines. Show the result over the map and compare it with the cockpit's own mountain contact.
2. **A dry run.** Work out who could see you in recorded flights, and change nothing. This gives the first real numbers on how often a mountain matters.
3. **Detection, then missiles,** behind the setting.
4. **Measure and fly.** All nine theatres, the same flights with the setting off and on: time detected, alarms, launches, hits on you, missions completed. Then the owner flies it.

## Risks

- The Lockheed jet is already much harder to detect, so it could become nearly invisible in mountains.
- Enemy behaviour was tuned for the grid. Mountain theatres will probably get easier, and flat ones will not change.
- Mountains in the game are few, large and steep. There may be fewer useful valleys than one would hope. Stage 2 answers that before anything is built on it.

## For the owner to decide

1. Whether to do it at all, and when. **Recommendation:** after the bug fixes, up to stage 2 first, because the dry run shows whether it is worth the rest.
2. What becomes of the 0 and 4 squares in Realistic mode, as above.

## Notes from the second read

Every routine that touches detection, radar, sight, missiles, target locks, cameras, terrain height or collision gets a line here as it is read
([Second read](gameplay-audit.md#second-read)). When the read is finished, the plan above is corrected from these notes and ends in a recommendation.

| Routine | What it does | Should a mountain block it? | Where a check would go, and its cost | What else it would affect |
|---|---|---|---|---|
| `528D`, `5046` ground radars with `5582` (signal strength) | Each radar site gets a turn and works out how strongly it sees the jet | Yes. This is the main place | After range and strength have passed, before the alarm: one line per site turn, so usually well under one line a frame | Alarm, launches, the warning ring, scoring for staying unseen |
| `63F2`, `6559` enemy aircraft | Radar and eyesight of each enemy aircraft | Yes. High fighters see over ridges | Where a new contact is accepted, and again for a kept one: one line per hunting aircraft, every few frames | Fighters would lose you behind a ridge and fly to your last known place (state 8 to search) |
| `56BB` alarm | Tells every site and aircraft in the area | No. It is a radio message | None | - |
| `5737` SA-14 troops, `66F8` aircraft called up | Launch decision near a site; which aircraft take off | SA-14: yes, by eye. Call-up: no | One line per launch attempt, rare | Fewer SA-14 launches in hills |
| `683E` missiles in flight, `7243` seeker | Launcher's hold on you beyond 8 km (`71C8`); what an infrared seeker sees | Yes, both | One line per flying missile every 2 to 4 frames. The missile already meets mountains itself (D167) | Chaff and flare choice are made in the same routine; a missile that loses you flies straight, as now |
| `7663`, `BA2B` weapon release | Checks and takes the player's lock | Follows the lock | None of its own | - |
| `983E` the player's target selection | Chooses and keeps the ground or air target | Yes, if the rule is to hold for both sides | One line a frame for the kept target, plus one for each candidate when a new one is chosen | Target camera goes blank with the lock; the automatic switch to a near aircraft |
| `9EFA` lock boxes, recon photo | Shows and accepts a lock (`A313`, `AABD`) and a photo (`A646`) | Yes | Uses the answer from `983E`; the photo needs one line when the shutter is pressed | Recon missions in hills may need a different run-in |
| `9FB6`, `A062`, `4777` cannon | Hits are judged by distance only, and rounds do not meet mountains | Yes, but rarely matters at gun range | One line per burst that would hit | Also true of enemy guns |
| `8A90` F3 map | Draws sites, aircraft and missiles from the mission data | No. The map is intelligence, not sight | None | Its radar rings would stay the plain "no hills" range, as on the briefing map (START `183A`) |
| `2F9D`, `BCEF` cameras | Outside views; the target camera puts its own eye close to the target | No | None | The target camera already shows a target that a mountain hides, so blanking has to come from the lock |
| `78FD`, `1007` point test | "Is this point inside something solid?" One object of one map cell, 0.4 to 0.8 ms | - | Too slow and too narrow for lines of sight: it looks at the nearest solid object only and skips entry 0. A height map is needed (stage 1) | - |
| Radio beacons, landing aids | Bearing and messages | No. Radio | None | - |
| Drawing: `120A:02B2`, `D9FE`, `E3BF` | Decide what is drawn and how far | No. Drawing order hides things already | None | - |

All 2,600 routines have been read. The small programs and the sound drivers had nothing to add.

## Recommendation after the second read

**Yes, it can be done well, but build only stages 1 and 2 first:** the height map, and a dry run that changes nothing. They answer the one question the code cannot:
how often a mountain really stands in the way. If the answer is "hardly ever", stop there.

What the read settled:

- **There are few places to change.** Six decisions need a line of sight: ground radars (`5046`), enemy aircraft by radar and by eye (`63F2`, `6559`), SA-14 troops (`5737`),
  a missile's launcher (`71C8`), its infrared seeker (`7243`) and your own target choice (`983E`). Everything else follows from those.
- **It should cost little time.** Each of them works on one object at a time, so a normal frame needs a handful of lines, not hundreds. The game's own point test is too slow for that
  (0.4 to 0.8 ms a point), which is why the height map comes first. The cost with the map is an expectation, to be measured in stage 2.
- **Losing you already works.** The game knows what to do when a fighter or a launcher loses you: the fighter searches your last known place, the missile flies straight on. No new behaviour has to be invented.
- **Missiles already hit mountains** (D167), so only their sight is missing.

What the read added to the plan:

1. **Your own lock has to be blocked as well,** or the feature only helps you. Blanking the target camera then comes from the lock, not from the camera.
2. **Laser bombs need care.** Low behind a ridge you would lose the lock you are guiding with. That is realistic, but it makes some low attacks harder.
3. **The F3 map and the briefing map keep their radar rings.** They show the range without hills, as a printed map would.
4. **Cannon rounds fly through mountains,** yours and the enemy's. That is a separate small matter and need not be part of this.
5. **The old grid stays in the first trial.** Treating its 0 and 4 squares as ordinary land is a second step, to be decided with the dry run's numbers.

## Stages 1 and 2: measured, 24 December 2026

The owner approved stages 1 and 2 on 24 December 2026, 00:01 ("Yes and yes."): the height map and a dry run that only counts. Nothing in the game changes. (Stages 3 and 4 were approved later that day.)

Measured so far, from the theatres' own map files (all nine):

- **Nearly every mountain is a four-sided pyramid,** 2 to 5 different solid shapes a theatre. A line of sight can be tested against the shapes themselves, exactly, so a height map may not be needed.
  The game's own contact test is the same idea: a point is inside when it lies behind every plane of a shape with four planes or more (`120A:0561`).
- **Mountains and how much land they cover:**

| Theatre | Mountains | Land under them | Highest | Lines 20 to 60 km long, eye at 200 ft, that a mountain blocks |
|---|---|---|---|---|
| Central Europe | 54 | 6.4% | 12,288 ft | 3.7% |
| Cuba | 38 | 0.5% | 3,072 ft | 5.2% |
| Korea | 58 | 1.4% | 10,240 ft | 4.4% |
| Desert Storm | 741 | 2.5% | 6,144 ft | 11.8% |
| Libya | 1,405 | 0.5% | 1,536 ft | 9.4% |
| Middle East | 894 | 2.2% | 6,144 ft | 21.0% |
| North Cape | 481 | 0.8% | 6,144 ft | 13.4% |
| Persian Gulf | 985 | 4.0% | 6,144 ft | 15.6% |
| Vietnam | 135 | 6.8% | 6,144 ft | 10.0% |

  The lines run from every ground site in random directions. At 5 to 20 km, where a site usually finds you, only 0 to 4.3% are blocked at 200 ft.

**The line test is right.** At 13,500 points, 1,500 a theatre near the mountains, the game's own check (the picture's contact test, D167) and this one were asked "is this point inside a mountain?".
They differ at 299 points (2.2%), nearly all on the largest mountains, within 330 ft of the surface, and in 290 of them only the game says "inside". The cause is the game's rounding: on its coarsest map level it counts in steps of 64 units and halves and
doubles the eye's place on the way. The same arithmetic put into this test (`quant.py`) leaves 22 of the 290 (and, being only close to the game's, puts 81 others the other way). So the test follows the mountain's true shape, and the game's check is the one that is a little too large.

**It costs almost nothing.** 0.06 to 0.07 microseconds a line (200,000 lines in each of four theatres). The game's own point check takes 0.24 milliseconds, over 3,000 times as long.

**The dry run.** The counter watched 127 recordings: the owner's sessions with more than 60 inputs and the recorded test flights. 95 of them have a flight with ground sites, 142 minutes together. They were replayed
with the fixes they were recorded with, so that they end as they did. It changed nothing: all 127 recordings end in the same machine state with and without the counter.

| Moment | Counted | A mountain in between |
|---|---|---|
| A ground site picks up some signal from you | 1,059 | 57 (5.4%) |
| A ground site is alerted | 223 | 7 (3.1%) |
| An aircraft picks up some signal from you | 85 | 6 (7.1%) |
| An aircraft is alerted | 32 | 0 |
| A missile is guided from its launcher (each check) | 6,063 | 0 |
| A heat-seeker follows you (each check) | 7,499 | 0 |

- 15 of the 95 flights had at least one hidden moment. 6 of the 7 alerts are in one flight, the recorded air-to-air flight in Central Europe.
- **All 63 hidden signals came from more than 80 km away,** none of the 332 nearer ones. Mountains cover only 0.5 to 6.8% of the land, so at the ranges where a site fires there is seldom one in between.
- Below 1,000 ft 36 of 465 were hidden (8%), above it 27 of 679 (4%).
- With today's fixes on (all but D170, whose place in the code the counter needs) 85 flights gave 59 hidden signals of 714 and no hidden alert of 17. Old recordings no longer follow their old path with new fixes, so
  this row says less. No missile row was counted there.
- Not measured: a flight that uses the mountains on purpose, low and close to them. No recording does that. The table above (3.7 to 21% of lines at 200 ft) is the best estimate for it.

**Recommendation (the owner decides; nothing is built).** It is safe and cheap, and it would change little in ordinary play. It would matter to a player who flies low behind mountains on purpose, mostly in the
Middle East, the Persian Gulf, North Cape and Desert Storm. So: build stages 3 and 4 only as an option, off by default, with its own switch, for ground sites and aircraft first; missiles last, or not at all.

Private tools: `D:/F117A-Scratch-Files/tmp/tm/` (`sight.py`, `sight.c`: the line test; `cmpc.py`, `quant.py`: the comparison; `tm.c`: the counter; `own.py`: one replay; `dry.py`, `r2.py`: the tables; `maps.png`: all mountains of the nine maps).
