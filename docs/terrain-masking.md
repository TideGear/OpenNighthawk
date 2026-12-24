# Terrain masking: a plan for an optional feature

**Status: a proposal. Not approved and not started.** Drawn up for the owner on 21 December 2026 and kept only in that session's log until
23 December, when the owner asked for it. It is a new realism feature, not a bug fix, so it would be off by default with its own setting.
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
