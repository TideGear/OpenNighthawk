# The Macintosh game compared with the DOS game

A reading of every routine in the Macintosh 2.1.0 program next to its DOS counterpart, asked for by the owner on 29 December 2026.
**All 898 routines are read and recorded** (state of 30 December 2026), one row each in [mac-read.tsv](mac-read.tsv). The goal text said 865 routines; the program has 898.
**Still unfinished:** the assembly checks, the data tables and the 2.3.2 update (see "Still to do").

Corrected on 30 December: M1 and M21 were listed as Macintosh features that DOS lacks. DOS has both in another form, so they moved to "Rules that differ".

Nothing found here is built. The owner decides what, if anything, becomes an option.

## Result so far

The Macintosh game is the same C source compiled for another computer. These parts were compared and follow the same rules: air combat,
enemy behaviour, missiles, damage, objectives, landing, mission loading and saving, waypoints, instrument landing, the flight formulas, the 3-D engine, the map,
target choice, photographs, scoring, awards, promotion, the debriefing, the transfer request and the pilots' settings.
The 109 numbers behind scoring and awards (END `DS:0DB6`-`0E8F`, Macintosh `FFFF4E9A`) are identical. So are the flight's tables of 29 aircraft and 19 of its 20 weapon loads (the last has another name, `Bay` for `20 mm`),
the turn rates and the loads per bay, and 39 of 40 missiles and 21 of 22 radars: only the SA-12 differs (M33).

The differences are below, the ones a player would notice most first in each table.

How sure:
- **Proven**: read in the Macintosh's assembly as well as in the C that Ghidra made from it, and in the DOS code.
- **Read**: seen in Ghidra's C and in the DOS code; the assembly is still to be checked.
- **Not proven**: a step is missing; the note says which.

"Reached" says whether normal play can get there. Addresses: Macintosh `CODE resource:offset` of 2.1.0; DOS VGAME unless named.

## What the Macintosh has and DOS lacks

| No. | What the player notices | Macintosh | DOS | How sure | Reached |
|---|---|---|---|---|---|
| M17 | The screen fades to black at 8 G and comes back below it. Built for *Macintosh graphics* (R144) | `12:02D50`-`02DEE` | `25CA`, nothing there | Proven | Yes |
| M16 | In Slot View (Shift+F1), holding `[` or `]` swings the camera around the jet. On DOS those two keys zoom the tracking camera instead; both games zoom the outside views with Z and X | `12:02474`-`024BC`, `12:03EE6` | `2F9D`, view `87h`: heading only, no such term; `8575`, `85B3` zoom | Keys proven; the camera's turn read | Yes |
| M19 | Contacts and hits scroll along the bottom of the head-up display, up to five waiting, apart from the main messages; outside views show them on a second line | `11:0551A`, `11:005BE` | One place for all messages | Read | Yes |
| M7 | Up to 60 steps a second | `13:01238` | 15 | Read | Yes |
| M27 | Six short films: opening (two), start, landing, retirement after 99 missions, and one more; office pages with sounds | `8:00144`, `5:05D6E`, `7:02718`, `7:03A00` | Still pictures and small animations | Read | Yes |
| M18 | The ThrustMaster throttle sets the thrust directly from 0 to 100% | `12:0233E` | Keys only | Read | With that hardware |
| M25 | Mouse flying, with a small cross that shows how far the stick is pushed | `11:0054A` | No mouse in flight | Read | Yes |
| M5 | Sounds for the gear and bay doors and for a refused release; waypoints moved with Shift and the keypad; keypad 0 changes the keyboard's sensitivity | `13:00004` | `C8E6`-`D3F8` | Read | Yes |
| M13 | A click when no countermeasure is left | `13:06870` | Silent | Read | Yes |
| M12 | Two spoken landing messages, chosen by chance | `13:057FA` | One | Read | Yes |
| M9 | "Primary target" is spoken 4 seconds after shooting down the main air target too | `13:04F04`-`04F12` | `72D8` sets no speech | Proven | Yes |
| M20 | An opening wipe with a sound at the first picture; short fades when the view changes | `12:04D96`, `12:04F32` | Direct cut | Read | Yes |
| M3 | Command-N in training steps through four states from day to night | `13:00004` | Alt+N only on and off | Read | Yes |
| M28 | A pilot file of the DOS size (802 bytes) is accepted and its numbers turned round | `5:052BC` | | Read; not tried with a real file | Only with such a file |
| M29 | On the arming page, clicking the weapon that is already in a bay empties the bay | `5:00F82`-`01002` | START `0963` loads it again | Proven | Yes |
| M31 | Pausing brings up a menu bar: small or large window, keyboard, ThrustMaster, Gravis MouseStick or mouse, four detail levels, sound level, engine sound. DOS offers detail and sound by key and the stick before the flight; it has no window size | `2:06F8E`, `2:07206`, `MENU` 129-133 | No menu in flight | Read | Yes |
| M32 | Up to four sound effects play at once, beside the engine's loop | `3:037C4`, `3:039A8` | Not compared yet: how many the DOS sound drivers mix | Read | Yes |

