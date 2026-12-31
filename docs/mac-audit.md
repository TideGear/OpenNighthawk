# The Macintosh game compared with the DOS game

A reading of every routine in the Macintosh 2.1.0 program next to its DOS counterpart, asked for by the owner on 29 December 2026.
**All 898 routines are read and recorded** (state of 30 December 2026), one row each in [mac-read.tsv](mac-read.tsv). The goal text said 865 routines; the program has 898.
The 2.3.2 update is compared with 2.1.0 in the same way: one row for each of its 972 routines in [mac-read-232.tsv](mac-read-232.tsv), summary [below](#the-232-update).

Corrected on 30 December: M1, M21 and M32 were listed as Macintosh features that DOS lacks. DOS has all three in another form, so M1 and M21 moved to "Rules that differ" and M32 to "Not differences".
Checked again the same day, because the owner asked how sure this audit is: M8 had been withdrawn wrongly and is back, and M36 to M41 were missing. All seven concern displays or controls, none a rule of the fight. [What was tested again, and what is still thin](#how-sure-the-audit-is).

A second, deeper check of the same day ran the rules of both games side by side ([how](#how-sure-the-audit-is)). It corrected M1, M4, the first M5 and M22, gave the second M5 its own number (M42) and added M43 to M45.

A third pass that evening read most of the rows again in both programs, and read what the second had left open ([what, and what is left](#the-third-pass)). It added M46 to M48 and corrected details of M10, M12 and M15. No new difference in a rule of the fight.

Nothing found here is built. The owner decides what, if anything, becomes an option.

## Result so far

The Macintosh game is the same C source compiled for another computer. These parts were compared and follow the same rules: air combat,
enemy behaviour, missiles, damage, objectives, landing, mission loading and saving, waypoints, instrument landing, the flight formulas, the 3-D engine, the map,
target choice, photographs, scoring, awards, promotion, the debriefing, the transfer request and the pilots' settings.
The 109 numbers behind scoring and awards (END `DS:0DB6`-`0E8F`, Macintosh `FFFF4E9A`) are identical. So are the flight's tables of 29 aircraft and 19 of its 20 weapon loads (the last has another name, `Bay` for `20 mm`),
the turn rates and the loads per bay, and 39 of 40 missiles and 21 of 22 radars: only the SA-12 differs (M33).

The differences are below, roughly in the order a player would notice them.

How sure:
- **Proven**: read in the Macintosh's assembly as well as in the C that Ghidra made from it, and in the DOS code.
- **Not proven**: a step is missing; the note says which.

"Reached" says whether normal play can get there. Addresses: Macintosh `CODE resource:offset` of 2.1.0; DOS VGAME unless named.

## What the Macintosh has and DOS lacks

| No. | What the player notices | Macintosh | DOS | How sure | Reached |
|---|---|---|---|---|---|
| M17 | The screen fades to black at 8 G and comes back below it. Built for *Macintosh graphics* (R144) | `12:02D50`-`02DEE` | `25CA`, nothing there | Proven | Yes |
| M16 | In Slot View (Shift+F1), holding `[` or `]` swings the camera around the jet. On DOS those two keys zoom the tracking camera, which the Macintosh does with Shift and the same keys; both games zoom the outside views with Z and X | `12:02474`-`024BC`, `12:03EE6` | `2F9D`, view `87h`: heading only, no such term; `8575`, `85B3` zoom | Proven (`12:0414E`) | Yes |
| M19 | Contacts and hits scroll along the bottom of the head-up display, up to five waiting, apart from the main messages; outside views show them on a second line | `11:0551A`, `11:005BE` | One place for all messages | Proven | Yes |
| M7 | Up to 60 steps a second. Only the limit was raised; the rules were not adapted to it ([below](#m7-what-60-steps-would-do)) | `13:01238` | 15 (`D441`) | Proven | Not on the Macs of 1994: MicroProse's 2.3.2 notes give peaks of 6 (LC III) and 15 to 20 (Quadra 800) |
| M27 | Short films: two in the opening, one at the take-off and one at the landing (land bases only), one at the retirement after 99 missions; office pages with sounds | `8:00144`, called from `5:05E9A`, `05F28`, `01F18`; `7:0290A`, `03C92` | Still pictures and small animations | Proven in the code; not watched | Yes |
| M18 | The ThrustMaster throttle sets the thrust directly from 0 to 100% | `12:02416`-`0246E` | Keys only | Proven | With that hardware |
| M25 | Mouse flying, with a small cross that shows how far the stick is pushed. MicroProse's own notes call it a very difficult undertaking | `11:0054A` | No mouse in flight | Proven | Yes, from the menu bar |
| M5 | Sounds for the gear and bay doors and for a refused release. (Moving waypoints with Shift and the keypad, and three keyboard sensitivities, were listed here too; DOS has both, the second on Insert) | `13:0035E`, `003B2`, `053A8`, `053F0` | `C8E6`-`D3F8` | Proven | Yes |
| M13 | A click when no countermeasure is left | `13:06870` | Silent (`462E`) | Proven | Yes |
| M12 | Two spoken landing messages, chosen by chance | `13:062FA`-`06312` | One (`2Bh`) | Proven | Yes |
| M9 | "Primary target" is spoken 4 seconds after shooting down the main air target too | `13:04F04`-`04F12` | `72D8` sets no speech | Proven | Yes |
| M20 | An opening wipe with a sound at the first picture; short fades when the view changes | `12:04D96`, `12:04F32` | Direct cut | Proven | Yes |
| M3 | Command-N in training steps through four states: day and night, each with the slow dusk and dawn changes running or stopped. Alt+N on DOS changes day to night and back, and always stops those changes | `13:00C10`-`00C96` | key `3100h`: sets `[43DC]`, flips `[368A]` | Proven | Yes |
| M28 | A pilot file of the DOS size (802 bytes) is accepted and its numbers turned round | `5:052BC` | | Proven in the code (`532A` tests the size); not tried with a real file | Only with such a file |
| M29 | On the arming page, clicking the weapon that is already in a bay empties the bay | `5:00F82`-`01002` | START `0963` loads it again | Proven | Yes |
| M31 | Pausing brings up a menu bar: small or large window, keyboard, ThrustMaster, Gravis MouseStick or mouse, four detail levels, sound level, engine sound. DOS offers detail and sound by key and the stick before the flight; it has no window size | `2:06F8E`, `2:07206`, `MENU` 129-133 | No menu in flight | Proven | Yes, Command-Space |

## What DOS has and the Macintosh lacks

| No. | What the player notices | DOS | Macintosh | How sure |
|---|---|---|---|---|
| M30 | The wide-angle view, key C: about 120 degrees instead of 60 (`[294B]`). The Macintosh still has the drawing code, but its only writes to that switch clear it or put the old value back | `1EB0` (key `2E63h`) | cleared at `13:05888`; `12:04724`-`04798`, `11:01E36`-`023D2` | Proven for direct writes; a write through a pointer is not ruled out |
| M4 | Alt+W (the tracking camera's flat picture), Alt+H (the posts beside the head-up display), Alt+C (cockpit height), Alt+F (the frame rate), and Home and End on the waypoint page (mission clock 60 seconds back or on). The Macintosh still has the code for Alt+F, Home and End, but it waits for the PC's key numbers (2100h, 4700h, 4F00h), which its keyboard routine cannot make (`5:022E0`) | `34A`, `466E` and the key arms | `13:00EA6` | Proven |
| M6 | The engine's sound follows the airspeed. On the Macintosh it is one loop that stops with the engine, at sound level 0, or after an ejection | `D41F` | `13:011BE` | Proven |
| M26 | A dark strip at the bottom of the full front view; the Macintosh shows the picture there | `2F9D`, view `44h`: fills a shape with colour 5 | `12:047A0`-`047CA`: nothing for that view | Proven |
| M37 | Speed and altitude as numbers beside the scales, in the head-up display's full mode, which is the one a flight starts in. The Macintosh shows the moving scales alone | `79BE`; seen in DOS pictures | `11:0433E` leaves both numbers out while the mode word `E6F8` is 0; scales `11:00F68`, `11:0107E` | Proven |
| M38 | A working red altitude number on the left console, in the left-hand view (Shift+M) | end of `79BE`; seen in DOS pictures | `12:03EE6` draws nothing after the scene in that view, and no other routine writes the altitude there | Proven |
| M39 | The landing parachute, drawn behind the jet while it rolls with the brakes on. The Macintosh has the same test, but on a word that nothing ever sets (`CC83`; its brake key sets `E608`), so the parachute never appears. 2.3.2 has the same fault. *Macintosh graphics* in our game run on the DOS rules and do show it | `DC46`, bit 8 of `[9B34]` | `11:02C62`; 2.3.2 `11:02B48` | Proven in the code; a write through a pointer is not ruled out; not seen in play |
| M47 | The runways and buildings of two air bases in the Persian Gulf, Riyadh (yours) and Kuwait City (the enemy's), and the hills of one square in the north. The Macintosh has the map of the first DOS release, 473.01; 473.02 changed three squares of it and added Kuwait City's base to the list of targets, which the Macintosh does have. The rules know both bases, so the jet can land there on bare ground | `KU.3DG` bytes `0F8h`, `180h`, `2F5h`: 4, 6, 3 | 6, 7, 13 | Proven in the data, and seen in our game with *Macintosh graphics*, which copied the fault until it was repaired (R169). All other world files are equal byte for byte |

## Rules that differ

| No. | What the player notices | Macintosh | DOS | How sure |
|---|---|---|---|---|
| M24 | The lock circle is about half the size: 40 of 640 points around the centre (50 with the wide display) against 48 of 320. Locking is harder | `10:01258`-`012A6` | `9EFA` | Proven; both pictures show the same width of the world ([measured for R144](mac-graphics.md#what-looks-different-and-is-the-macintoshs-own)) |
| M23 | Your own cannon rounds are marked and never count as hits on you. Both games keep your rounds in the first slots, twice the frame rate in number, and enemy rounds in the four after them. When the frame rate falls, some of your rounds in the air stand in the enemy's slots; DOS then takes one that is still close to the jet for a hit on you | `10:009B4` | `9EFA` | Proven in both codes; never seen in play on DOS, where it needs a fall of the frame rate in the very step after firing |
| M33 | The SA-12 reaches further in flight: 150 km instead of 125, and its radar sees 290 km at quality 6 instead of 250 km at quality 5. MicroProse corrected the same mismatch on the Macintosh that our fix D177 corrects | data `FFFEF406` (radar 5), `FFFEF8DA` (missile 6) | DS `2EC0`, `3394`; START `1B14` has the right numbers | Proven |
| M14 | Used-up chaff and flares stop working, and all their clocks run on. We fixed this for DOS as D110; on the Macintosh a running decoy still holds the others | `13:06A06`-`06A84` | D110 | Proven |
| M22 | Flying exactly due west. DOS then reads the heading as due east, and a bank of exactly 90 degrees to the left as 90 to the right; for that step the jet also moves east, and now and then it stays turned round ([D200](bugs.md#d200-due-west-is-read-as-due-east)). The Macintosh asks for the zero case first, and refuses a heading jump over 45 degrees or a bank jump over 165 within one step as well | `12:039AE`-`03BF0`, `03BF0`-`03C6C` | `2CB9`: `2D48`-`2DCB` | Proven, seen in the running DOS game |
| M10 | The hit flash (whole screen red for half a second) and its sound also come with the training switch on, and the flash also in the full front view, where DOS keeps it until the instruments are back. Neither game flashes in outside views | `13:052EC`-`052FA`, `12:064D0`, `11:03B64`-`03B7E` | `761A`, only when the jet can be hurt; `79BE` | Proven |
| M11 | In outside views the Macintosh still asks whether the eye is inside a hill, and the eye is then the camera: a camera in a hill crashes the jet or throws it 500 feet up. DOS leaves the question out in those views, so hills cannot be hit there (our fix D125 asks it for the jet) | `12:0478E`, `13:063B4`-`063F8` | `42E5` | Proven in the code; not seen in play |
| M15 | The slow dusk colour change leaves out one of DOS's four colour groups, 10h to 4Fh: the cockpit's. Of the group from 60h DOS changes 64 colours in views without the instruments and 56 with them; the Macintosh always 56 | `13:07468` | `4E5F` | Proven |
| M1 | The full front view, without the instruments. On the Macintosh F1 changes between it and the cockpit, and `/`, with or without Shift, comes back to whichever of the two is on. On DOS Shift+`/` chooses the full view and F1 the cockpit | `13:00712`, `0074C`, `12:04D44` | `CBE7` (view `44h`), `CBDE` | Proven, both run |
| M21 | The head-up display is narrower: 222 of 640 points (35%), or 356 (56%) with a frame after key V. On DOS it is 223 of 320 (70%), and 121 (38%) in the wide-angle view | `11:03A4E`, `11:00322`, key V `12:0233E` | clip box in `1058:0A2C` | Proven |
| M2 | The look keys are laid out differently: `,` left, `.` right, M behind, `/` front | `13:00784`-`007A0`, key codes 2Bh, 2Ch, 2Eh, 2Fh | M left, `,` right, `.` behind, `/` front | Proven |
| M42 | The autopilot key works only in the air | `13:0068A`-`00696` | `CB77`, no such test | Proven |
| M43 | Full stick with the arrow keys (127 instead of 90). On DOS a second tap in the same direction within a quarter of a second; on the Macintosh holding the key longer than two thirds of a second. The DOS manual's key list has it as "max stick movement: fast double press of the key" | `5:02014`-`02046` | `113FD`-`1141E` | Proven |
| M44 | Cannon shells fly further. DOS allows 16 of your rounds in the air and the Macintosh 32, one for every half step, so at 15 steps a second a shell reaches about 3.5 km on DOS and 6.6 km on the Macintosh. Up to 8 steps a second there is no difference, and since 30 December (`D211`) none here at any speed | `13:01238` | `D441` | Proven for the numbers; the distances are calculated |
| M45 | After an ejection only Return and Escape do anything; on DOS most keys still work, and only the view is fixed | `5:023D4`-`023F2` | `450A` | Proven |
| M34 | Three DOS faults are corrected: after 256 destroyed objects a search that finds nothing is taken for a find (Q3), a zoomed view leaves out objects too early ([Q7](bugs.md#q7-zoomed-view-distance-uses-the-view-limit)), and the cannon asks about the wrong ground object ([Q12](bugs.md#q12-the-cannons-ground-test-reads-a-stale-stack-word)). Our fixes do the same | `12:020EC`, `11:03994`-`039DE`, `10:00F2C` | `0FBD`, `E513`, `A153` | Proven |
| M35 | On the moving map, the page has more points at the same scale, so it shows more ground at every zoom step, about twice the area in our pictures; the widest step is left out | `11:05014`-`05078`, `050AE` | `8575`, `85B3`, `85F1` | Proven; the factor is measured, not calculated |
| M8 | The warning lamp for an infra-red missile stays lit; on DOS it flashes, as the radar lamp does in both games and as the manual says of both (page 26). 2.3.2 is the same | `13:0435E`-`04368`: state 1, plain on, no flash test; radar lamp `13:04374` | `6A61`-`6A75` tests bit 2 of `[3D8E]`; radar lamp `6A7D` | Proven |
| M40 | The pitch ladder has a line every 5 degrees; on DOS every 10. In the air and ground modes it goes away below 25 degrees of pitch; on DOS below 22.5 less half the bank | `11:00A28`-`00A62` and on | `1058:04B6` on; end of `1EB0` | Proven; the DOS spacing is also seen in pictures |
| M41 | The radar and missile rings on the briefing map are too small for the map: they cover 71% of the true range from west to east and 79% from north to south, so a planned route can look safe and is not. The map was enlarged, the rings were not enlarged with it. On DOS they are right (64 units to a kilometre, 146 and 195 units to a point). 2.3.2 has the same fault | `2:02A0C`-`02A62`: radius in points = km / 2 on a map drawn 1.6 and 1.92 times as large; 2.3.2 `8:029AA` | START `2E50`, `183A` | Proven |
| M36 | Three things to click with the mouse where DOS has a key or no separate step: *Eff Radar Range* and *Max Radar Range* on the briefing map (the space bar on DOS, manual page 35), *Erase Pilot* on the pilot board (the Delete or Backspace key on DOS), and *Edit Pilot* (on DOS choosing a pilot opens the skill form at once). *Decline Mission* and *Exit Debriefing*, named here at first, can be clicked in both games | `2:00004`, `5:04A10`, `5:0381E` | START `0FA3`, `623E`, box tables DS `6D1E`, `704E`; END `03D9`, box table DS `50B5` | Proven |
| M46 | The sine table behind the picture and behind the jet's own attitude has 16,384 steps a turn; on DOS 8,192. The formulas are the same, so only the rounding differs. The table behind speeds and places is the same in both games | `9:0357C`, `9:03592`; used by `11:02FAC` | `1452:0006`, `1452:0033`; `DFA9` | Proven; how far a flight drifts apart by it was not measured |
| M48 | An aircraft in the right display's target view is drawn at half the size: 23 of 640 points across where DOS has 24 of 320. Ground targets are the same size. The zoom and distance tables are identical | `11:020C6`-`020DA` halves the zoom value, `11:02694` | `BCEF` | Proven; measured on one Yak-38 |

Small things, without an effect on play: the marks of the two mission targets on the moving map are drawn only when the map is (`11:04DF0`), on DOS every step (`3ADA`), so the mark of a finished target can stay a little longer; in the preset camera view (84h) the Macintosh stops measuring its steps a second (`13:0665C`); page keys pressed outside the cockpit view are remembered on the Macintosh and ignored on DOS (`11:049F0`; `825D` tests `[368C]`); warning lamps that flash change every quarter second on the Macintosh and every step on DOS (`2:02FBE`); the camera's cross and its caption change every two steps instead of every step; on the map DOS draws the first leg of the route white and the rest in one colour, the Macintosh changes between two colours leg by leg (`12:010D8`, `9216`); the names beside the markers are pushed back inside the Macintosh's display (`10:02EF8`).

Not differences: START stores a start position 1,800 units further back at land bases (`4239`), but nothing reads it; both flight programs set the position themselves (`4BEC`, `13:0713C`). Random numbers come from the Macintosh's own generator (`9:01EE4`), and waits count 1/60-second ticks.
M32, withdrawn too: the Macintosh plays up to four effects at once beside the engine (`3:037C4`); the AdLib driver has six voice records for effects and one for the engine (ASOUND `190A`-`19BE`), and some effects take several of them.
A read-out page with SpeedFactor and FrameRate exists (`11:04B0A`), but no key opens it in 2.1.0: the only call that asks for it (`13:06704`) first tests that it is already open. 2.3.0 gave it a key.

MicroProse's notes for 2.1.0 name three changes: the keyboard is read once a step instead of by an interrupt, a crash in the opening pages is gone, and pause was repaired. DOS has none of those faults, so there is nothing to carry over.

## How sure the audit is

The owner asked this on 30 December. The ledger was therefore tested, and it did not hold everywhere: 253 rows were marked "drawing", and those had been compared less strictly than the rules.

Tested again:
- **Numbers.** Every number in the 167 pairs of the same routine, all large numbers, and the tables behind scoring.
- **Conditions.** For 167 pairs marked "same", 14 marked "differs" and 76 marked "drawing", a script lists every game variable that only one side reads and every bit test whose number differs. It was tried on a known case first (M8) and finds it. Each hit was then read in both programs.
- **The in-flight drawing.** The display, the ladder, the scales, the markers, the map, the camera, the sorted objects and the lamps were read again side by side.
- **The office pages**, line by line against START and END: launch question, ready room, pilot board, transfer request, arming page, briefing map and orders, crash, capture and rescue pages, mission replay, awards page and closing remark.
- **Texts**, in both directions.

That gave M8, M36 to M41 and the small things above. The Macintosh also has four known DOS faults: the orders test the wrong base ([Q13b](bugs.md#q13b-the-written-orders-test-the-wrong-bases-record), `2:00938`-`00950`) the roster check masks the first pilot ten times ([Q23](bugs.md#q23-the-roster-fix-up-masks-one-record-ten-times), `5:0521E`), and other aircraft turn the wrong way for a goal behind their left wing and roll over and over past a bank of 90 degrees ([D203](bugs.md#d203-aircraft-turn-right-for-a-goal-on-their-left), [D202](bugs.md#d202-a-mig-29-hunting-you-rolls-over-and-over): the limiter `12:06CD4` with the calls at `13:0202A`, `020B2`, `020F8`). No new difference in a rule of the flight, the enemies, the missiles, the damage or the scoring came out.

### Both games run side by side

The owner then asked for a deeper audit. Until then the rules had been compared by reading. Now a test program runs the same routine of both games, the Macintosh's 68020 code and the DOS code, from the
same starting state, taken from 14 recorded flights, and compares every variable afterwards. A second test changes the starting states by chance, within the values each variable really takes, about a thousand times for each routine.
The keys were compared the same way: each one pressed in both games from 18 situations (views, pages, on the ground, after an ejection and so on).

It gave the corrections and additions named at the top, and it found M22 and M33 again without being told of them. What it cannot see: drawing, sound, and a rule that needs a state none of the 14 flights came near.

### The third pass

- **Read again**, in the Macintosh's assembly and in the DOS code: M2, M3, M5, M6, M9 to M19, M21, M23 to M26, M29 to M31, M34, M35, M37 to M41, U1 and U5. M20, M27 and M28 only in part. **Not read a second time:** M4, M32, M36, U2 to U4, U6, U7.
- **The step routine** (`3ADA`, `13:057FA`), which the side-by-side run could follow only in 26 of 3,239 cases, was read in full: only M7, M11, M12 and the small things above. So was every condition on the script's list that sits in a routine the two games had not run side by side.
- **Obstacles in the way** (`78FD`) with real models, 16,824 places: no difference. In an artificial state 2 of 11,790 differed, at the very edge.
- **Aircraft pulling up before hills** (`5852`, `13:021AC`): the same code; in 3,600 made-up states only roundings of one unit and what follows from them.
- **The mission generator** (START `4239`, `2:03828`), read in full: the same rules, limits and draws of chance.
- **Scoring, awards and promotion** (END `3021`, `2476`, `2AFA`, `2BEC`, `7:0468E` and on): the same in every case, and no random numbers in them.
- **Starting values** (27) and the small sine table: identical. The Macintosh has room for 500 pieces of scenery and DOS for 571; the fullest theatre, Central Europe, has 447 in both.

Still thin:
- **The 3-D engine's inner routines** (resource 9). Turning a corner, projecting it, clipping at the near plane and multiplying matrices were read instruction by instruction and do the same arithmetic. The rest was compared by structure, and nothing in it was run with the same numbers in both.
- **One direction.** The ledger goes from each Macintosh routine to DOS. What only DOS has was looked for by variables, keys and texts, not with a row for every DOS routine.
- **Nothing was played on a Macintosh.** The films (M27), the camera in a hill (M11), a DOS pilot file (M28), the parachute (M39) and 60 steps (M7) are read, not seen.

## The 2.3.2 update

Compared by program first: calls, tests, numbers and variables of every routine, paired between the two versions. What differed was then read in the assembly.
680 of the 972 routines are the same, 246 differ only by the compiler, 21 are changed, 25 are new (the film player and the sound part), and 31 are gone (the old ones).
**No rule of the flight, the enemies, the weapons, the damage or the scoring changed.** The notes for 2.2.0 to 2.3.2 agree with that. What changed:

| No. | What the player notices | 2.3.2 | How sure |
|---|---|---|---|
| U1 | A speed setting, Command-3 or the menu: Realistic, Quick, Fast, Warp. Quick is the default by MicroProse's notes. The last three let every picture stand for 1/3, 1/2 or 1 second, however fast the computer is, so the game runs faster than the clock | `13:00B50`, `2:0407E`, `13:04B52` | Proven |
| U2 | Key help, Command-H: three pictures one after another | `2:04360` | Proven |
| U3 | A page with frame rate, speed, key repeat, sensitivity and detail, Command-1 | `11:0497A` | Proven |
| U4 | Key repeat of 1 to 5 a second, Command-2 or the menu | `13:00C40`, `5:01FB0` | Proven |
| U5 | Keypad 0 also changes how strongly the joystick acts, except at Realistic | `12:0220C` | Proven |
| U6 | Hitting a mountain no longer damages the program's own memory (our [D10](bugs.md#d10-mountain-collision-stack-corruption-macintosh), a Macintosh-only fault) | `9:011C4`-`011CA` | Proven |
| U7 | A newer film player, and the sound part rewritten; still four effects beside the engine | `8:031DA`-`03FD8`, `3:04698`-`04B0A` | Proven |

DOS has nothing like U1, U2 and U4; it runs on the clock of the computer as our game does. Of U3 it has the frame rate alone (Alt+F), of U5 the sensitivity for the keyboard alone (Insert), as 2.1.0 has. More about this version: [other versions](other-versions.md#macintosh-210-and-232-1994).

## M7: what 60 steps would do

Read in the assembly of 2.1.0 on 30 December 2026, not run. S is the number of steps a second. The flight and missile code divides by S in whole numbers, as DOS does, and keeps no remainders.

- **Speed measure.** S = 60 / the average number of 1/60-second ticks a step, itself rounded down (`13:065C0`-`0667E`). S is therefore 60, 30, 20, 15, 12 and so on, and the game's clock runs slow when the true figure lies between two of them.
- **Airspeed** stops changing within 16 x S internal units of its target, 27 to a knot (`12:02F7E`-`02F9C`, DOS `26FF`-`2732`): about 9 knots at S 15, 36 at S 60.
- **Thrust** closes on the throttle by a quarter of the gap / S, plus 1 each step while below it (`12:02C16`-`02C44`, DOS `24E4`-`2503`): the 1 is worth 15 a second at S 15 and 60 at S 60.
- **Cannon.** A shell moves 112 / S units a step (`13:06B7A`): 7 at S 15, 1 at S 60. A round costs 40 / S (`13:06B50`): nothing above S 40. The Macintosh allows 32 rounds in the air and DOS 16 (`13:01292`, `D47C`), one every second step, so a shell reaches at most 224 units on DOS at S 15 (about 3.5 km), 420 on the Macintosh at S 15 and 64 at S 60.
- **Missiles.** Hit distance, SA-5 lifetime and acceleration: see D1PROX, D1TTL and D1ACCEL in [bugs.md](bugs.md).

So the Macintosh is no model for running our game at 30 or 60 steps.

## Which differences might be worth an option

A list for the owner to choose from; none is built.

| Difference | For | Against |
|---|---|---|
| M16, swinging the camera in Slot View | Useful for looking and for pictures; no rule changes | Needs two keys that DOS uses for the tracking camera |
| M19, contacts and hits in a line of their own | Messages no longer push each other out | Changes the head-up display |
| M12, M9, M13, M5: the second landing message, "primary target" after an air kill, the click when a countermeasure is used up, sounds for gear and bay | Small, and we have the Macintosh recordings | Sounds DOS never made; off by default like the other Macintosh-only sounds |
| M3, Command-N's four states | In training the dusk and dawn changes could run again after Alt+N | Training only |
| M25, flying with the mouse | No joystick needed | MicroProse itself calls it very difficult |
| U1, faster speeds | Shortens long approaches | The game has fast time already, and MicroProse warned of worse enemy flying |

Not suggested: M10 (a flash without damage), M11 (camera in a hill crashes the jet), M23 and M24 (they make the game harder or hide something).
