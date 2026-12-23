# Fix plan for D110 to D166

Written 22 December 2026 for the owner. Nothing here is built yet. Evidence for each bug is in [bugs.md](bugs.md); counts, trials and the Mac
comparison are in [gameplay-audit.md](gameplay-audit.md).

The 57 entries split into 42 clear bugs, Q21's correction (D144), 8 that need an owner decision, 5 that cannot matter in this app, and D145, which cannot
happen. Three more questions come from the [detection audit](detection-audit.md).

## Rules for every fix

1. **Change the faulty instruction, not the routine around it.** Reuse the game's own calculation wherever a correct one exists.
2. **Every fix has its own ID and switch**, on in normal play, off with `--fixes original`. The original code and old replays stay exact.
3. **Prefer no new state.** Where a fix must remember something (D153, perhaps D159), it is kept per machine, like D34's records, and cleared when the program restarts.
4. **Proof per fix:** fails before, passes after, using the scripts that proved the bug; a control where the fix must change nothing; both engines agree;
   off is identical to today.
5. **Look at the neighbours.** Fixes that share a routine are built and tested together, on and off in every combination.
6. **Three waves, one full gate each.** A fault then points at a small group. Each wave is replayed on recorded flights, with countermeasures and without.

## Clear bugs

### Wave 1: combat and detection

| ID | Fix | Why this is the intent |
|---|---|---|
| Q21 (D144) | Above 45 degrees of bank, still run the game's own impact calculation (`AD89`-`ADD5`), but skip its drawing. Replaces the held value, which is wrong because `[DEBE]` is shared | The width formula right after it needs that point |
| D111 | Divide the frame counter as unsigned at `627F` and `47D9`-`47DC`, and in the beacon label (`B012`) | Fuel already does |
| D110 | Clear a flare, chaff or decoy record when its timer reaches 0 | The map already hides it, the manual says missiles resume, the Mac clears it |
| D112 | Swap the kinds in the tail test (`72B0`): first generation needs the tail, second does not | Manual, and the jammer rule at `7123` |
| D113 | Test bit 0 only (`4566`) | The gear key and lamp use bit 0 |
| D114 | Absolute value of -32,768 becomes 32,767 (`EE0C`). All callers are checked first; if any relies on the old value, fix the six known tests instead | Directly behind is not ahead |
| D115 | Keep the full 32-bit product (`5582`) | Same formula without the overflow |
| D116 | Stop the cooldown at its floor (`5286`) | It is a countdown |
| D117 | Clear the shot's slot only on the first frame of its four (`5876`) | The wreck-smoke clear just above does this |
| D118 | Off screen, skip the drawing but still run the hit tests (`A239`-`A245`) | A hit should not depend on where the player looks. Ships with D117 |
| D121 | Look for a free slot before taking a round. A round lost to a damaged dispenser stays lost | Nothing was released |
| D123 | Look for a free weapon slot before taking the store | Nothing was launched |
| D131 | Choose among real sites only (`5969`) | The extra entry is empty |

D117 and D118 have had little live fire so far. Before the wave is accepted they get a test with fighters held at gun range from all sides, and hits per
minute are reported to the owner.

### Wave 2: flight, navigation and displays

| ID | Fix | Why this is the intent |
|---|---|---|
| D119 | Ignore Home, End and keypad 7 and 1 there (`D2CC`, `D2D4`) | The manual gives them no function; they are steering keys |
| D120 | Update the bearing and waypoint each frame when the main HUD is not drawn, with the same rule | Same autopilot, same flight, in every view |
| D124 | Judge each round where it landed. The explosion on screen keeps its own position | Rounds destroyed targets they missed |
| D159 | A shell's hit no longer replaces the designated building. Same code as D124 and Q12 | Bombs do not |
| D126 | Catapult only when standing on the deck (`2025`) | It is a catapult |
| D128 | Signed shift at `9811` | The height can be negative |
| D130 | Limit the height difference before multiplying (`228E`-`2295`) | The next step limits it anyway |
| D132 | Projection uses the real burn formula | The two should agree |
| D133 | Lock only on a target ahead, using the bearing `B905` works out just before | The code tests for "ahead", with an old value |
| D141 | Use the jet's own field for its height (`6152`) | It is parked there |
| D142 | At zero throttle, still lose the leak | The leak is not the engine |
| D143 | Limit the bar without the wrap rule (`928B`) | Short of fuel means empty |
| D146 | Look for supplies on every station (`B083`) | Any station can hold them |
| D155 | Accept slot 8 (`A81B`) | It is a player slot |
| D158 | Wrap the displayed clock at 24 hours | Clocks do |
| D162 | Full-range distance test for this one call (`9E43`). Q11's parked jets stay untouched | Far away is not near |

