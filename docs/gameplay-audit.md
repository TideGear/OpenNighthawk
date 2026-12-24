# Gameplay code audit

Started 22 December 2026. The owner asked for every routine to be read line by line and every possible bug proven or disproven.
Nothing here is fixed or approved. The owner chooses fixes afterwards. Proven bugs are described in [bugs.md](bugs.md), from D117 on.
The earlier detection work is in [detection-audit.md](detection-audit.md).

**Coverage: complete on 22 December.** All 2,600 entries of the matched table are marked read in [code-read.tsv](code-read.tsv). The reading was
done by subagents, in 21 batches that cover the whole table. Every candidate was traced again in `matched.c`, then tested where a test was possible.

**Double check, also 22 December.** The owner asked for the gaps to be checked again. About 80 routines marked clean were read again from
the original instructions: VGAME damage, hits, objectives, aircraft behaviour, landing aids and displays; START mission set-up, targets,
arming and roster; and all of END's remaining logic. That gave D157 and D158, and testing the untested leads gave D159 and D160. D145
turned out to be unreachable. The remaining clean routines were
then read again too, C library excepted: VGAME 304, START 130 (mission generator included), END 79, PLAYER 54, MPS_LOGO 37, DSWAP 36,
SETUP 29, every sound driver and F117.COM. That gave D161 and D162.

**Order:** VGAME, END, START, the small programs, then the sound drivers.

## Second read

**Asked for by the owner on 23 December and finished the same day: all 2,600 routines read twice.** Subagents did the whole first read, so the main reader read every line
again, alone: 2,600 routines, about 113,000 lines of `matched.c` plus the bodies made by macros.

1. Order: VGAME, START, END, then the small programs and the sound drivers. Within a program, by batch: the lists are `routines.tsv` in
   `D:/F117A-Scratch-Files/tmp/coderead1222/*/` (`v1` to `v9`, `s-start1` to `3`, `e1` to `e3`, `t-*`, `u-sound1` to `3`).
2. Read each body in `matched.c` itself, in full, before looking at the first verdict. For a body made by a macro, read the macro and the values it is given.
   Check what the first readers' brief (`BRIEF.md` there) lists, and also callers, guards (`fix_inside`) and our own hooks.
3. Then compare with the batch's `results.tsv` and `candidates.md`. A difference either way is a finding: a missed fault, a wrong "clean", or a wrong description.
4. Prove or disprove every candidate by running the original code, and log it in [bugs.md](bugs.md) or in this file, also when it comes to nothing.
5. Record each routine as it is finished, in two new columns of `code-read.tsv`: `second_read` (date) and `second_verdict`. Count progress from those only.
   A later session continues at the first row without a date.
