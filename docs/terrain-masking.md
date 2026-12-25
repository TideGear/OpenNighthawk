# Terrain masking

**Status: built, checked and in the game (24 December 2026).** The setting is `terrain-masking = original|realistic`. The owner approved it on 24 December, 16:56 to 16:59.

In the original no mountain ever hides anyone: radars, pilots and missiles look straight through the land. With **Realistic**, a mountain or hill between two sides hides each from the other.
With **Original** nothing changes. The choice is the same in the Original, Enhanced and Remastered looks, does not depend on the *Fixes* setting, and is stored in recordings.

## The rules

1. **The same world for both sides.** What hides you from them hides them from you.
2. **Losing sight is not forgetting.** An alarm already raised stays raised, and its countdown runs as before.
3. **No invented difficulty.** No stronger radars, faster missiles or extra enemies. Realistic only ever takes a sighting away; it never adds one, so no place in the game becomes more dangerous than in the original. What does get harder is your own work: see the table below.
4. **Only mountains and hills block.** Clouds, flat ground patches, trees and buildings do not.
5. **The maps keep their radar rings.** They show the range without hills, as a printed map would.

## What a mountain blocks

| Part of the game | With a mountain in between | Hook in VGAME |
|---|---|---|
| Ground radars and enemy aircraft with a radar | No signal: no arc on the map, no alarm, no launch. The radar turns on; the next clear look finds you. Any other radar with a clear view keeps its arc and its bar | `5675` |
| Enemy pilots without a radar | They do not see you | `6507` |
| Troops with the SA-14 | They do not fire | `57DE` |
| Radar-guided missiles | Beyond 8 km they follow their launcher, which loses you as above | (`5675`) |
| Heat-seekers, the radar AA-10, and any missile in its last 8 km | Lose you and fly straight on. A decoy in the open is still followed | `7139` |
| Your own air-to-air missiles | Lose their target | `68F7` |
| Your locks on ground targets and aircraft | Not accepted, or lost | `A3F1`, `A42A`, `AB4D` |
| Your laser-guided bomb | Needs your laser on the target all the way | `69E5` |
| Photographs | Do not count | `A6B3` |
| The target camera | Shows "Target Hidden" and no picture; name, bearing, distance and box stay | `C0A5`, `A77B`, `A8BD`, `ABE3` |

Every hook but the camera's leaves by a jump that the original itself makes from the same place when it sees nothing, so nothing new happens afterwards. The camera's lets the original do its bookkeeping and replaces only the drawing. Accelerated time uses the same radar routine, so it follows the same rules.

**The line test** (`src/fixes/sight.c`) uses the mountains' own shapes, read from the map the game holds in memory: 38 to 1,405 a theatre, nearly all four-sided pyramids. A mountain that holds one end of the line itself is left out,
so a radar on a slope is not blind. Both ends get 24 feet, the height of an antenna or a cockpit.

## Decided by measurement: the old weak-radar squares stay

The original has a rough substitute for hiding: a grid of 32 km squares with a radar strength of 0, 4, 8 or 12, where the *jet's* square counts, from every direction and at every height. 230 of the 2,304 squares are weak (0 or 4).
The question was whether Realistic should treat them as ordinary land, because the mountains now do the hiding.

- **What the mountains do in those squares by themselves:** at 500 feet a real mountain stops 24 to 60% of the radar looks at a jet in a weak square (6 to 28% in ordinary squares). At 9,000 feet it is 0 to 23%, at 20,000 feet 3% at most.
- **Flown both ways,** Realistic on, the weak squares as in the original against counted as ordinary land: 58 flights (22 missions, 36 low ones). 35 were identical. Together: missions done 8 and 8, alarms 55 and 56, enemy missiles 1,139 and 1,165, damage 668 and 672.

So the grid is left exactly as the original has it. Treating those squares as ordinary land would make them more dangerous than in the original, mostly at height, where no mountain can hide you; that breaks rule 3 and gains nothing that can be measured.