### Wave 3: scoring, screens, start-up and sound

| ID | Fix | Why this is the intent |
|---|---|---|
| D134 | Ignore the "destroyed" bit when counting and logging a hit (`74CC`, `74D6`), with D34's extra records covered. The satellite map is tested too | A building's copy is still that building |
| D137 | Copy the new choices into the roster table before saving (`5DFE`) | The save is there to keep them |
| D140 | Count the target when there is a penalty (`324A`) | Air kills do |
| D147 | A negative rating always counts as 0 (`3059`), even without the end entry. Works with D12 | The normal path does this |
| D150 | Restore the page state after answering N | The report expects it |
| D151, D156 | Correct the two loop limits (`0FFF`, `057E`) | The Mac versions are right |
| D135, D165 | Compare elapsed time so that clock wraps are harmless | The waits are a few seconds or less |
| D136 | Act on key releases even while Shift is down | The key is up |
| D138 | A joystick that does not answer reads as centred | No input is not full left |
| D152 | Limit the bend, as Q16 does for volume | MIDI allows 0 to 7Fh |
| D153 | Remember all six notes of the chord so each is ended | Notes should stop |
| D154 | Choose the explosion variation at random, as the Roland driver does | The variations are there and never used |

## Needs the owner's decision

| # | Subject | Why it is not clear | Suggestion |
|---|---|---|---|
| 1 | D122: a flare or chaff *behind* a missile destroys it | May be meant: the missile flew past the decoy and lost you. But it also kills missiles launched after the decoy. With D110 it raises hits from 8 to 16 in about 115 launches | Fix |
| 2 | D110, second half: only one countermeasure counts down at a time, so flares last longer in a row and freeze while a decoy runs | The Mac programmers changed this routine and kept it | Fix: each has its own timer |
| 3 | D127: how fast should a stall drop the nose? | It depended on the PC: 14 degrees a second at 5 updates, 26 at 9, 44 now | As at 8 updates, about 23 |
| 4 | D129: how long to wait after parking? | The formula is upside down, so no intended time can be read from it. Now about 1 to 2 s | About 6 s, as at 8 updates |
| 5 | D125: outside views ignore flying into mountains | Probably deliberate, as the test uses the camera. A fix would need a new test on the jet itself | Leave |
| 6 | D148, D157: the Purple Heart page is not shown if you also win a points medal or a promotion | D157 has code that clears it on purpose. The medal is recorded either way | Show every award |
| 7 | D149: a captured pilot is still promoted on mission 99 | Written as a special case | Leave |
| 8 | D163: the two Rockeyes' ratings are swapped against the manual | The Mac has the same table | Swap them. The rows are exactly each other's in the manual, and the rest of the bomb and missile table follows it closely |
| 9 | SA-14 infantry never fire, though the manual and briefing map have them | Cut or disconnected, unknown. It would make the game harder | An option, off by default |
| 10 | A missile keeps its guidance after its launcher is destroyed | Every version does it. But the code does test the launcher's tracking mark (`71E1`, `71FD`), the manual (p. 79) says guidance needs tracking, and destroying the launcher just never clears the mark | Fix: clear the mark when the launcher is destroyed |
| 11 | Friendly and neutral aircraft raise the enemy alarm | Ground sites skip this for neutrals, aircraft do not. The manual (p. 95) warns against being seen by neutrals | Leave |
| 12 | D139, D160, D161, D164, D166: monochrome VGA, missing files, missing sound card, state left behind in DOS | Real, but in this app they cannot happen or need a damaged install, and D166 has nothing to act on | Leave, documented |

## Not planned

D145 cannot happen. The remaining "probably" and "too small to matter" items in the two audits stay as they are.

## Order and cost

Q21 comes first, because it corrects a fix that ships today. Then waves 1, 2 and 3. Each new override changes the generated code, so each wave ends with a
regeneration, the full gate and a test build for the owner. A release follows only when the owner asks. The owner should fly wave 1, since it is the one
that changes difficulty.