6. For terrain masking (owner, 23 December): note every routine that touches detection, sight, missiles, locks, cameras, terrain height or collision in
   [terrain-masking.md](terrain-masking.md#notes-from-the-second-read). Notes only; nothing is built without the owner's approval.

### What it has found so far

Four clear faults the first read missed, all fixed the same day and on by default: [D180](bugs.md#d180-some-infrared-missiles-light-the-radar-lamp), [D181](bugs.md#d181-a-target-exactly-north-gets-no-guidance),
[D182](bugs.md#d182-the-g-readout-shows-eighths-as-tenths) and [D183](bugs.md#d183-a-supply-beacon-recolours-the-detection-ring). Four questions went to the owner (R128 in [owner-issues.md](owner-issues.md)).
All four were decided on 23 December and are fixed:

1. **Destroyed targets and the alarm, fixed as [D187](bugs.md#d187-ground-targets-raise-the-alarm-on-the-easy-levels-only)** (VGAME `7584`). Destroying a ground target, with a bomb or a missile, raises the full alarm at the jet's position on Green and Regular only: bombs 6 of 6. On Veteran
   and Elite 1 of 6, and that one came from the radar site itself. The manual (page 24) names no level: "Even if you are never detected by radar on your approach to a target, when you destroy the
   target, the enemy will certainly be alerted." Every DOS version and the Mac (`13:0520C`) have the same test. Separate from it, a missile that hits a ground target sends enemies to look at the place of
   the hit on every level (`701F`); it does not give away the jet. An earlier text here called that the alarm, which was wrong. Shooting down an aircraft raises nothing on any level (read, and four recorded
   shoot-downs on Regular: the alarm's countdown ran on in three, and in the fourth a radar saw the jet at the same moment, as it did every few seconds). The manual's ambush page (96) fits that. "Them" in
   "hit your man, drop a decoy to confuse them, and zoom away" is the leader's fighter escort, named in the sentence before. Page 97 says that destroying radar sites "may draw off enemy
   interceptors", again at no level. What the alarm does, measured on four flights on Regular: it lasts 250 seconds, one to three fighters come to the place, and up to about two more radars switch on. While
   a decoy is out, ground radars cannot raise it and every alarm is noted at the decoy's place (`56C6`). **Decided:** ground targets raise it on every level, aircraft stay silent.
   The target of an air-to-air mission has two fighters beside it (`[3D9C]` leader, flag 100h; An-72, Tu-95 and Il-76 in four recorded missions, 0.3 to 3 km). When it goes down they leave for an airfield and look for the jet no harder
   than before: one alarm in four staged kills, after 51 seconds, and one in four without a kill.
2. **The landing picture's sky, fixed as [D184](bugs.md#d184-the-landing-picture-always-shows-the-takeoff-sky)** (END `372F`; the first read said clean). END holds three skies, dawn, day and night, and picks day for a 06:00 takeoff and night for an 18:00
   one, whatever the time of the landing. The sky was meant to change with the length of the flight, fully after an hour. It never does: the search for the landing in the event log finds the
   takeoff, which has the same code and is always the first entry (5 of 5 recorded flights). The sum behind it is wrong as well: with only the search put right, the real program shows
   a lime green, beige or red, blue and cyan sky.
3. **"Believed to be under repair", fixed as [D185](bugs.md#d185-a-radar-that-is-off-for-repairs-is-missing-from-the-briefing)** (START `40F0`; the first read said clean). Up to two radars a mission carry this note, and one marked radar in three really is off. That one
   loses its radar data, so its note is never shown: the note is only ever seen on radars that work. About 25 missions were generated to check.
4. **Shaking of a damaged jet, fixed as [D186](bugs.md#d186-a-damaged-jet-stops-shaking-above-500-feet)** (VGAME `22C6`-`22D6`). The jet shakes from turbulence below 500 feet, from the gear being down above 200 knots, and from flight control damage. The turbulence term goes on below zero
   above 500 feet and cancels the other two. It is left out on the easiest landing setting. So there a damaged jet shakes at every height, and on Easy and Realistic landings not at all from about 600 feet up
   (light damage) or 1,000 to 2,000 feet (heavy damage). Measured at seven heights, roll per step at 420 knots, heavy damage: 44 at 200 feet, 26 at 600, 8 at 1,000, 0 at 2,000 and 8,000; easiest setting 31 at every
   height. The gear's shaking stops the same way, by 800 feet. This shaking is the only effect flight control damage has anywhere in the program, and the manual (page 51) gives it no height: "flight control computer
   damage makes the F-117A more difficult to control". The Mac has the same sum (`12:02918`).

Too small to matter: the closing remarks for a General and after 99 missions print the last one to four lines of one text; the radars put under repair never include the last one in the list;
END's debriefing page and START's page memory are each allocated twice; the climb of an aircraft leaving the runway goes by pictures, not seconds.
Disproved: an overflow of the turbulence sum above 33,268 feet (`22C6`): the height it uses is a compressed one and never exceeds 23,192 (`2AB7`-`2AE8`). Also an overflow of the radar signature above 24,576 feet (`450A`), an overrun of the target mode's ring `[E32A]`, a wreck marker in the target camera's picture of an aircraft (`C18F`).
Descriptions the first read got wrong are noted in the `second_verdict` column.

The small programs and the sound drivers gave two more slips, neither of which can be heard in this build:

- **AdLib tune 3, sixth voice** (ASOUND.117 `01B6:0C2E`, data `15AA`). Its balance slide runs below 0 and then reads outside the balance table, so the sound jumps from side to side.
  It needs a sound card with two chips (Sound Blaster Pro, Pro Audio Spectrum); this build always presents a plain AdLib. Read and worked out from the data, not heard.
- **AdLib logo** (ASOUND.LOG `0901`). It looks at the first vibrato slot where the second is meant, the same slip as Q15. None of the logo's four instruments uses vibrato, so it never runs.

The MT-32 logo driver has the weakness behind D153 and D179 too, but the logo tune has no chords.

## How often

The owner's own recorded sessions were replayed with fixes set as recorded and a passive monitor counting each fault: 91 with flight, 56
airborne, mostly short tests. About 22 scripted flights were counted the same way. The monitor does not change a run (equal hashes).

| Fault | Seen |
|---|---|
| D131 aircraft sent to a site that does not exist | 53 of the 91 owner flights, and most scripted ones. The most common |
| D117 enemy cannon shots erased after one frame | Every enemy shot: 23 of 23 in 1 owner flight, 205 of 205 in 10 scripted |
| D118 tracers judged only on screen | Enemy: 1 owner flight. The player's own: 4 owner flights |
| D112 infrared generations swapped | 2 of the 5 owner flights with missiles, 5 scripted |
| D127 stall frames | 38 owner flights |
| D133 laser bomb locked beside or behind | 3 scripted flights that used laser bombs |
| D141 wrong parked height | 5 scripted flights |
| D114 exact half-turn at a missile's seeker | 4 checks, scripted |
| D113, D128 | 1 scripted flight each |
| D110, D111, D116, D119, D121 to D126, D130, D134, D142 to D144, D146, D147, D155, D158, D159 | Never |

The nevers have reasons. No countermeasure was released (D110, D121, D122), and no flight was long enough for D111, D116, D147 or D158.
D126's condition came up once, on the carrier's deck, where the catapult is meant to work. These flights cannot say how often players meet the rest.

## Wave 1 in recorded flights (23 December)

Twelve scripted flights were replayed with the wave off and on, each without countermeasures and with a flare or chaff released at every missile that came close: 48 runs, none failed.

| | Launches | Missile hits | Aircraft shot down |
|---|---|---|---|
| No countermeasures, off / on | 55 / 56 | 14 / 9 | 15 / 3 |
| With countermeasures, off / on | 59 / 51 | 1 / 0 | 8 / 1 |

These numbers do not show how the difficulty changed. The recordings hold keys, not intentions: once a fix has changed anything, the same keys steer a slightly different flight. [What each fix changed itself](#what-each-fix-changed-frame-by-frame-23-december) was measured separately. Several flights then hit the ground. So do control runs with only harmless fixes on (5 of 20). Five flights ended in a collision at height, one of them with the wave off. In the four looked at, the nearest aircraft was at least 8 km away and no missile was near, so it was the landscape.

**Your own missiles were checked separately**, because the count of aircraft shot down fell so far. The four air-to-air flights were replayed as the original until a few seconds before the first shot, and wave 1 was switched on there. All 15 hits still happened, within a second of the original times.

## Wave 2 in recorded flights (23 December)

The same twelve flights and 48 runs, wave 2 alone against the original; none failed.

| | Launches | Missile hits | Aircraft shot down |
|---|---|---|---|
| No countermeasures, off / on | 55 / 50 | 14 / 9 | 15 / 1 |
| With countermeasures, off / on | 59 / 62 | 1 / 0 | 8 / 2 |

- **The crashes follow from a changed flight steered by unchanged keys.** The [frame-by-frame check](#what-each-fix-changed-frame-by-frame-23-december) shows that each fix by itself changes only what it should. With the wave on 11 of 24 runs ended in a crash, in six flights; with it off 6 of 24 did, in the same six flights, once the countermeasure keys had changed them. In all 11 the jet had rolled to about 90 degrees or further, or was in a steep dive, seconds before it hit the ground, or once (`airair_type6`) a mountain.
- **Which fixes shift a flight.** `secret_airstrip` was replayed with each fix alone and with each one left out. Only D127 (the drop while below stall speed, here during the take-off) and D167 (its extra check of the landscape takes a little emulated time) changed the flight at all, and the crash needed both.
- **Your own missiles.** Wave 2 was switched on 12 seconds before the first hit of the four air-to-air flights: all 15 hits still happened, within half a second of the original times.

## What each fix changed, frame by frame (23 December)

A replay with a fix on cannot tell the fix's own effect from the different flight that follows. This check can. At every frame of the original flight a copy of the whole machine ran one frame with one fix on, and its data was compared word by word with the original's. A second frame, with the fix off again, caught anything the first had left behind. The same twelve flights as above, without countermeasures (80,139 frames) and with automatic flares and chaff (73,956 frames), all 49 fixes built up to wave 2. D116, D125 and D167 ran without countermeasures only. No frame was skipped.

**No fix changed anything outside its own subject.** These acted at least once:

| Fix | What it changed | Frames without / with countermeasures |
|---|---|---|
| D110, D110T | The missile no longer turns towards a flare that has burnt out; the second flare slot's timer runs | 0 / 58, 0 / 154 |
| D112 | What a heat-seeker sees, and so its heading, pitch and steering | 994 / 1,818 |
| D114 | A bearing of exactly 180 degrees | 1 / 111 |
| D116 | The pause before the enemy's next cannon burst stops at -1 instead of counting on | 47,351 / not run |
| D117, D178 | The enemy cannon round's record: emptied once, its direction | 87 / 219, 83 / 207 |
| D120 | The autopilot's bearing to the waypoint | 218 / 218 |
| D122 | A missile keeps its life when a flare it did not follow goes out | 0 / 2,081 |
| D127 | The nose drop below stall speed, one step of the angle, and the picture's matrix that follows from it | 275 / 406 |
| D128 | The glide slope bar on the HUD | 74 / 74 |
| D131 | A patrol draws its next site again when the draw was past the end of the table | 42 / 39 |
| D141 | A parked aircraft's heading | 873 / 625 |
| D162 | Nothing but the parachute's drawing | 178 / 168 |
| D167 | Other aircraft climb over a mountain ahead, a missile explodes on one; apart from that only drawing scratch, which is set again before it is used, and in under 1% of frames the timer interrupt fell one tick to the other side of the frame's end | 76,618 / not run |
| D169 | A friendly aircraft's sighting of the jet, and the alarm it raised | 411 / 390 |
| D170 | Who detects the jet without a signal, and how far | 28 / 273 |

The other fixes never came into play in these flights; their evidence is their staged tests. `strike` and `strike_return` start with the same flight, so the counts hold some frames twice. D167 asks the landscape on nearly every frame; that costs the emulated PC a little time and is why its replays drift even where no mountain is near.

## Wave 3 in recorded flights (23 December)

The same twelve flights and 48 runs, wave 3 against the original: **every flight is the same, frame for frame, with the wave on and off**. That is what should happen, because the wave changes scoring, screens, the logo and sound, not flying.

It was not so the first time: `cargo` crashed at 81 seconds with the wave on. The cause was D135, not chance. The logo reads the clock's two low bytes one after the other, and a clock tick in between makes the reading 256 ticks too low for a moment. The fix took that for midnight and ended the logo after 3.5 seconds instead of 7.4, so every recorded key arrived early. Its staged tests and a full gate had passed, because neither tried a clock read in two halves. The fix now takes the timer's own count, and the staged test tries split readings (44,444 runs, no failure). In 457 starts of the real logo it lasts 7.2 seconds every time; the original hung in 146 of 201.

## SA-14 and D154 in recorded flights (23 December)

Eleven flights, each without and with countermeasures, with SA14 or D154 switched on alone, against the original (66 runs). **21 of the 22 flights are the same, frame for frame, with SA14 on, and all 22 with D154 on.** No SA-14 was fired, which is right: these flights cross no square with troops in it. The launches were tested in flights with every square marked ([bugs.md](bugs.md#sa-14-infantry-missiles-never-fire)).

The other one is `cargo` without countermeasures. There a recorded key lands one frame earlier from second 374, because the added call makes the frames start at slightly different moments. Run one frame at a time from the unchanged flight, SA14 changed nothing in any of 5,672 frames: 58 frames had a difference, and every one also appears when the original's own frame starts a few instructions later.

A first set of these runs proved nothing: the replay library was older than the fix and ignored the name SA14. The script now stops at an unknown fix.

## Mac 2.3.2 comparison

Every bug from D110 on, by reading the Mac code (addresses are `CODEnn:offset`). Nothing here was run on a Mac. A shared fault came over with the design. That does not make it intended.

| Mac | Bugs |
|---|---|
| Same fault, address in the bug's entry or an audit | D111, D112, D113, D115, D117, D144, D162, D163 |
| Same fault, flight | D114 (`04:00290`), D116 (`13:03526`, `13:03314`), D118 (`10:00BE6`), D119 (`13:00E94`; which key reaches it was not checked), D120 (`11:0466E`, `046DE`; the caller's view test was not checked), D121 (`13:068BA`), D122 (`13:04DD8`), D123 (`13:0548A`), D124 (`10:00EA2`), D126 (`12:0260E`), D127 (`12:0328A`), D128 (`12:01C88`-`01C94`), D129 (`13:0631A`), D130 (`12:028DC`), D131 (`13:019E0`), D132 (`12:00F8E`), D133 (`10:01214`), D141 (`13:026D8`), D142 (`12:02C7A`), D143 (`12:01178`), D146 (`10:02910`), D155 (`10:018A2`), D158 (`12:01226`), D159 (`10:034C2`) |
| Same fault, screens | D137 (`05:02E48` saves, `05:05288` copies only later), D140 (`07:049C2`), D147 (`07:04730`), D148 (`07:035FE`), D149 (`07:0348E`), D157 (`07:03414`) |
| Partly | D110: expired decoys are cleared (`13:06A62`), but the clearing stops at the first active one (`13:06A5C`). D134: same counting (`13:0510C`); how the lists are shared was not traced |
| Different | D125: the contact counts in every view (`12:0478E`, `13:063B4`), so an outside camera inside a mountain would crash the jet. D151: the click search covers every box (`08:02332`). D156: neighbouring names are skipped correctly (`05:0021A`-`00224`) |
| Does not apply | D135, D138, D139, D152 to D154, D160, D161, D164 to D166 (PC hardware, DOS or its sound drivers). D136: keys are read directly (`12:02482`), so none can stick. D150: the Mac has its own dialogs. D145 cannot happen in DOS either |

D111 can come much sooner on the Mac: its frame counter starts anywhere from 0 to 32,760 (`13:06D88`), against 0 to 4,088 in DOS. Fixes the Mac
already has, D156's skip and part of D110, are the best evidence that MicroProse saw those two as faults.

## Overlap with our existing fixes

All 39 fixes that were on by default on 22 December were compared with D110 to D166 (not yet D167 to D179, which share no instruction with them either). No fix sits on the same instruction as a recommended new one.

| Existing fix | New bug | Relation |
|---|---|---|
| Q21 | D144 | Same fault. Q21's fix was wrong and was corrected on 23 Dec |
| Q11 (retired) | D162 | Same cause. Q11 was built on a wrong constant and hid every aircraft and missile; only the parachute needs the fix |
| D1SLOT | D122, D110 | Makes D122 worse: launchers refire at once after each cancelled missile |
| D1REAL | D111, D127, D129 | S is always 15: D111 comes after 36 minutes, stalls are at their harshest, and the wait after parking is always missing |
| D12 | D147 | Fixes the best score, not the medal |
| Q16 | D152 | Same kind of fault in the same driver; Q16 does not cover it |
| D34 | D134 | Neighbouring code. A D134 fix must cover D34's extra records |
| Q12 | D124, D159 | Same cannon routine. Q12 does not change D124 (13 destroyed either way) |
| D5 | D119, D146 | D119 can make a drop miss its deadline; the message fault is separate |
| Q4 | D138 | Same kind of fault: Q4 covers VGAME only |
| Q14 | D119 | "Time expired" can appear early if the clock was moved |

### The missile fixes together

Trial patches only, nothing shipped. Seven recorded flights, up to 950 s each, with D1SLOT, D1PROX and D1TTL on and a pilot who cannot die, so
every hit is counted. In the second half, flares and chaff were dropped automatically when a missile came within 10 km.

| Trial fix | No countermeasures: launches, hits | With countermeasures: launches, hits |
|---|---|---|
| None | 90, 51 | 112, 2 |
| D110 | 90, 51 | 115, 8 |
| D112 | 95, 53 | 121, 2 |
| D117 and D118 | 96, 51 | 112, 2 |
| D122 | 90, 51 | 86, 14 |
| D110 and D122 | not run | 114, 16 |
| D110 and the gentler D122 (only a flare or chaff the missile followed) | not run | 115, 6 |
| All five | 90, 50 | 123, 19, one of them by cannon |

- Without countermeasures the fixes change almost nothing.
- With them, the game today is almost safe: 2 hits in 112 launches. With all five fixed it is 19 in 123. Countermeasures still stop most missiles.
- D110 and D122 do nearly all of it. They belong together, because either one alone leaves the other fault protecting the player.
- The flights hold few cannon attacks, so this says little about D117 and D118. Staged attacks do: Green, Regular and Veteran fighters hit 2 or 3 times in 62 to 92 shots, Elite 44 times in 62 ([D118](bugs.md#d118-gunfire-counts-only-when-it-is-on-screen)).
- The recorded pilot does not react, so real players would be hit less.

## Cleared leads

| Lead | Result |
|---|---|
| The landing objective might be logged again every 16 frames while stopped (`41F0`-`4206`) | No. `7594` refuses an objective already marked: the word `[9B34]` it tests includes `[9B35]`, where it sets the mark. Only the message repeats |
| Mission handover fields might differ between START, VGAME and END | Same order and sizes in all three (`4D5D`, START `5625`, END `0113`) |
| Shift-F8 might overflow when averaging two waypoints (`CE2B`) | No. Map coordinates stay below 32,768. The midpoint was right in 12 flights |
| The moving map might jump at the starting zoom (`84B7`) | Not in flight. Zoom 1 lasts under a tenth of a second at start-up, then it is 2, and zooming out stops at 2 (5 flights) |
| Copies of mission targets might be mis-marked from the start (`0F3D`) | The marked objects found in a new `strike` were listed sites, which are handled correctly |
| The debriefing's clock, replay and handover code (END `0010`-`206A`) | Read, nothing new. A full event log still ends properly |
| SETUP, MPS_LOGO, DSWAP, MGRAPHIC: other faults found by reading | In routines nothing calls, or without visible effect |
| A missile might destroy a second aircraft beside its kill (`6F87`-`6FC5`) | No. The second aircraft survived at gaps of 1, 6, 12 and 30 cells |
| A designated building held in record 0 might jump to the next thing hit (`B850`) | Not for bombs: four different unlisted buildings hit, record 0 did not move. The gun does move it (D159) |
| The title music might leave MT-32 notes stuck | Not in the recorded MIDI. The landing music does (D153) |
| ISOUND warning cut short after a tune (`019C:04DF`) | No. The tunes and the warnings that could collide belong to different programs, and the driver is reset between programs |
| Service ribbons might be given in the wrong order | No. All four tiers are right |
| The home-risk sum might overflow | No. It cannot reach the limit |
| START and END timer handlers might differ from VGAME's | No. Compared instruction by instruction, identical apart from addresses |
| Film damaged by a slow disk (PLAYER `03FE`, `0738`) | No. Reads slowed by up to 1.5 s each: the film pauses (98.9 s became 167.8 s), and all 21 still pictures matched |
| Wreck marker on an air target (`C18F`) | No. The picture was the same with the ground target dead or alive (2 flights) |

## Real in the code, too small to matter

- With ground detail off, the target camera's horizon scale goes from +3 to -2 past 9,984 cells (`BE36`, measured). The forward camera's
  position wraps past 2,048 cells (`BEC9`), where little can be seen.
- An AI jet on final approach aims at a flat height, not a slope (`5A66`).
- Thrust drops at once (`24E4`), the out-of-fuel sound is asked for every frame (`1FA6`), and speed settles up to 9 knots short (`26FF`).
- START: a carrier can never be the first base chosen (`4239`), which no shipped world needs. Cancelling the dialog after a failed quiz keeps
  the old theatre (`623E`). A world file with 501 points would overflow (`7E88`).
- MGRAPHIC: text clipped at the left edge ignores colour codes it skips (`02B9`). Callers were not traced.
- END's secondary score arm for objective kind 2 reads the wrong index (`33D5`), but nothing reaches it.
- RSOUND engine messages are not protected from the timer (`124C`): with a port busy 320 microseconds per byte, 1 engine message in about 860 was cut in 60 s (`landing`, `strike`); none with an instant port. The next frame repairs it.
- RSOUND engine volume taken from the caller (`1098`, `1280`): one frame at most. Read, not run.
- Far trail alias, bisection and obstacle probe (`D9FE`, `130D:0577`, `1007`): one pixel at most. Read, not run.
- PLAYER position read between its two halves (`0244`): about 1 film in 2,500, one bad frame. Worked out, not run.

## Not tested, with the reason

| Lead | Reason |
|---|---|
| Error exits with a full or failing disk | Missing files were tried in END, DSWAP and SETUP (D160). A full or failing disk cannot be staged here |
| PLAYER ignoring disk read errors (`0B84`) | Needs a failing disk |
| PLAYER leaving half an arrow key for the next program (`0696`) | Read only. The effect would be one stray character |
| F117.COM's error digit | Needs a DOS error while starting a program |
| ASOUND.LOG delays cut to 8 bits on fast machines (`00FE`) | Needs a real AdLib card. If it made detection fail, D161 would follow |
| Sound Blaster speech one byte too long at a 64K boundary (`1BF0`) | At most one click, and only if the buffer crosses a boundary |

## Code outside `matched.c`

- The keyboard handler (`1132:006C`) and timer handler (`1C9B`) of VGAME were read. The first gave D136.
- The START and END timer handlers (`8D0B`, `4BEF`) match VGAME's.
- The other 2,121 entries in the reference table were sorted by script. About 41.6 KB lies inside bodies already read. About 16.7 KB has
  no address in `matched.c`, of which 9.3 KB is not C library.
- The game-logic pieces of that 9.3 KB in VGAME, START and END were read, with nothing new. The rest is mostly drawing for other video
  modes and one-line jumps. The leftovers in the small programs and drivers were read later the
  same day, with nothing new.

## Game data

- Missile and radar data were compared with the manual page by page on 23 Dec. The differences are [D175 to D177](bugs.md#d175-to-d177-weapon-data-that-differs-from-the-manual).
  An earlier line here said that ranges and types all agree; that was wrong for the SA-12, the AIM-9W and the SA-9. The effectiveness chart (p. 139) was
  read in full from the page picture, and again by script on 23 Dec: besides D163, the cannon, the fuel-air bomb and, without effect or nearly so, four others differ
  ([table](bugs.md#d175-to-d177-weapon-data-that-differs-from-the-manual)). START's own copy of the tables differs from VGAME's only in the SA-12, where START has the manual's numbers (D177). The
  supply crate shares the cannon's row, but `6D31` skips the damage code for it, so D5 cannot make a crate destroy anything.
- All nine world files were parsed: no position out of range, no duplicate site, and every aircraft type exists.
- Two sites (Central Europe 20, North Cape 18) use radar 21, a long-range warning radar that `528D` deliberately keeps from launching.