## How it was checked

| Check | Result |
|---|---|
| Line test against a separate version written in another language, random lines in all nine theatres | 180,000 lines, 0 different |
| Staged test of every hook, both engines, off and on, all nine theatres (`tests/check_terrain.c`) | Radars 3,456 runs, pilots 20,736, own weapons 18,984, camera 784, missiles 51,840, SA-14 troops 27,648: 0 failures |
| Edges: one foot under and one foot over 144 ridges | 36,000 runs, 0 failures |
| Together with every other fix tested on staged states, D168, D170, D174 and SA14 among them (`F117_STAGE_ALSO=TERRAIN`) | 27 groups, about 249,000 runs, 0 failures |
| Switched off, against the release v2026.12.24: the eight test flights, each with its own fixes and with today's | 16 of 16 end in exactly the same state |
| Is any target out of reach? All 425 ground sites from 72 directions, 3 to 16 km, 500 to 8,000 ft | In view from 97 to 100% of them; the most hidden (Middle East, site 20) from 69 of 72 at 6 km and 500 ft |
| Photo and laser-bomb missions in the hills of Cuba, Korea, the Middle East, North Cape and Vietnam | 9 photo and 3 laser-bomb missions done in the same second with Original and Realistic. In 4 others the robot did not reach the target, with the same result both ways |
| Secret airstrip missions (D4) with it on, in Libya, North Cape and the Middle East | Landed and credited in all three (flown before the repair described below, which touches only the camera's picture) |
| SA-14 troops with it on (flown before that repair, too) | They fire and hit: Libya 15 fired, 3 hits (Original the same), North Cape 1 and 1 (the same), Persian Gulf 13 and 1 (Original 10 and 2) |
| The first-start question, hidden: keyboard, mouse and gamepad, windowed and full screen, every answer | 36 of 36 |
| The same question once on the real screen, full screen 3840x2160 | Shown, readable, "On" marked, the answer saved |
| The setup wizard: yes, no, Enter, a typing mistake, kept settings, unattended, launcher | 15 of 15, and one complete real installation |

**One fault was found by flying and repaired.** Two photo missions in Vietnam worked with Original and failed with Realistic. The first version skipped the target camera's whole picture routine for a hidden target,
but that routine also works out the direction to the target, and the camera, with the search for the next target, turns by it. So after choosing a hidden target the camera looked backwards, and only targets behind the jet could be
chosen. Now the original routine does everything it does (direction, bearing, zoom) and only its drawing is replaced. The staged test compares the 15 values it leaves behind, off and on. All numbers below were flown after the repair.

## What it changes in play

Robot pilots flew the same missions twice, off and on (off > on). The missions come from the game's own menus, 22 at each of the four levels, in all nine theatres, by day and night, high and low, strikes and air targets.

| Level | Pairs | Missions done | Alarms | Minutes in the air | Seen, share of the time | Enemy missiles per hour | Damage per hour | Identical flights |
|---|---:|---|---|---|---|---|---|---:|
| Beginner | 22 | 8 > 8 | 25 > 23 | 617 > 619 | 16.9% > 17.0% | 31 > 31 | 8 > 10 | 10 |
| Regular | 22 | 8 > 8 | 23 > 23 | 375 > 365 | 29.3% > 31.7% | 127 > 117 | 59 > 53 | 7 |
| Veteran | 22 | 4 > 4 | 22 > 22 | 231 > 232 | 22.4% > 22.9% | 149 > 149 | 119 > 122 | 7 |
| Elite | 22 | 1 > 1 | 22 > 22 | 177 > 179 | 20.2% > 19.9% | 134 > 132 | 317 > 300 | 7 |
| **All** | 88 | 21 > 21 | 92 > 90 | 1,401 > 1,396 | 21.5% > 22.2% | 89 > 86 | 79 > 77 | 31 |
| Low behind mountains, Regular | 20 | 0 > 0 | 17 > 17 | 218 > 215 | 9.3% > 6.8% | 49 > 46 | 31 > 26 | 8 |
| Low behind mountains, Elite | 18 | 0 > 0 | 18 > 17 | 148 > 174 | 9.5% > 10.9% | 96 > 100 | 93 > 92 | 3 |

- **No mission became impossible:** 21 of 88 done with Original and 21 with Realistic, 20 of them the same. One Cuban strike was done only with Original: its target was in plain view at every one of 499 looks from within 60 km, but the robot, hit by missiles, chose other targets. One air mission in Korea was done only with Realistic. (The robots fly simply and are shot down often, so the number itself says little; the comparison does.)
- **High up it hardly matters.** Most of these flights are at 3,000 to 9,000 feet, where few mountains are in the way: a third of all flights are identical, and Libya and Kuwait are nearly flat.
- **Low behind mountains it helps a little:** on Regular you are seen for 6.8% of the time instead of 9.3%, and on Elite the jet lasts 18% longer. It is no cloak: every radar with a clear view still finds you.
- **What gets harder for you:** a lock, a laser-guided bomb and a photograph need a clear view of the target. In the hills, come in higher or from another side; from 3 to 16 km every target can be seen from nearly every direction.
- **The cockpit shows one contact at a time,** as in the original: a new contact replaces the last one (`[C0AA]`, `[3D98]`), and a ground site's turn is skipped while another contact is still shown (`5138`). So when a mountain hides you from
  one radar, the arc of the next one with a clear view can appear in its place. In one North Cape flight about ten ground radars took turns, one every 1.5 seconds, off and on alike, and an enemy plane looked every 16 seconds; only the plane's looks fell away.
- Single flights differ a lot in both directions. Once one sighting changes, everything after it does.

## Speed

One line of sight takes 0.06 to 0.07 microseconds; the game asks for a handful in each of its 15 steps a second. The processor time of the eight test flights, game only, nothing drawn, best of three:

| Flight | Release v2026.12.24 | Original | Realistic |
|---|---:|---:|---:|
| runway | 2.67 s | 2.73 s | 2.72 s |
| late | 4.91 s | 5.00 s | 5.00 s |
| long1 | 7.45 s | 7.56 s | 7.61 s |
| long2 | 8.23 s | 8.42 s | 8.42 s |
| busy | 6.31 s | 6.47 s | 6.45 s |
| airair | 12.84 s | 13.14 s | 13.14 s |
| secret | 12.55 s | 12.83 s | 12.88 s |
| today | 11.72 s | 11.88 s | 11.95 s |

`late`, `long1`, `long2` and `secret` are replayed with a set of fixes that keeps the recorded flight in the air (`D:/F117A-Scratch-Files/tmp/drift/sets.json`): with all of today's fixes these old recordings crash early,
and the first measurement of them, replaced here, had mostly timed the debriefing. The other four fly to the end with all fixes on.

Realistic costs at most 0.7%, which is within the noise of the measurement. The build itself takes 1 to 3% longer for a game step than the release, about 0.05 ms, 15 times a second: the places where the option can step in cost a little even when it is off.
**4K at 60 pictures a second, on the screen** (24 and 25 December 2026, commit `378d9964`, full screen 3840x2160, GeForce RTX 3060). Every flight with the release v2026.12.24, with Original and with Realistic; 3D pictures only, from one second after the first. A picture has 16.7 ms.

| Flight | 3D flight | Pictures a second | Slowest 0.1%, ms | Slowest, ms | Shown too long (over 25 ms) | Main worker, slowest 1%, ms | GPU, slowest 1%, ms |
|---|---:|---|---|---|---|---|---|
| runway | 56 s | 60.0 / 60.0 / 60.0 | 16.9 / 17.0 / 16.9 | 17.1 / 17.1 / 17.0 | 0 / 0 / 0 | 12.3 / 12.3 / 12.4 | 4.7 / 4.7 / 4.7 |
| late | 71 s | 60.0 / 60.0 / 60.0 | 17.3 / 16.9 / 17.2 | 34.4 / 17.2 / 35.4 | 0 / 0 / 0 | 12.8 / 12.9 / 12.9 | 4.4 / 4.4 / 4.4 |
| long1 | 149 s | 60.0 / 60.0 / 60.0 | 16.9 / 16.9 / 16.9 | 17.1 / 17.1 / 17.1 | 0 / 0 / 0 | 13.7 / 13.7 / 13.6 | 3.9 / 3.9 / 3.9 |
| long2 | 79 s | 60.0 / 60.0 / 60.0 | 16.9 / 16.9 / 16.9 | 21.5 / 18.6 / 26.6 | 0 / 0 / 0 | 11.7 / 11.7 / 11.7 | 4.8 / 4.8 / 4.8 |
| busy | 149 s | 60.0 / 60.0 / 60.0 | 17.0 / 17.0 / 16.9 | 17.4 / 17.1 / 17.1 | 0 / 0 / 0 | 13.4 / 13.3 / 13.3 | 4.0 / 4.1 / 4.0 |
| airair | 221 s | 60.0 / 60.0 / 60.0 | 16.9 / 16.9 / 16.9 | 17.2 / 17.3 / 17.3 | 0 / 0 / 0 | 12.5 / 12.4 / 12.5 | 5.4 / 5.4 / 5.4 |
| secret | 164 s | 60.0 / 60.0 / 60.0 | 16.9 / 16.9 / 16.9 | 17.1 / 17.1 / 17.0 | 0 / 0 / 0 | 13.9 / 13.8 / 13.8 | 4.4 / 4.4 / 4.4 |
| today | 132 s | 60.0 / 60.0 / 60.0 | 16.8 / 16.8 / 16.8 | 17.0 / 16.9 / 17.1 | 0 / 0 / 0 | 11.7 / 11.6 / 11.6 | 4.5 / 4.5 / 4.5 |

In each cell: release / Original / Realistic. 51 minutes of flight in all, about 184,000 pictures. In the counted flights the sound never ran dry. The option makes no difference to the picture rate.

- **Which runs count.** `runs-1224tm/`: runway, busy, airair, today, with all fixes. `runs-1225tm/`: late, long2, secret (release and Original); `runs-1225r/`: long1, secret (Realistic); these with the fix sets above. All in `D:/F117A-Scratch-Files/hitch1219/`, evaluated with `table.py`.
- **Not counted:** the first long1 (48, 30 and 57 pictures a second in the three builds), secret and runway (Realistic) of `runs-1225tm/`. Another program was running several copies of its own game: 91 to 92% of the graphics card and 28 of 32 threads were taken before two of the long1 flights (`load-1225.txt`).
  On a quiet PC the same five were clean. With another heavy 3D program running beside it, 4K/60 cannot hold, in the release either.
- **Open observation, not from this option:** in `late` a single picture copy sometimes takes 14 to 34 ms instead of 5: five times with the release, four with Realistic, never with Original. It is always the last picture before a game step, and three of the moments are the same in both runs (steps 1667, 1980, 2108).
  `long2` has one or two of 14 to 23 ms in each build, at other moments. Nothing was shown late: the next picture was already waiting. Of six older full runs of `late` five have none, one has it at step 2108. Hidden repeats did not show it: not with 8 busy programs beside it, not with 2 GB of memory taken and
  returned all the time, not with 2,000 program starts (`tmp/slow/run.py`). The test's own record files are not the cause.

# Background: the plan and the measurements before it was built

The rest of this page is the record of how it came about. Where it says "would" or "nothing is built", it was written before the work above.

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
| Original | The game's own grid, unchanged |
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