## What DOS has and the Macintosh lacks

| No. | What the player notices | DOS | Macintosh | How sure |
|---|---|---|---|---|
| M30 | The wide-angle view, key C: about 120 degrees instead of 60 (`[294B]`). The Macintosh still has the drawing code, but its only writes to that switch clear it or put the old value back | `1EB0` (key `2E63h`) | cleared at `13:05888`; `12:04724`-`04798`, `11:01E36`-`023D2` | Proven for direct writes; a write through a pointer is not ruled out |
| M4 | Alt+W, Alt+H, Alt+C (cockpit height), and Home and End on the waypoint page (mission clock 60 seconds back or on). The Macintosh still has the code for Home and End, but its key numbers never reach it | `34A`, `466E` and the key arms | `13:00EA6` | Read |
| M6 | The engine's sound follows the airspeed. On the Macintosh it is one loop that stops with the engine, at sound level 0, or after an ejection | `D41F` | `13:011BE` | Read |
| M8 | The infra-red warning lamp flashes; on the Macintosh it stays lit | `683E` | `13:03E2E` | Read |
| M26 | A dark strip at the bottom of the full front view; the Macintosh shows the picture there | `2F9D`, view `44h` | `12:03EE6` | Read |

## Rules that differ

| No. | What the player notices | Macintosh | DOS | How sure |
|---|---|---|---|---|
| M24 | The lock circle is about half the size: 40 of 640 points around the centre (50 with the wide display) against 48 of 320. Locking is harder | `10:01258`-`012A6` | `9EFA` | Numbers proven; the picture's scale (`12:04698`) is still to be confirmed |
| M23 | Your own cannon rounds are marked and never count as hits on you. On DOS any round in the four slots after the counter counts as enemy fire, so your own could | `10:009B4` | `9EFA` | Not proven: the DOS side is read only, never seen in play |
| M33 | The SA-12 reaches further in flight: 150 km instead of 125, and its radar sees 290 km at quality 6 instead of 250 km at quality 5. MicroProse corrected the same mismatch on the Macintosh that our fix D177 corrects | data `FFFEF406` (radar 5), `FFFEF8DA` (missile 6) | DS `2EC0`, `3394`; START `1B14` has the right numbers | Proven |
| M14 | Used-up chaff and flares stop working, and all their clocks run on. We fixed this for DOS as D110; on the Macintosh a running decoy still holds the others | `13:06A06`-`06A84` | D110 | Proven |
| M22 | A heading jump over 45 degrees or a bank jump over 165 degrees within one step is refused | `12:03BF0`-`03C6C` | `2CB9`, no limits | Proven in the code; not proven that DOS ever makes such a jump in play |
| M10 | The hit flash (whole screen red for half a second) and its sound also come with the training switch on | `13:052EC`-`052FA`, `12:064D0` | `761A`, only when the jet can be hurt | Proven |
| M11 | Flying into a hill also counts in outside views. DOS ignores it there (our fix D125) | `13:057FA` | `42E5` | Not proven: assembly still to be checked |
| M15 | The slow dusk colour change leaves out one of DOS's four colour groups | `13:07468` | `4E5F` | Read |
| M1 | The full front view without the head-up display: F1 pressed again, or `/` with Shift. DOS has the same view on Shift+`/` only, and F1 only goes back to the cockpit | `13:00712`, `12:04D44` | `CBE7` (view `44h`), `CBDE` | Proven |
| M21 | The head-up display is narrower: 222 of 640 points (35%), or 356 (56%) with a frame after key V. On DOS it is 223 of 320 (70%), and 121 (38%) in the wide-angle view | `11:03A4E`, `11:00322`, key V `12:0233E` | clip box in `1058:0A2C` | Read |
| M2 | The look keys are laid out differently: `,` left, `.` right, M behind, `/` front | `13:00004` | M left, `,` right, `.` behind, `/` front | Read |
| M5 | The autopilot key works only in the air | `13:00004` | `CB77`, no such test | Read |

Not differences: START also stores a start position 1,800 units further back at land bases (`4239`), but nothing reads it; both flight programs set the position themselves (`4BEC`, `13:0713C`). Random numbers come from the Macintosh's own generator (`9:01EE4`), and waits count 1/60-second ticks.
A page with SpeedFactor and FrameRate exists (`11:04B0A`); no way to reach it was found, and that is not proven.

## Still to do

1. **Assembly checks** for every "Read" and "Not proven" row above, and what M4, M21 and the read-out page need.
2. **Data tables:** the G limits are left; aircraft, missiles, radars, weapon loads, turn rates and scoring are done.
3. **To confirm:** the closest map zoom covering twice the area,
   and the fixes named in the 2.1 release notes.
4. **The 2.3.2 update:** list what it changed and compare that in the same way. Known so far: [other versions](other-versions.md#macintosh-210-and-232-1994).
5. A summary for the owner: what a player would notice most, and which differences might be worth offering as options.
