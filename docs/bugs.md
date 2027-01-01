# Bugs in the original game

The defects of the original DOS release of *F-117A Nighthawk Stealth Fighter
2.0*, as GOG and Steam ship it (with MicroProse's final 473.04 update applied; the two releases' game files are byte-identical), and
this project's fixes. It is for anyone deciding which bugs to fix and how.

**Confirmed defects in the shipped DOS code are preserved deliberately.** The
recompiled code is the original's machine code translated instruction for
instruction, so it does what the original did, defects included. That is
what 1:1 parity means. Fixes are switchable patches layered on top (see
[How a fix attaches](#how-a-fix-attaches)). The app's normal play enables all
143 fixes (145 registered including the `QUIZ` and `TERRAIN` options, Q11, D6, D8 and D189 retired), including the D1REAL timing and D1PROX
balance choices (owner's decision, 17 October 2026). In the app,
`--fixes original` turns them all off and `--fixes recommended` restores the
set; `--fix none` clears it and a following `--fix ID` selects a subset;
`--list-fixes` prints each fix and whether it is on. The headless runner
starts with fixes off, ordinary parity routes explicitly clear them, and
fix-specific checks enable only theirs, so the original's behaviour stays
independently testable. Replays restore the recorded set; a log without a
fix header means the original. The [`QUIZ` option](#the-copy-protection-quiz-option)
is never part of the normal-play set, and [`TERRAIN`](#the-terrain-masking-option) has a setting of its own.

Most entries were first established by the Reimp, the author's earlier
private project (see [provenance.md](provenance.md)). They are restated here
with its evidence; the detail lives in its bug catalogue, cited as *Reimp
catalogue* with line numbers as of Reimp commit `cfb8cec9` unless another
commit is named. Addresses are **always given with their program**: START,
VGAME and END all load at the same segment, so a bare address is ambiguous.
They are image offsets of the unpacked load module unless marked otherwise.
ASOUND.117 entries may also give the code-segment IP (segment `0x01B6`, IP =
image - `0x1B60`); RSOUND.117 entries give the IP (segment `0x023E`).

Status values:

- **Confirmed**: traced to instructions in the shipped binaries, and seen in the original's own code during a flight, a mission or a menu
  played normally.
- **Confirmed (staged)**: the same, but the fault was shown from a state we set up (an aircraft moved, a value written, bad data supplied).
  It may be rare in play, or never have been met there.
- **Confirmed (code)**: certain from the instructions, not run.
- **Reported**: known from players, vendors or MicroProse, not yet located.
- **Recomp**: found or confirmed by this project.
- **Probable**: looks like a mistake, but the authors' intent is not established.
- **Data differs from the manual**: the game's numbers contradict the printed manual; the owner chose the manual.
- **Explained**: a reported symptom traced to another entry's defect.
- **Option**: a deliberate change to the original's timing, balance or content, not a
  repair of a single faulty instruction.
- **Retired**: a fix we shipped and took back.
- **Closed**: not reproduced, not established for DOS, not a defect, or it cannot happen; evidence and reopening criteria are kept.

The last column says how a bug is fixed. `--fix ID` is a fix you have now: on in normal play, and listed under that ID in the app's Choose fixes screen.
"Planned" means approved and not built yet; the waves are in the [fix plan](fix-plan.md). "Left alone" means that nothing will be changed, with the reason
in the entry. Smaller findings that never got a number are in the plan's [Left alone](fix-plan.md#left-alone) list.

## Summary

| ID | Status | Program | Defect | Fix |
|---|---|---|---|---|
| [D1](#d1-the-frame-rate-controller-does-not-keep-world-time-at-real-time) | Confirmed | VGAME | Frame-rate estimate and its clamp at 15 make world speed depend on machine speed; the reported oscillation is not reproduced | `--fix D1` (D1REAL takes its place in normal play) |
| [D1TTL](#d1ttl-long-lived-sa-5-missiles-cannot-cause-proximity-damage) | Recomp | VGAME | SA-5 lifetime crosses the signed boundary at S >= 14, suppressing proximity damage | `--fix D1TTL` |
| [D1REAL](#d1real-real-time-simulation-cadence) | Option (timing) | VGAME | Original simulation clock varies with CPU speed | `--fix D1REAL` |
| [D1SLOT](#d1slot-cancelled-incoming-missiles-keep-their-launchers-slot-occupied) | Recomp | VGAME | Seeker-cleared life underflows to FFFF, keeping the launcher's slot occupied | `--fix D1SLOT` |
| [D1ACCEL](#d1accel-incoming-missile-acceleration-depends-on-s) | Recomp | VGAME | Incoming missile acceleration is per frame rather than per simulated second | `--fix D1ACCEL` |
| [D1PROX](#d1prox-incoming-proximity-distance-shrinks-with-s) | Option (balance) | VGAME | Proximity hit distance and movement sampling depend on S | `--fix D1PROX` |
| [D2](#d2-adlib-digitised-speech-can-hang-the-game) | Confirmed | ASOUND.117 | Digitised speech busy-waits; can hang the game | `--fix D2` |
| [D3](#d3-keypad-keys-on-the-sound-driver-screen-quit-to-dos) | Confirmed | SETUP | A keypad digit with NumLock off quits to DOS from the sound screen | `--fix D3` |
| [D4](#d4-secret-airstrip-missions-are-disabled-outside-the-gulf) | Confirmed | START + .WLD | Secret-airstrip missions disabled in Libya, North Cape, Middle East | `--fix D4` |
| [D5](#d5-supply-drops-never-award-credit) | Confirmed | VGAME | Supply drops never award credit (despite the 473.04 note) | `--fix D5` |
| [D6](#d6-stealth-mountains) | Retired (22 Dec 2026) | world data + VGAME | Twenty map squares give no radar strength. Judged to be intended | left alone |
| [D7](#d7-strike-training-does-not-complete-reported) | Explained | VGAME | Strike training seems not to complete: a laser-guided bomb dropped low must be dropped close, as the manual says | left alone |
| [D8](#d8-laser-guided-bomb-pitch-clamp) | Retired (24 Dec 2026) | VGAME | A laser-guided bomb never glides flatter than 11.25 degrees down. That is the reach the manual gives | left alone |
| [D10](#d10-mountain-collision-stack-corruption-macintosh) | Closed: Mac only | Macintosh | Mountain-collision stack corruption; no DOS equivalent established | left alone |
| [D11](#d11-fragile-saves) | Confirmed (code) | START | Fragile saves: ROSTER.FIL truncated in place | `--fix D11` |
| [D12](#d12-ends-hidden-rating-tally-mixes-signed-and-unsigned) | Confirmed (staged) | END | Signed/unsigned mix in the hidden campaign rating tally | `--fix D12` |
| [D34](#d34-the-destroyed-object-table-has-no-end) | Confirmed (staged) | VGAME | Destroyed-object table has no bound; long missions corrupt state | `--fix D34` |
| [D35](#d35-fast-machines-stop-after-the-intro-reported) | Closed: not reproduced | DOS startup | Historical fast-machine startup failure; cause unconfirmed | left alone |
| [D36](#d36-later-mt-32s-play-no-engine-sound-reported) | Closed: not reproduced | RSOUND.117 / Roland | Historical missing engine sound; not reproduced on available MT-32 ROMs | left alone |
| [D104](#d104-the-pc-speakers-engine-note-ignores-the-airspeed) | Confirmed | ISOUND.117 | The PC speaker's engine note ignores the airspeed | `--fix D104` |
| [D105](#d105-jets-parked-at-a-runway-end-can-stand-inside-a-building) | Confirmed | VGAME | Jets parked at a runway end can stand inside a building (five theatres) | `--fix D105` |
| [D106](#d106-a-parked-aircraft-seen-from-above-has-a-second-shadow-cutting-through-it) | Confirmed | VGAME | A parked aircraft seen from above has a second shadow cutting through it | `--fix D106` |
| [D107](#d107-adlib-speech-plays-about-5-per-cent-higher-than-the-pc-speakers) | Confirmed | ASOUND.117 | AdLib speech plays about 5 per cent higher than the PC speaker's | `--fix D107` |
| [D108](#d108-a-persian-gulf-bridge-runs-into-the-pad-at-its-end) | Confirmed | PG.3DT | A Persian Gulf bridge's north ramp runs into the corner building of the pad at its end (96 places) | `--fix D108` |
| [D109](#d109-a-middle-east-desert-patch-floats-above-the-clouds) | Probable | ME.3DT | Ten copies of a desert patch float above the clouds | `--fix D109` |
| [SEA](#sea-a-strip-of-green-ground-shows-in-vietnams-water) | Confirmed | VN.3DX | A strip of bright green ground shows in Vietnam's open water | `--fix SEA` |
| [D110](#d110-expired-flares-and-chaff-keep-working) | Confirmed (staged) | VGAME | Expired flares and chaff still draw missiles; one running marker freezes the timers of the others | `--fix D110`, `--fix D110T` (the timers) |
| [D111](#d111-two-faults-once-the-frame-counter-passes-32767) | Confirmed (staged) | VGAME | After frame 32,768 aircraft other than slot 0 stop scanning, and the gun code zeroes 15 map pointers, so mountains and sea can be drawn wrongly | `--fix D111` |
| [D112](#d112-infrared-missile-generations-are-swapped) | Confirmed (staged) | VGAME | The tail-only rule is applied to second-generation infrared missiles instead of the first generation | `--fix D112` |
| [D113](#d113-the-lockheed-gear-penalty-depends-on-unrelated-switches) | Confirmed | VGAME | The Lockheed gear-down signature penalty vanishes when any unrelated switch is on | `--fix D113` |
| [D114](#d114-an-exact-half-turn-passes-angle-checks) | Confirmed | VGAME | An exact half-turn has no absolute value, so a target exactly behind passes angle checks | `--fix D114` |
| [D115](#d115-a-long-range-radar-return-can-overflow) | Confirmed (staged) | VGAME | A long-range radar return can overflow from strongly negative to strongly positive | `--fix D115` |
| [D116](#d116-the-ground-scan-cooldown-wraps) | Confirmed (staged) | VGAME | The shared ground-scan cooldown wraps after about 68 quiet minutes and blocks ground scans | `--fix D116` |
| [D117](#d117-enemy-cannon-shots-last-one-frame) | Confirmed | VGAME | Enemy cannon shots are erased one frame after they are fired, so enemy guns almost never reach the player (the fix also keeps enemy shots that come down from destroying things in your name) | `--fix D117` |
| [D118](#d118-gunfire-counts-only-when-it-is-on-screen) | Confirmed (staged) | VGAME | Gunfire is tested for hits only while the tracer is in the current view, so looking away prevents hits | `--fix D118` |
| [D119](#d119-home-and-end-move-the-mission-clock) | Confirmed | VGAME | Home/End (keypad 7/1) move the mission clock a minute per press while the navigation display is up | `--fix D119` |
| [D120](#d120-the-autopilot-depends-on-the-view) | Confirmed (staged) | VGAME | The autopilot's bearing and waypoint freeze outside the forward view, and the small HUD never advances the waypoint | `--fix D120` |
| [D121](#d121-countermeasures-can-be-used-up-with-nothing-released) | Confirmed | VGAME | A flare, chaff or decoy is used up with nothing released when its slots are busy | `--fix D121` |
| [D122](#d122-countermeasures-behind-a-missile-kill-it) | Confirmed (staged) | VGAME | A flare or chaff point behind an incoming missile kills it, even one spent long before | `--fix D122` |
| [D123](#d123-a-fifth-weapon-in-flight-is-wasted) | Confirmed (staged) | VGAME | A fifth weapon fired while four are in flight is used up and logged but never launched | `--fix D123` |
| [D124](#d124-cannon-rounds-are-judged-at-the-last-explosion) | Confirmed (staged) | VGAME | Cannon rounds hitting the ground are judged at the last explosion while it is still running | `--fix D124` |
| [D125](#d125-mountains-cannot-be-hit-in-outside-views) | Confirmed (staged) | VGAME | Mountains and other solid models cannot be hit in outside views | `--fix D125` |
| [D126](#d126-the-carrier-catapult-works-in-mid-air) | Confirmed (staged) | VGAME | Retracting the brakes at full throttle above a carrier cuts the speed to 50 knots, at any height | `--fix D126` |
| [D127](#d127-stalls-depend-on-the-frame-rate) | Confirmed (staged) | VGAME | The stall's nose drop is applied per frame, so stalls are harsher on faster machines | `--fix D127` |
| [D128](#d128-the-carrier-glide-slope-reverses-below-128-feet) | Confirmed (staged) | VGAME | On a carrier approach below 128 feet the ILS glide-slope bar says too high | `--fix D128` |
| [D129](#d129-the-wait-after-parking-disappears-on-faster-machines) | Confirmed | VGAME | The wait after parking is divided by the frame rate, so the flight ends at once on faster machines | `--fix D129` |
| [D130](#d130-the-autopilot-settles-4096-feet-too-low) | Confirmed | VGAME | The autopilot dives and settles about 4,100 feet too low once the jet is more than 2,048 feet under its set height | `--fix D130` |
| [D131](#d131-aircraft-can-head-for-a-site-that-does-not-exist) | Confirmed | VGAME | Computer-flown aircraft can pick an empty entry past the end of the site table and head for the map corner | `--fix D131` |
| [D132](#d132-the-fuel-projection-is-too-hopeful) | Confirmed | VGAME | The fuel projection on the navigation display leaves out part of the burn, so it is too hopeful below full throttle | `--fix D132` |
| [D133](#d133-laser-guided-bombs-stay-locked-on-targets-behind-the-jet) | Confirmed (staged) | VGAME | A laser-guided bomb keeps its lock when the target is beside or behind the jet | `--fix D133` |
| [D134](#d134-destroyed-buildings-mark-their-copies) | Confirmed (staged) | VGAME | After a building is destroyed, copies of it elsewhere on the map are mis-tallied when destroyed, and the count goes into an aircraft record | `--fix D134` |
| [D135](#d135-the-logo-hangs-at-half-past-the-hour) | Confirmed | MPS_LOGO | The game hangs in the MicroProse logo if it is started seconds before about half past any hour | `--fix D135` |
| [D136](#d136-shift-can-leave-the-keyboard-stick-stuck) | Confirmed | VGAME | Releasing a keypad arrow while Shift is down leaves the stick held over | `--fix D136` |
| [D137](#d137-the-world-screen-saves-the-old-choices) | Confirmed | START | The world screen saves the roster without the theatre, tension and mission type just chosen | `--fix D137` |
| [D138](#d138-a-joystick-that-stops-answering-kills-start) | Confirmed (staged) | START, END | A joystick that stops answering ends START or END with a divide error | `--fix D138` |
| [D139](#d139-start-and-end-crash-on-monochrome-vga) | Confirmed (staged) | START, END | START and END crash at the first palette change when the VGA BIOS has grey-scale summing on | left alone |
| [D140](#d140-unauthorised-ground-targets-go-unreported) | Confirmed (staged) | END | In a cold war, destroying an unauthorised ground target costs points but the debriefing never mentions it | `--fix D140` |
| [D141](#d141-parked-jets-can-stand-at-the-wrong-height) | Confirmed | VGAME | Computer-flown jets on the ground can stand 128 feet above the runway | `--fix D141` |
| [D142](#d142-closing-the-throttle-stops-a-fuel-leak) | Confirmed (staged) | VGAME | Closing the throttle stops a fuel leak | `--fix D142` |
| [D143](#d143-the-fuel-bar-is-full-when-fuel-is-nearly-gone) | Confirmed (staged) | VGAME | The fuel bar on the waypoint display is full when the jet is nearly out of fuel at low speed | `--fix D143` |
| [D144](#d144-the-bomb-bracket-is-wrong-in-a-steep-bank) | Closed: same fault as Q21 | VGAME | The free-fall bomb bracket jumps to full width when the bank passes 45 degrees | `--fix Q21` |
| [D145](#d145-secondary-target-can-name-the-wrong-thing) | Closed: cannot happen in play | VGAME | The target camera could caption a ground site "Secondary Target" when the secondary target is an aircraft | left alone |
| [D146](#d146-the-supply-message-checks-the-wrong-thing) | Confirmed (staged) | VGAME | "Drop supplies now" looks only at the first weapon station and not at what it holds | `--fix D146` |
| [D147](#d147-a-full-event-log-can-award-the-medal-of-honor) | Confirmed (staged) | VGAME, END | A flight long enough to fill the event log can end with a negative score that earns the Medal of Honor | `--fix D147` |
| [D148](#d148-a-points-medal-hides-the-purple-heart) | Confirmed (staged) | END | A Purple Heart is never announced when the flight also earns a medal for points | `--fix D148` |
| [D149](#d149-capture-does-not-stop-a-promotion-on-mission-99) | Confirmed (staged) | END | A pilot of the top regular rank who is captured on mission 99 is still promoted | left alone |
| [D150](#d150-altq-then-n-garbles-the-debriefing) | Confirmed | END | Pressing Alt+Q and answering N in the debriefing makes later text print over old text | `--fix D150` |
| [D151](#d151-the-last-box-on-the-briefing-map-cannot-be-clicked) | Confirmed (staged) | START | The last target box on the briefing map ignores clicks | `--fix D151` |
| [D152](#d152-an-mt-32-sound-sends-invalid-pitch-bends) | Confirmed | RSOUND | One MT-32 sound sends pitch-bend bytes above the MIDI limit | `--fix D152` |
| [D153](#d153-the-mt-32-landing-music-leaves-notes-stuck) | Confirmed | RSOUND | The MT-32 music after a landing leaves notes sounding | `--fix D153` |
| [D154](#d154-adlib-explosions-always-sound-the-same) | Confirmed (code) | ASOUND | AdLib crash and explosion sounds never vary | `--fix D154` |
| [D155](#d155-the-fourth-missile-has-no-camera-view) | Confirmed (staged) | VGAME | The fourth Maverick in flight gets no missile camera | `--fix D155` |
| [D156](#d156-the-quiz-can-leave-out-the-right-answer) | Confirmed (staged) | START | The aircraft identification quiz can leave out the right answer | `--fix D156` |
| [D157](#d157-a-promotion-hides-the-purple-heart) | Confirmed (staged) | END | A Purple Heart is not announced when the same flight brings a promotion | `--fix D157` |
| [D158](#d158-the-waypoint-clock-runs-past-midnight) | Confirmed (staged) | VGAME | The waypoint display shows times past 24:00 after midnight | `--fix D158` |
| [D159](#d159-a-gun-hit-moves-the-designated-target) | Confirmed (staged) | VGAME | A cannon hit moves the marker of a designated unlisted building to whatever the shell hit | `--fix D159` |
| [D160](#d160-a-missing-file-leaves-the-timer-hooked) | Confirmed (staged) | MPS_LOGO, START | A program that stops because a file is missing leaves the timer interrupt pointing into itself | left alone |
| [D161](#d161-the-logo-hangs-when-the-sound-card-is-missing) | Confirmed (staged) | MPS_LOGO | The logo hangs for ever if the chosen sound card is not found | left alone |
| [D162](#d162-the-parachute-is-drawn-in-the-wrong-place) | Confirmed (staged) | VGAME | A shot-down pilot's parachute vanishes past about 2 km and reappears near every 8 km as if very close | `--fix D162` |
| [D163](#d163-the-two-rockeye-bombs-are-swapped) | Confirmed (staged) | VGAME, START | The two Rockeye bombs have each other's effectiveness ratings, so the plain one is stronger than the laser-guided one | `--fix D163` |
| [D164](#d164-ctrlbreak-is-left-pointing-into-end) | Confirmed | END | Quitting from the debriefing leaves the Ctrl+Break interrupt pointing into memory END has given back | left alone |
| [D165](#d165-the-briefing-and-debriefing-hang-at-midnight) | Confirmed | START, END | The briefing or debriefing hangs if a fade starts in the last fifth of a second before midnight | `--fix D165` |
| [D166](#d166-speech-across-midnight-loses-a-day) | Confirmed (staged) | sound drivers | Speech playing across midnight leaves the DOS date, and the PC's own clock, a day behind | left alone |
| [D167](#d167-missiles-and-other-aircraft-miss-mountains) | Confirmed | VGAME | The mountain check for other aircraft and for missiles has blind spots; in Libya it sees no mountain at all | `--fix D167` |
| [D168](#d168-missiles-that-guide-themselves-need-their-launcher) | Confirmed (staged) | VGAME | A missile that guides itself (heat-seekers, radar AA-10) stops homing beyond 8 km when its launcher loses you | `--fix D168` |
| [D169](#d169-friendly-aircraft-give-you-away) | Confirmed | VGAME | Friendly and neutral aircraft that see you raise the enemy's alarm | `--fix D169`, `--fix D169N` (neutral) |
| [D170](#d170-detection-without-a-signal) | Confirmed | VGAME | With your visibility above 100 you are detected without any radar signal: by aircraft without a radar, by every radar over zero-strength map squares, and past a radar's listed range | `--fix D170` |
| [D171](#d171-awareness-survives-a-landing) | Closed: not a defect (owner, 23 Dec) | VGAME | An aircraft takes off with the awareness left from its last flight | left alone |
| [D172](#d172-a-fighter-can-be-given-a-base-it-cannot-use) | Confirmed (simulated) | START | After 21 tries the mission generator keeps an unsuitable base, and that fighter never takes off | `--fix D172` |
| [D173](#d173-a-carrier-lifts-the-jet-onto-its-deck) | Confirmed (staged) | VGAME | Flying low into a carrier lifts the jet onto its deck; its hull is not solid | `--fix D173` |
| [D174](#d174-a-destroyed-launcher-goes-on-guiding) | Confirmed (staged) | VGAME | A destroyed launcher goes on guiding its radar missile | `--fix D174` |
| [D175](#d175-to-d177-weapon-data-that-differs-from-the-manual) | Data differs from the manual | VGAME | AIM-9W and SA-9 are second-generation heat-seekers in the data, first in the manual | `--fix D175` |
| [D176](#d175-to-d177-weapon-data-that-differs-from-the-manual) | Data differs from the manual | VGAME | The SA-2 turns as well as the Rapier; the manual rates it "very poor" | `--fix D176` |
| [D177](#d175-to-d177-weapon-data-that-differs-from-the-manual) | Data differs from the manual | VGAME, START | The SA-12's ranges and radar quality, the SA-N-4's and SA-N-7's kinds of radar, and two aircraft without the radar the manual gives them | `--fix D177`, `--fix D177R` (the aircraft) |
| [D178](#d178-enemy-cannon-rounds-go-the-wrong-way-up-or-down) | Confirmed | VGAME | Enemy cannon rounds go up when the fighter dives at you, and down when it climbs | `--fix D178` |
| [D179](#d179-held-mt-32-chords-are-never-ended) | Confirmed | RSOUND | A held MT-32 chord followed by another chord is never ended | left alone: only heard in the landing music, where it works like a sustain pedal |
| [D180](#d180-some-infrared-missiles-light-the-radar-lamp) | Confirmed (staged) | VGAME | First-generation infrared missiles light the RAD lamp as well as the IR one | `--fix D180` |
| [D181](#d181-a-target-exactly-north-gets-no-guidance) | Confirmed (staged) | VGAME | A guided weapon whose target lies exactly due north of it flies straight on | `--fix D181` |
| [D182](#d182-the-g-readout-shows-eighths-as-tenths) | Confirmed | VGAME | The G readout's last digit counts eighths: 2.88 G is shown as 2.7 | `--fix D182` |
| [D183](#d183-a-supply-beacon-recolours-the-detection-ring) | Confirmed (staged) | VGAME | Near a supply-drop beacon the detection ring turns green, whatever saw you | `--fix D183` |
| [D184](#d184-the-landing-picture-always-shows-the-takeoff-sky) | Confirmed | END | The landing picture has the sky of the takeoff, however long the flight was | `--fix D184` |
| [D185](#d185-a-radar-that-is-off-for-repairs-is-missing-from-the-briefing) | Confirmed | START | A radar switched off for repairs is not on the briefing map, so its note is never seen | `--fix D185` |
| [D186](#d186-a-damaged-jet-stops-shaking-above-500-feet) | Confirmed | VGAME | The shaking from damage and from the gear fades out above 500 feet, except on the easiest landing setting | `--fix D186` |
| [D187](#d187-ground-targets-raise-the-alarm-on-the-easy-levels-only) | Confirmed | VGAME | Destroying a ground target raises the alarm on Green and Regular, but not on Veteran and Elite | `--fix D187` |
| [D188](#d188-spelling-mistakes-in-the-games-texts) | Confirmed | START, END | Eleven misspelled words and three doubled ones in the briefings, a help line and the debriefing | `--fix D188` |
| [D189](#d189-hangars-are-painted-over-the-jet-in-front-of-them) | Confirmed | VGAME | In the outside views a hangar behind your jet is painted over it (Original only) | left alone |
| [D190](#d190-the-parachutes-cable-shows-with-the-parachute-stowed) | Confirmed | STFLT.3DX | With the gear down a bar hangs behind the jet: the landing parachute's cable, drawn even when the parachute is stowed | `--fix D190` |
| [D191](#d191-the-right-aileron-is-painted-over) | Confirmed | STFLT.3DX | From above your jet shows the left aileron only: the right wing is painted over its own | `--fix D191` |
| [D192](#d192-the-radar-of-a-destroyed-tower-stays-in-the-air) | Confirmed (staged) | VGAME | Libya and Persian Gulf: destroy a control tower and its radar panel goes on turning in the empty air; a destroyed aircraft carrier leaves its bridge and radar behind | `--fix D192` |
| [D193](#d193-some-models-paint-a-far-part-over-a-near-one) | Confirmed | theatre .3DX files | From some directions a control tower or another model is painted with a far part over a near one. Original only | left alone |
| [D194](#d194-wrecks-are-painted-as-if-they-lay-flat) | Confirmed | theatre .WLD files | An aircraft behind a destroyed building or ship is painted over the wreck. Original only | left alone |
| [D195](#d195-a-fuel-leak-lights-the-fire-warning-lamp-instead-of-fuel) | Confirmed (staged) | VGAME | A fuel leak lights the cockpit's FIRE lamp, while the painted FUEL lamp next to it can never light | `--fix D195` |
| [D196](#d196-four-weapon-names-are-misspelled-in-part-of-the-game) | Confirmed | START, VGAME, END | START and END print "AGM-650 Maverick" and VGAME prints "Fireeye"; VGAME also stores "AGM-86A" and "ISC B-1", but never shows them | `--fix D196` |
| [D197](#d197-fourteen-towns-are-misspelled-on-the-maps) | Confirmed | START + .WLD | Fourteen towns are misspelled on the maps, in the orders and in the debriefing, such as Stupsk for Slupsk and Pnom Penh for Phnom Penh | `--fix D197` |
| [D198](#d198-four-theatres-are-paid-with-numbers-from-another-table) | Confirmed | END | The Middle East, Desert Storm, Cuba and Korea have no reward number of their own: their scores are multiplied by numbers for the mission type, so Korea pays less than the Persian Gulf. Vietnam pays no more than easy Libya | `--fix D198` |
| [D199](#d199-a-wreck-has-white-walls-in-the-macintosh-graphics) | Confirmed: Mac only | Macintosh | With Macintosh graphics the standing walls of a destroyed building in Central Europe are bright white; the DOS game draws them black | `--fix D199` |
| [D200](#d200-due-west-is-read-as-due-east) | Confirmed in play | VGAME | Turning through exactly due west, the jet sometimes shows and flies due east for one step, and now and then it stays turned round | `--fix D200` |
| [D201](#d201-key-west-is-missing-from-the-moving-map) | Confirmed | VGAME | On the moving map the land of Key West has the colour of the sea; only its two grey towns and the shallow water round it show | `--fix D201` |
| [D202](#d202-a-mig-29-hunting-you-rolls-over-and-over) | Confirmed in play | VGAME | A MiG-29 that searches for you where you were last seen, or at a decoy, rolls over and over, always to the right | `--fix D202` |
| [D203](#d203-aircraft-turn-right-for-a-goal-on-their-left) | Confirmed in play | VGAME | Any other aircraft whose goal lies more than 45 degrees to its left turns right instead, up to 300 degrees round | `--fix D203` |
| [D204](#d204-radar-dishes-turn-by-the-picture-not-by-time) | Confirmed | VGAME | A radar dish turns by a fixed step for every picture, so it spins faster on a faster machine, and faster still with the map or the target camera on | `--fix D204` |
| [D205](#d205-straight-up-or-down-the-jet-can-turn-to-another-direction) | Confirmed in play | VGAME | Within about a degree of straight up or straight down, the jet's direction can change by 10 to 180 degrees | `--fix D205` |
| [D206](#d206-a-shot-down-aircraft-falls-by-the-picture-not-by-time) | Confirmed | VGAME | The wreck of an aircraft you shot down falls by a fixed step for every picture, so faster on a faster machine | `--fix D206` |
| [D207](#d207-withdrawn-the-autopilot-does-not-rock-the-wings) | Withdrawn: my mistake | VGAME | "On a slow machine the autopilot rocks the wings": the autopilot was off in the flight I read it from | left alone |
| [D208](#d208-smoke-explosions-and-flames-run-by-the-picture) | Confirmed | VGAME | Smoke, explosions, flames in the target camera and the pulse of the seeker's marks run by the picture, so nearly twice as fast at 15 pictures a second as on a 486DX-33 | `--fix D208` |
| [D209](#d209-what-blinks-blinks-by-the-picture) | Confirmed | VGAME | Warning lamps, blinking marks and the missile warning's beeps go by the picture: 15 changes a second here, 8 on a 486DX-33 | `--fix D209` |
| [D210](#d210-gear-bay-doors-ejection-and-short-waits-count-pictures) | Confirmed | VGAME | The landing gear, the bay doors, the ejection seat, the camera's shutter and the pause between two releases take a number of pictures, not a time | `--fix D210` |
| [D211](#d211-the-cannons-fire-by-the-picture) | Confirmed | VGAME | Your cannon and the enemy's fire by the picture, so faster on a faster machine; and above eight pictures a second your rounds vanish early, at 15 half way | `--fix D211` |
| [D212](#d212-take-offs-and-resting-radars-go-by-the-picture) | Confirmed | VGAME | How often aircraft take off from the field near you, how long radars rest, and how fast an aircraft raises its nose at take-off count pictures | `--fix D212` |
| [D213](#d213-your-own-missiles-gain-speed-by-the-picture) | Confirmed | VGAME | Your own missiles gain a unit of speed in every second picture, so they are at full speed sooner on a faster machine | `--fix D213` |
| [D214](#d214-turbulence-shakes-the-jet-by-the-picture) | Confirmed | VGAME | Turbulence, the lowered gear and damage push the jet anew in every picture, so it shakes faster on a faster machine | `--fix D214` |
| [D215](#d215-the-rings-of-a-detection-and-the-beacon-grow-by-the-picture) | Confirmed | VGAME | The ring round something just detected and the beacon's ring grow by a pixel a picture, so to 15 pixels here and to 8 on a 486DX-33 | `--fix D215` |
| [D216](#d216-the-engine-follows-the-throttle-by-the-picture) | Confirmed | VGAME | The engine reaches full thrust in 5.3 seconds here and in 7.2 on a 486DX-33 | `--fix D216` |
| [D217](#d217-other-aircraft-gain-speed-by-a-cut-number) | Confirmed | VGAME | Other aircraft gain 30 units of speed a second here instead of 40 | `--fix D217` |
| [D218](#d218-missiles-and-bombs-lose-what-is-cut-from-each-step) | Confirmed | VGAME | A missile or bomb loses part of every step to rounding: at 15 pictures a second a missile of 900 knots is a fifth slower than on a 486DX-33 and one of 500 knots more than a third, and they fly beside their heading | `--fix D218` |
| [D219](#d219-what-has-no-close-form-is-never-on-the-map) | Confirmed | VGAME | The moving map never shows the 2 km pieces of river in Cuba, Korea and Vietnam, and leaves the towns of the desert theatres out at zooms 4 and 5 | `--fix D219` |
| [D220](#d220-dark-strips-between-the-pieces-of-the-map) | Confirmed | VGAME | At the two closest zooms the moving map has thin dark strips where its largest pieces meet, also across open sea (Original only) | left alone |
| [D221](#d221-the-wide-zooms-of-the-map-lack-islands-and-shallow-water) | Confirmed | VGAME | At its wide zooms the moving map lacks the smaller land and water: Key West with its shallows, coastal shallows everywhere, North Cape's narrow water | `--fix D221` |
| [D222](#d222-ground-stored-a-little-high-is-not-on-the-map) | Confirmed | VGAME | The moving map leaves out 125 patches of ground in Vietnam and the decks of the aircraft carriers, which are stored slightly above the ground | `--fix D222` |
| [D223](#d223-a-river-in-cuba-breaks-off) | Confirmed | CU.3DT | In nine places a river in Cuba breaks off for two kilometres, in the distance from the cockpit and on the map | `--fix D223` |
| [D224](#d224-what-reaches-in-from-the-next-square-vanishes-from-the-map) | Confirmed | VGAME | On the moving map shallow water, lakes and coasts that reach over the border of their own square vanish as soon as the picture lies wholly beside that square | `--fix D224` |
| [D225](#d225-five-mountains-in-cuba-shrink-as-you-come-near) | Confirmed | CU.3DG | Five mountains in Cuba are twice as large from beyond 4 km as from nearer | open: ask the owner |
| [D226](#d226-shallow-water-turns-grey-from-some-directions) | Confirmed | VGAME | Out of the window, six patches of shallow water in Cuba are grey from some directions and blue from others | left alone in Original, corrected in Remastered |
| [D227](#d227-rivers-are-drawn-twice) | Confirmed | scenery of seven theatres | Beside the bends of a river runs a second, straight one: the coarse stand-in for afar stays visible near the real river | `--fix D227` |
| [SA-14](#sa-14-infantry-missiles-never-fire) | Confirmed (staged) | VGAME | Enemy troops never fire their SA-14 missiles at you: nothing calls the finished routine | `--fix SA14` |
| [Q7](#q7-zoomed-view-distance-uses-the-view-limit) | Confirmed (staged) | VGAME | Zoomed views use the frustum limit instead of object distance for detail and far clipping | `--fix Q7` |
| [Q11](#q11-retired-far-model-positions-wrap-into-the-nearby-scene) | Retired (1 Nov 2026) | VGAME | Model range checks keep the low word of 32-bit offsets. Our fix used a wrong constant and hid every other aircraft and missile. Only the parachute shows the fault, and D162 will repair that | left alone |
| [Q12](#q12-the-cannons-ground-test-reads-a-stale-stack-word) | Confirmed (staged) | VGAME | The cannon's ground test is called with no argument and reads a stale stack word instead of the unit hit | `--fix Q12` |
| [Q12b](#q12b-projectile-map-marker-size-comes-from-saved-si) | Confirmed | VGAME | Projectile map marker size comes from saved SI instead of a fourth argument | `--fix Q12b` |
| [Q14](#q14-an-overdue-objective-never-shows-time-expired) | Confirmed (staged) | VGAME | An overdue objective's "Time expired" is copied to a buffer that was already copied into the displayed line | `--fix Q14` |
| [Q15](#q15-adlib-noise-take-over-reads-the-wrong-generators-count) | Confirmed (staged) | ASOUND.117 | AdLib noise take-over on generator B reads generator A's count | `--fix Q15` |
| [Q16](#q16-mt-32-volume-and-pan-modulation-overrun-the-data-range) | Confirmed | RSOUND.117 | MT-32 volume and pan modulation run past 7Fh into status bytes | `--fix Q16` |
| [Q17](#q17-pitch-ladder-labels-read-outside-their-table) | Confirmed | VGAME | Pitch-ladder label index runs outside its table past 90 degrees | `--fix Q17` |
| [Q18](#q18-the-campaign-date-runs-past-december) | Confirmed (staged) | START | The campaign date loop reads past its month table, printing January 32 and later | `--fix Q18` |
| [Q19](#q19-the-enemy-troops-overlay-loses-its-place) | Confirmed (staged) | START | The Enemy Troops overlay stores pixel coordinates into its own loop counters | `--fix Q19` |
| [Q20](#q20-a-click-can-leave-the-briefing-popup-on-the-map) | Confirmed (staged) | START | A briefing-map click can leave its popup stuck on the map | `--fix Q20` |
| [D101](#d101-transfer-tick-erase-reads-an-unwritten-slot) | Confirmed | START | Transfer tick erase reads an unwritten stack slot; staged slot 11 changes visible pixels | `--fix D101` |
| [Q13a](#q13a-a-sensorless-unit-reports-a-stale-range) | Confirmed (staged) | VGAME | A unit with no sensor leaves the detection routine's range and bearing unwritten | `--fix Q13a` |
| [Q21](#q21-the-steering-brackets-width-comes-from-stale-stack) | Confirmed (staged) | VGAME | The steering bracket's half-width is computed from stale stack when banked 45 degrees or more with weapon 1Eh | `--fix Q21` (corrected 23 Dec 2026) |
| [Q22](#q22-the-armoury-shortage-counts-a-repeated-draw) | Confirmed (staged) | START | The armoury shortage does not check the refused entry's own flag, so a repeated draw counts without refusing anything new | `--fix Q22` |
| [Q4](#q4-joystick-scaling-divides-by-an-unchecked-span) | Confirmed (staged) | VGAME | Hardening: joystick axis scaling divides by a calibrated span with no zero test | `--fix Q4` |
| [Q13b](#q13b-the-written-orders-test-the-wrong-bases-record) | Confirmed (staged) | START | Hardening: the written orders test the departure base's record before naming the landing base | `--fix Q13b` |
| [D18](#d18-an-unnamed-airbase-prints-null) | Confirmed (staged) | START | Hardening: an unnamed airbase passes NULL to `sprintf %s` and prints "(null)" | `--fix D18` |
| [Q23](#q23-the-roster-fix-up-masks-one-record-ten-times) | Confirmed (staged) | START | Hardening: the roster fix-up masks record 0's realism word ten times instead of each record's once | `--fix Q23` |
| [TERRAIN](#the-terrain-masking-option) | Option | VGAME | No mountain ever blocks a view in the original; a setting of its own changes that | `--fix TERRAIN` (its own setting, Terrain masking) |
| [QUIZ](#the-copy-protection-quiz-option) | Option | START | The aircraft identification quiz (copy protection), which the GOG and Steam copies skip | `--fix QUIZ` (off unless you name it) |
| [quirks](#code-quirks-with-no-effect) | Confirmed | several | Wrong code with no observable effect, and rows that were never the original's (below) | none |
| [R1](#r1-open-questions-from-this-project) | Recomp | - | Open questions from this project (below) | open |

## The confirmed and reported defects

### D1. The frame-rate controller does not keep world time at real time

- **What happens.** The flight model, AI and weapon guidance step once per
  drawn frame, with per-second rates divided by S = `[0x368E]`, the
  controller's frame-rate estimate. S is clamped to [4 - time_scale, 15] and
  can differ from the actual frame rate, so world time depends on machine
  speed, and no tested speed keeps the mission clock at real time. The
  reported swing of S between 15 and 3 above about 16-18 fps came from a
  Reimp model that left out the original's frame wait (Reimp
  `src/core/compose.h:166`); 199 flights at 3-40 MIPS and on the 386
  profile did not reproduce it.
- **Where.** VGAME `0x441D` (the controller, tail of `0x3ADA`); clamp at
  `0x0D441`; the unsigned divide at `0x4435`; floor at `0x4451`; `imul
  ax,[0x368E],0x3C0` at `0x446C`; S initialised at `0x3B79`. A latent divide
  by S=0 at `0x4435` is never reached because `0x0D441` raises the floor
  first.
- **The frame wait.** `[0x43E8]` is the original's frame wait, not only an
  overrun correction. At `0x0409` the frame set-up calls `0x04C7`, which
  waits until the tick byte `[0x264A]` has advanced by `[0x43E8]` ticks.
  `0x0D441` sets `[0x43E8]` = clamp((9 + trunc(-120/S)) >> 1, 1, 4) when the
  measured S is above 15, and 0 otherwise, so the frame period is at least
  N ticks: N = 1 for S 16-23, 2 for 24-35, 3 for 40 and up. S itself is
  clamped to 15 at `0x0D479`. The game tick is 66.75-70.09 Hz, not 60, so
  the wait's own cap is not 15 fps.
- **AI and weapons.** Ground launch routine `0x5046` runs every frame; its
  visibility guard at `0x5050`-`0x5059` skips only the cockpit bar repaint
  (branching to the site loop at `0x50CA`). Aircraft AI also runs every
  frame, but its firing decisions at `0x6275`-`0x629D` are staggered: each
  aircraft is checked once per `16*S` frames, at a phase derived from its
  index. Awareness changes per firing check. `detect_evaluate` (`0x5582`)
  has no direct S input: it uses range, terrain, difficulty, heading aspect,
  airspeed, altitude and realism. `[0xB080]` is the active-air-unit budget
  compared against difficulty `[0x3686]`, not theatre tension (`[0x3688]`).
  Incoming missiles have their own S defects: D1TTL, D1SLOT, D1PROX and
  [D1ACCEL](#d1accel-incoming-missile-acceleration-depends-on-s).
- **In this recompilation.** The original controller and frame wait both
  run. `f117run` and the recorded routes run at 9 million instructions a
  second (GOG DOSBox's `cycles=9000`); the app `f117a` runs at 60 million;
  `--ips` changes either.
- **Measured.** On `boot_to_flight` (the parked jet), GOG's 9 MIPS settles
  at S 9 and draws 11.6 frames a second, so the mission clock runs 1.29
  times real time. From 16 MIPS up S sits at its clamp of 15 and the frame
  rate near 16.7, so the clock runs about 1.11 times real time, about 13%
  behind GOG's; at 14 MIPS the parked jet's clock is within 1% of GOG's.
  Most airborne scenes already draw about 16.7 fps at 9 MIPS. An isolated
  15 fps cap settles at S 12 with a clock of about 1.25: a cap alone does
  not correct it. Figures and methods:
  [speed-sweep.md](speed-sweep.md).
- **Later versions.** Both later ports kept S and changed only its range:
  the 1993 Amiga port computes S = 64 / ticks per frame, clamped to 3-10,
  with a 6-tick frame floor; the 1994 Macintosh port ported `0x0D441`
  formula for formula and raised the cap from 15 to 60. Neither moved the
  game off frame counting, and each chose a cap to suit its machines, which
  supports reading DOS's cap of 15 as tuned to 1991 PCs rather than chosen as
  a gameplay constant ([other-versions.md](other-versions.md)).
- **Fix available: `--fix D1`,** a frame limiter. An override at VGAME
  `0x441D`, which every frame passes once, holds a frame that arrives before
  its slot (time passes and interrupts are serviced, as in a HLT loop), so
  no machine draws faster than the parked jet does at GOG's speed (11.6
  frames a second). The controller is untouched and keeps measuring, so S
  settles at 9 as GOG's does on the parked jet. At 9 MIPS and below the fix
  never waits and the run is the original's, hash for hash. It holds the
  parked-jet pacing, not GOG's pacing in every scene, and does not make the
  world run at real time: above 9 MIPS fixed flights hold S 9 with a mission
  clock of 1.2882
  ([90-flight sweep](speed-sweep.md#d1-follow-up-9-october-2026)). Pinning S
  instead, without pacing, ran the mission clock three times too fast at 40
  MIPS. In normal play the limiter stands aside for
  [D1REAL](#d1real-real-time-simulation-cadence)'s fifteen steps.
  `tools/d1_check.py` flies both machines at 40 MIPS and requires the fixed
  one to match GOG's settled S, its mission clock to within 2 and its frames
  a second to within 0.2; the gate plays route `d1_fast_machine` (the same
  flight with the fix) under both engines.
- **Detail.** Reimp catalogue:330-449; Reimp `docs/re/01-timing-architecture.md`.

### D1REAL. Real-time simulation cadence

- **What it does.** Replaces the original adaptive cadence on purpose: the
  simulation divisor S is pinned and frames are admitted at a fixed rate per
  machine second. The original `0x0D441` code still derives every dependent
  rate. The frame counter at `0x4359` waits at event boundaries, so timer
  interrupts continue normally. Fractional time is kept, overruns catch up
  without losing time, and entering the original pause (`0x3A4E`) or quit
  dialog (`0x2071`) clears the deadline. State belongs to each machine and
  resets at program changes. The rate is recorded in input logs; a log
  without it means eight. The app enables D1REAL for normal play; the
  headless runner and the machine API need `--fix D1REAL`.
- **Fifteen steps (the app's default, `--sim-hz 15`).** S 15 with 15
  updates a second, 30 during 2x time compression, with phase-correct
  transitions: the remaining deadline or overdue work is rescaled when
  compression changes. The 60-MIPS app default passes the
  [broader timing and mission checks](speed-sweep.md#fifteen-step-play-mode-validation): 960
  airborne windows, including 35 min 40 s actually compressed, paired
  clock/transition cases and a successful landing. At 40 MIPS an undamaged
  compressed flight cannot keep up, and 20 MIPS could not sustain the
  prototype's compressed rate. Fifteen is a tested project cadence within the
  original S limit, not a recovered developer target.
- **Eight steps (legacy, `--sim-hz 8`; the headless runner's default).** S 8
  and eight frames a machine second; under 2x compression S becomes 4 at the
  same frame cadence. It
  keeps its original limiter behaviour for replay compatibility. Eight was
  chosen for this project, below the slowest 9 MIPS cohort's average orbit
  frame rate (8.663 fps); it is not a recovered developer target, and a CPU
  unable to run eight simulation frames a second still falls behind.
  `--present interp` shows interpolated frames at the host refresh rate (at
  8 Hz that adds about 125 ms of picture delay); interpolated or rerun
  presentation needs no timing change to run at 60 Hz. An independent
  original-game 86Box check also finds a clock mismatch, but does not establish
  intent; see [the reference measurement](speed-sweep.md#original-game-clock-on-86box-17-october-2026).
- **Checks (eight steps).** `tools/d1real_check.py` passes at 9, 20 and 40
  MIPS in both engines, every case hash matching within each speed: normal
  flight gives 240 frames and 30 mission seconds in 30 seconds; 2x
  compression 80 frames and 20 mission seconds in 10; restored rate 80/10;
  pause 0/0 over 3 seconds, then resume 24/3; quit-dialog waiting and
  cancellation also 0/0 and 24/3. A separate pacer test covers fractional
  time, event-boundary waits, lossless catch-up, program and speed changes
  and the dialog reset. The same seven normal-input cases also passed at 20
  MIPS with the fifteen D-series fixes (the D1 family, D2-D6, D8, D11, D12,
  D34) enabled together, with identical case hashes in both engines:
  `D:/f117-gate/default-fixes-20261017/all-fixes-clock/verdict.json`.
- **Natural flights.** With all five D1-family options, a 24-flight cohort
  holds S 8 and an in-flight mission clock of 1.000 at 9 and 20 MIPS. With
  VGAME's own seed and the pilot's input phase aligned, all 12 mission pairs
  have identical launch counts and 11 also match bursts, damage and orbit
  time: no high-speed enemy weakness. Whole-flight cross-CPU determinism is
  still limited by the original's input polling.
  [Measurements and reproduction](speed-sweep.md#optional-real-time-cadence-10-oct-controlled-airborne-checks-complete).

### D1TTL. Long-lived SA-5 missiles cannot cause proximity damage

- **What happens.** A ground SA-5 (weapon type 2, range 150) starts with
  `150*S*16` frames of life: 31,200 at S=13, 33,600 at S=14 and 36,000 at
  S=15. Its slot stays active while this word is nonzero, but the hit guard
  compares it with `4*S` as a signed word, so at S=15 it cannot
  proximity-hit until 3,233 frames have passed, about 194 seconds at the
  measured frame rate. The Reimp's `frame_weapons.c` has the same guard; its
  starting S of 5 avoids the boundary.
- **Where.** VGAME `0x708D` tests active life against zero; `0x6F15`
  compares life with `4*S`; signed `JLE` at `0x6F19` skips damage.
- **Later versions.** Mac 2.1.0 and 2.3.2 keep the signed `4*S` guard and store
  `range*16*S` in a 16-bit word with S up to 60, so the SA-5 case spans S
  14-27 and wraps above, in the Realistic speed setting
  ([other-versions.md](other-versions.md)).
- **Fix available: `--fix D1TTL`.** Uses an unsigned comparison for valid
  shipped lifetimes (up to 36,000) and keeps the original signed branch above
  that, so seeker-abandoned FFFF missiles (see D1SLOT) stay harmless. It is
  not slot reclamation: a sufficiently old abandoned counter could decay into
  the admitted range; D1SLOT prevents that underflow. Motion, guidance,
  clocks and the suppression during the final `4*S` frames are kept. It adds
  no frame limiter.
- **Check.** `tools/d1ttl_check.py` stages a nearby missile after a normal
  boot at 20 MIPS and tests positive-lifetime controls, the final `4*S`
  window, lifetimes across 32768 and the abandoned-slot sentinel under both
  engines. It is a hit-boundary regression, not a natural combat flight.

### D1SLOT. Cancelled incoming missiles keep their launcher's slot occupied

- **What happens.** Seeker `0x72A5` clears an incoming missile's lifetime
  when the target is well behind its nose, but the common movement path
  still decrements it at `0x6CA6`: zero becomes FFFF. Ground launch `0x54B4`
  and aircraft launch `0x65C3` need their `(unit_index & 7)` slot at zero
  life, so the abandoned missile can block that launcher. This happens at
  low S too, and remains in the Reimp.
- **Later versions.** Mac 2.3.2 has it too: the seeker zeroes the lifetime,
  no path skips the movement routine's unconditional decrement, and both
  launchers wait for a lifetime of zero ([other-versions.md](other-versions.md)).
- **Fix available: `--fix D1SLOT`.** Keeps a cancelled incoming lifetime at
  zero when the countdown reaches it, with DEC's flags and instruction count;
  positive lifetimes and player-weapon slots run the original DEC. It
  prevents new underflows; it does not reclaim slots already abandoned
  before it was switched on.
- **Check.** `tools/d1slot_check.py` stages S=8 and 15, zero, one and
  positive signed and unsigned lifetime controls, incoming slots 0 and 7 and
  player slot 8: all 15 cases agree across engines, the 11 control hashes are
  unchanged, and cancellation leaves zero with the fix and FFFF without it.
  In 24 matched missions per arm it adds 2.17 (20 MIPS) and 2.38 (9 MIPS)
  bursts per flight, and fixed traces show no abandoned slots. Combat still
  depends on S without the other options; see [speed-sweep.md](speed-sweep.md).

### D1PROX. Incoming proximity distance shrinks with S

- **Where.** VGAME `0x6EF5` divides `speed<<3` by S, then `0x6EF9`/`0x6EFB`
  admit a hit when that unsigned reach exceeds the slant distance. This
  allowance for movement between frames also acts as the hit radius, so a
  near miss that damages the aircraft at low S can miss at high S.
- **Later versions.** Mac 2.1.0 and 2.3.2 keep `(speed << 3) / S` as the hit test
  while raising S's cap from 15 to 60, so its radius at the cap is a quarter
  of DOS's: the radius was never tied to a design value, which supports
  treating this as a defect ([other-versions.md](other-versions.md)).
- **Switchable balance change: `--fix D1PROX` (on for normal play).** A continuous swept octagonal
  slant band (overrides at `0x6C50` and `0x6EFB`), calibrated to terminal
  weapon speed x 8/9. The S=9 reference is an explicit balance choice taken
  from the parked-aircraft GOG-speed baseline, not a recovered warhead radius
  or evidence of the developers' preferred hardware or lethality; no numeric
  radius has been recovered from the inspected code or manual. Relative
  movement includes the player's previous and current positions while the same live missile persists across
  consecutive frames; fresh launches and program changes reset it. Guidance,
  movement, frame pacing, player weapons and the lifetime and damage guards
  keep their original code. A floor at the S=9 reach was rejected: it still
  admitted a wider band below S 9 and could miss between samples.
- **Check.** `tests/test_weapon_sweep.c` compares 20,000 paths against
  independent half-space clipping and checks strict boundaries, reversal,
  subdivision and wrapped deltas. `tools/d1physics_check.py` flies complete
  frozen-speed, frozen-heading passes at S 4, 8, 9 and 15: all 21 staged
  cases pass in both engines, including slot 7 and an S change in flight,
  with the S9 and player control hashes unchanged. The older five-case
  `tools/d1prox_check.py` also passes. Cohort figures:
  [speed-sweep.md](speed-sweep.md#independent-combat-investigation-10-october-2026).

### D1ACCEL. Incoming missile acceleration depends on S

- **Where.** Ground missiles start at speed 1 (`0x54ED`), air missiles at
  terminal speed (`0x662A`). `0x7209`-`0x722B` adds one speed unit on odd
  frames (`0x7221` tests frame parity, `0x722B` increments) without dividing
  by S, so a normal SA-5 reaches speed 9 after two simulated seconds at S 8
  and 16 at S 15. Both engines reproduce this. It favours high S, so it does
  not by itself explain weaker high-speed combat.
  [Probe](speed-sweep.md#cancelled-slot-repair-and-remaining-distance-defect-10-oct).
- **Later versions.** Mac 2.1.0 and 2.3.2 keep the odd-frame increment without
  dividing by S ([other-versions.md](other-versions.md)).
- **Optional timing repair: `--fix D1ACCEL`.** Integrates 9/2 speed units
  per simulated second, the original S=9 rate, with exact integer fractions
  for every allowed S; the starting parity keeps the S=9 increment pattern.
  State is per machine and resets on a new program, launch or frame gap.
  Terminal speed is kept; player weapons use their original path.
- **Check.** `tools/d1physics_check.py` (above) measures equal simulated
  time; all 21 cases agree in both engines with unchanged control hashes.
  Natural combat with all five D1 options:
  [speed-sweep.md](speed-sweep.md#optional-real-time-cadence-10-oct-controlled-airborne-checks-complete).

### D2. AdLib digitised speech can hang the game

- **What happens.** ASOUND's speech entry `0x2552` (AdLib arm) calls
  `0x1DBA`, which silences six voices and spins with no timeout until their
  state bytes read zero; only the sequencer, on the timer interrupt, clears
  them. `0x2577` then programs channel 0 (`0x25BB`) and PIT counter 2 (mode
  2, divisor 150, 7955 Hz) and disables interrupts, and `0x2661` writes the
  OPL carrier level once per sample; `0x2593` keys off and restores the
  interrupt mask. The busy-waits can race and freeze the game.
- **Where.** ASOUND.117 `0x2552`, `0x1DBA`, `0x2577`, `0x2661`, `0x2593`; the
  Sound Blaster arms' IRQ flag `[0x190D]`. The samples are SPEECH.117 (8-bit,
  8 kHz).
- **In this recompilation.** Reproduced, including the pause the busy-wait
  causes. The speech plays as the card played it: one OPL write per sample,
  rendered at the sample its emulated time falls on.
- **Fix available: `--fix D2`.** A non-blocking speech path (the Reimp's
  approach), an override at ASOUND `0x2552` for the AdLib arm only
  (`[17F2]` = 0). It queues the driver's own OPL writes on the machine's
  schedule and returns at once: the channel-0 setup, `0x2649`'s counter-0
  wait, one level write to 43h per sample at the PIT counter-2 rate, and the
  channel-0 key-off. Nothing masks the timer or spins, so the game and the
  music keep running while the word plays. The music's own channel-0 writes
  are held off meanwhile, and the channel is then restored from the
  driver's register shadow (DS:1A06); channel 1's key-off is left out
  because the music is still playing. On the strike route the 6,464
  scheduled writes to 43h equal the original's, value for value, at the same
  per-sample interval, under both engines.
- **Detail.** Reimp catalogue:452-503; Reimp `docs/re/10-sound.md`.

### D3. Keypad keys on the sound-driver screen quit to DOS

- **What happens.** GOG support reported SETUP crashing on the sound
  selection screen when DOSBox does not detect keypad keys. The cause: SETUP
  reads the answer through MISC.EXE's `mov ah,1; int 21h; retf` (DOS read
  with echo), which leaves AH 1, and keeps the whole word
  (`0x00422`-`0x00427`). At `0x0042D` a word of 100h calls `exit(0)`
  (`0x00434`-`0x00437`): it is the 0 that DOS returns first for an extended
  key. With NumLock off a keypad digit is an extended key (keypad 1 is End,
  4F00h), so SETUP ends and F117.COM returns to DOS; a main-row 1 reads as
  0131h and selects the driver. DOSBox may also report keypad keys without
  NumLock, which is the GOG report.
- **In this recompilation.** Keypad keys reach SETUP as they would on a PC
  (set-1 scancodes, a real BIOS translation, and DOS's console holding an
  extended key's scan code for the next read): keypad 1 with NumLock off
  quits 355 instructions after the key; with NumLock on it selects the
  driver as main-row 1 does.
- **Fix available: `--fix D3`.** At `0x0042D`, a word of 100h whose held scan
  code is a keypad digit's (47h-52h) is replaced by the word the main-row
  digit reads as, and the original compare runs on it; the scan code is
  consumed. Keypad 1 then finishes SETUP at the same clock and with the same
  exit code (36) as main-row 1, on both engines; any other extended key still
  quits.
- **Detail.** Reimp catalogue:507-520.

### D4. Secret-airstrip missions are disabled outside the Gulf

- **What happens.** Three independent blocks:
  1. START's mission table entries 0-3 (codes 0x2F landing, 0x3A supply)
     carry theatre mask `0x002`, Persian Gulf only.
  2. The airstrip object's class byte is 0 in LB.WLD (0x154), ME.WLD (0x151)
     and NC.WLD (0x149); PG.WLD (0x150) has 1.
  3. North Cape's airstrip flag byte is `08`, not `09`, so the landing-credit
     bit is missing (`nc.wld` offsets 0x1F1/0x201).
  The rule that landing missions need an opponent above Green is design, not
  a defect.
- **Where.** START DS:`11DA` (82 entries of 12 bytes); the `.WLD` object-class
  table; NC.WLD flags.
- **Fix available: `--fix D4`,** as the Reimp decided: Libya, the Gulf,
  North Cape and the Middle East (debugcom's fan patch, packaged by damsonn,
  is the same 8-byte change). The world half corrects five bytes as DOS reads
  the files (class byte LB.WLD `0x53A`, ME.WLD `0x597`, NC.WLD `0x607` 0 to
  1; NC.WLD `0x1F1` and `0x201` 08 to 09), each pinned by file name, size and
  the shipped byte. The table half is an override at START's entry
  `0000:8EDC`: START is LZEXE-packed, so its four masks (DGROUP `0A95:11DA`,
  first word of entries 0-3) become 0027h in memory once it has unpacked, and
  the original instruction then runs. Measured: with the fix, Libya's
  generator offers a supply drop at airstrip target 26 (start clock
  700000036000000, normal input), which the shipped mask cannot; VGAME loads
  North Cape's airstrips with flags 09 instead of 08.
- **Flown outside the Gulf (24 Dec).** Whole missions from the menus with every fix on, by a robot pilot; all three theatres offer them. Libya (strip 26, Regular): landed on the strip and stopped, the
  mission credited at once, the supplies gone from the bay, and airborne again; shot down on the way home. North Cape (strip 30): the same up to the credit, with damage to the jet switched off by
  the game's own training switch, because the robot does not get there alive otherwise. The Middle East (strip 21) likewise. A hidden strip reaches 40 units (0.6 km) either side of its
  middle, half of a normal runway (`40F5`), so touch down near its southern end. **Whole missions finished:** the Middle East twice and Libya once, with
  damage off as above: strip, delivery, take-off, 9 to 18 minutes home, landing on the home runway, recorded by the game as a safe return (flight block result 0, status 3).
- **Detail.** Reimp catalogue:524-622; Reimp `docs/re/04-mission-generator.md`.

### D5. Supply drops never award credit

- **What happens.** The impact gate admits only weapon types 1E, 1D and 1C.
  A supply drop (type `0x26`) jumps past it, so the credit path at `0x6E4C`
  is dead code. The sibling test at `0x077F2` does list `0x26`. The 473.04
  patch note claims a fix; the 473.04 VGAME still has the defect.
- **Where.** VGAME gate `0x06D1C`, `cmp [bx+0x3C4A],0x26` at `0x6D35`, credit
  `0x6E4C`, skip `0x6EBB`, sibling `0x077F2`, saved type read at `0x70A0`.
- **Reproduced with normal input.** Route `cargo` drops the loaded supply
  crate in a generated type-3 Persian Gulf mission: player slot 11, class
  26h/weapon 18, impact at (10500,3951), height -5, octagonal distance 113
  from target 24 (below 256), mission time 588 before deadline 1094; no
  primary flag or event follows. `cargo_check.py` requires an actual impact,
  not consumed stores or expiry. The closed-loop pilot `tools/cargo_pilot.py`
  (gate route `cargo_pilot`) gives one timely impact in the delivery area
  and no credit in this machine, on DOSBox-X (`tools/dosbox_cargo_pilot.py`)
  and on 86Box (`tools/b86_cargo_pilot.py`). GOG DOSBox generates the same
  mission (seed set 275 ms early to offset its autoexec), but open-loop
  replay diverges there in flight.
- **Fix available: `--fix D5`.** Adds `0x26` to the gate (the Reimp's
  proposal): an override on the gate's fall-through `jmp` at VGAME
  `0000:6D2E` continues type 26h to `0x6D31`, as the three admitted types do;
  every other type still jumps to `0x6EBB`, and the original's own test at
  `0x6D35` then takes the credit path. Replaying the unchanged `cargo.input`
  with the fix (route `cargo_d5_fixed`), the impact earns primary flag 4000h
  and one 8Bh event under both engines; with it off the run is the
  original's.
- **Approach trap (not a defect fixed here).** The shipped code at
  `6C23`-`6C4C` applies the owner pitch floor (slot field +22, zero for the
  crate) to any weapon at height 1, so a crate whose height lands on exactly
  1 gets pitch 0, stays there and expires without reaching the impact
  handler. A near-level release falls 2-3 units a frame on a 9 MIPS PC and
  one unit a frame on 86Box's 386DX/33 (S 4), where it traps almost always.
  `cargo_pilot.py` therefore releases in a steep dive (aircraft pitch -1200
  or lower, 150 or more above the ground, 60-300 map units short of the
  target), which falls several units a frame on every machine.
- **Detail.** Reimp catalogue:626-675.
- **Earlier releases compared (22 Dec).** The credit code is the same in all four, 473.01 to 473.04. 473.04 only added a local variable that nothing uses ([other-versions.md](other-versions.md#dos-releases-47301-to-47304)).

### D6. "Stealth mountains"

**Effect.** DOS 2.0 (473.04) VGAME `5582` uses the player's sector, indexed by
`(x >> 11) + 16 * (y >> 11)`. At `55EB` it loads the byte at DS:B1A0 plus that
index and masks it with 0Ch. The resulting **exposure** (0, 4, 8 or 12) multiplies
the range and sensor terms. Zero makes this routine return zero from every bearing
and at every altitude. Bits 0–1 are a separate shading field. No terrain sight line
is traced here. The grid is static even when the aircraft climbs above a ridge.

**What the maps show.** Height zero in a placement is the base of the model.
The earlier claim that the twenty sectors were flat ignored both model geometry and
the level-4 layout. Seventeen have mountain placements. Coordinates below are
zero-based .WLD (column, row) from the northwest. Tile numbers are decimal.

| Theatre | Zero-exposure sectors | Tallest scenery by placement origin |
|---|---|---|
| Central Europe | (3,11), (4,11), (5,11), (5,12), (11,12), (12,12), (14,12), (15,12), (6,13), (14,13) | Local tiles 3/4 have a 200-unit windmill (141h). Level 4 adds mountain meshes reaching 9,216 or 12,288. |
| Central Europe | (9,10), (8,10) | Tile 0 has a level-4 mountain (159h, 9,216). Tile 6 has headquarters (11Dh, 768). |
| North Cape | (2,4), (4,4), (1,5), (0,6), (0,7), (10,7) | Five tile 14 mountains (103h, 1,536 locally) and one tile 18 mountain (104h, 1,024 locally). All six have level-4 mountains reaching 6,144. |
| North Cape | (14,7) | Tile 0, no raised scenery found. |
| Central America | (4,5) | Tile 2, headquarters (11Dh, 256), no level-4 mountain. |

Run `python tools/d6_terrain.py --data DIR --out sectors.csv` for all 2,304 cells.
START `54BB` reads the 256 bytes before the name table (including its empty first
name in the table). Scene north increases as the world row decreases. The audit
expands the 4-by-4 child layouts and assigns level-4 objects by origin, excluding
the airborne slabs and D109 patch. It measures highest-detail vertex heights plus
part and placement offsets at each scale, without animation or shared vertices.
A mesh can cross cell boundaries. Heights describe the art, not collision or visibility.
The wide mountain counts by exposure are 17/20, 146/210, 61/1,371 and 2/703
respectively. Equal heights do not imply equal exposure.

**Independent checks.** Mac 2.1.0 contains byte-identical .WLD files for all nine
theatres. CODE13 `03A44–03AB0` shifts both coordinates by 11, indexes the same
16-wide grid, masks by 0Ch at `03A74` and multiplies at `03AA8` without a floor.
The [other versions](other-versions.md) also retain the mechanism. The manual
(printed pp. 74, 77–78) describes stronger radar over water and flat terrain, weaker
returns over hills and woods, and a large reduction in mountains. It recommends
valleys and gaps between radar sweeps. Neither this advice nor the briefing strings
examined identifies permanent safe sectors. The pattern supports intentional
terrain masking. Whether complete suppression in every zero cell was intended
remains uncertain.

- **Disposition.** Closed: retired by owner decision (22 December 2026). D6 raised zero exposure to 4.
The terrain evidence does not justify applying that change to all twenty sectors.
The game now uses the original exposure in every mode. D6 no longer appears in
the settings or fix list. Old command lines, configs and replay headers can still
name D6. It has no effect, so recordings that depended on the adjustment could
diverge. `tools/d6_check.py` stages zero exposure in Central Europe and compares
400 machine checkpoints with and without the retired identifier.

### D7. Strike training does not complete (reported)

- **Disposition.** Closed: not a defect (24 December 2026). A bomb dropped at 177 feet has to be dropped very close; from 2,000 feet it reaches 3 km ([D8](#d8-laser-guided-bomb-pitch-clamp)).
- **What happens.** Players report the training mission not completing
  ("Strike Training vs Strike Mission"); a community workaround exists.
- **Finding the mission.** The start clock seeds the mission generator. At
  the default clock, Central America / Cold War / Ground Strike Training
  generates a reconnaissance primary, not a strike; of start clocks 0-7 s
  past the default, +5 s and +7 s give a strike primary (type 2, targets 1
  and 21). At +5 s the target is designated normally and the loaded weapon
  is a laser-guided bomb (weapon 13, class 28, two stores).
- **Finding.** The mission completes, but the bomb has a narrow window.
  Released once designated, at about 177 ft above the ground, it destroys
  the target and earns the objective credit (flags 0x4000, one hit event)
  from 80, 120 and 150 map units, and not from 40 or from 190-2,500 (short or
  long). This is what the limit described under D8 predicts: the bomb's guidance can steepen
  its fixed 11.25-degree dive but never flatten it, so its reach is a
  fraction of the release height (about height / 6.4 by the Reimp's
  arithmetic). A player who releases at the range other strike weapons use,
  or loses the designation before that point, sees a bomb that never hits
  and a mission that does not complete, which fits the report. Reproduce:
  `tools/strike_pilot.py --data GAME_DIR --out OUT_DIR --front-route
  tools/routes/central_america_strike_training.front --time-us
  700000005000000 --release-range 120`.
- **Detail.** Reimp catalogue:724-727.

### D8. Laser-guided bomb pitch clamp

- **Disposition.** Closed: retired by owner decision (24 December 2026). The limit is part of the game's design, and the fix that took it away was our mistake.
- **What the game does.** After the guidance has worked out a pitch, VGAME `6C0F`-`6C17` lets a laser-guided bomb (class 1Ch, no other weapon) go no flatter
  than 11.25 degrees down. So the height at release decides how far it can go.
- **Why it is meant.** The manual gives these bombs an effective range of "2 kilometers per 1K' of altitude", advises a level release from 2,000 feet, and warns
  that from low down the bomb must be released close to the target. The LOCK sign uses the same angle (`A3CE`-`A3F1`: five times the height,
  and 5 is 1 / tan 11.25). The Macintosh version kept the limit (`CODE13:03C16`-`03C26`).
- **Measured.** Level, 400 knots, target straight ahead:

  | Height | The manual's range | Hits from | Falls short from | With the old fix it still hit from |
  |---|---|---|---|---|
  | 500 feet | 1 km | 1.0 km | 1.5 km | 11.7 km |
  | 2,000 feet | 4 km | 2.9 km | 4.4 km | 9.7 km |
  | 8,000 feet | 16 km | 11.7 km | 17.6 km | 17.6 km |

  The fix made height nearly worthless: a bomb dropped at 500 feet flew on level for 11.7 km.
- **LOCK is a little hopeful.** At 2,000 feet it still shows at 4.4 km, where a level drop lands 1.3 km short. That is the original's; it is left alone.
- **What was taken out.** `--fix D8` skipped the limit from 7 October to 24 December 2026, and releases up to v2026.12.22 have it switched on. In an old log or on the command line it is
  accepted and does nothing. The route `strike_training_d8` went with it.
- **HARM.** Its guidance was checked at the same time: with a lock it guides and hits; released nose-down without one it
  keeps diving (one-sided correction at `0x6BDE`), which may be intended. Release is refused past 70 degrees of bank (`0x7670`).
- **Detail.** Reimp catalogue:731-808; Reimp `docs/re/21-bomb-guidance.md`. Script: `private/detection1222/gameplay/lgbs.py`.

### D10. Mountain-collision stack corruption (Macintosh)

- **Disposition.** Closed: not established for DOS. MicroProse's Macintosh
  release notes for version 2.3.0 (22 July 1994), recovered from
  `F117a_Update_2.3.1.sit`, say: "An error in an assembler routine that
  checks mountains for collisions and distance could corrupt the stack."
  They establish a Macintosh defect, located in the Mac code
  ([other-versions.md](other-versions.md)); no DOS equivalent has been
  found.
- **Searched for DOS.** The DOS contact test is in the model renderer: model
  draws set the ground-contact flag `[0xC6B2]` at `0x1223F`
  (`model_fill_stream`, `120A:00CF`, hand-written assembly), which ends the
  flight through `[0x9F96]`. `tools/stack_balance.py` walks every path of
  all 490 VGAME census entries, counting callee-popped arguments: no game
  routine returns with the stack moved. The five it flags are C runtime code
  that moves SP by design (start-up, the exit family's shared tail, the
  stack probe, a file write's error tail, an exit call that never returns);
  in the renderer's segment the only uneven depth is the depth-order walk's
  own work stack (`120A:0E5B`, balanced by its count in BP). A stray write
  into the stack, as opposed to a push/pop imbalance, is not excluded, and
  successful collision routes cannot show that every collision is safe.
- **Reopen when:** a reproducible DOS collision corrupts the stack, or a
  specific DOS instruction path demonstrates an invalid stack write.
- **Detail.** Reimp catalogue:830-841. Evidence and commands:
  [Closed historical reports](#closed-historical-reports).

### D11. Fragile saves

- **What happens.** START writes ROSTER.FIL (802 bytes: a 2-byte header and
  ten 80-byte records) by truncating it in place; an interruption loses the
  roster. GOG once shipped without CLIMBIN.PIC.
- **Where.** START read `0x07218`, write `0x07272`.
- **In this recompilation.** The game's writes go to a save directory
  overlaid on the install (the install is never written), but each write is
  still the original's truncate-and-write.
- **Fix available: `--fix D11`.** The host's file layer writes atomically,
  invisibly to the program: a file the program creates (INT 21h AH=3Ch) in
  the save directory is written to `<name>.f117r-tmp` and moved over the
  real file when the handle closes (`MoveFileEx` with replace on Windows,
  `rename` elsewhere), so an interruption before the close leaves the
  previous roster as it was. The program sees the same reads and writes: the
  `roster_edit` route reaches the same final state and saves a
  byte-identical roster with the fix on, leaving no temporary file.
- **Detail.** Reimp catalogue:845-889.

### D12. END's hidden rating tally mixes signed and unsigned

- **What happens.** The best-rating compare is unsigned (`jae`), so the first
  negative rating always replaces the initial 0, and the running total
  zero-extends a negative rating (`sub dx,dx`): -12 adds as +65524. Nothing
  displays these fields.
- **Where.** END loop `0x003D9`; `0x00441`-`0x0045A`; far pointer
  `DS:0x55DE`.
- **Fix available: `--fix D12`.** Two overrides in END: `0x0443` compares
  the best rating signed, and `0x0450` sign-extends the rating before it
  joins the total (`cwd` for `sub dx,dx`). Both clocks are unchanged.
  Checked on the `career_serge` route: unstaged, fixed and unfixed runs agree
  exactly (best 66 -> 218, total 284; a positive rating is untouched). With
  the best staged to 0xFFF0 (-16) before the tally, the original keeps
  65,520 as the best rating and the fix replaces it with 218, logging
  `[fix D12] best -16, rating 218: replaced`. No route reaches a negative
  rating, so the total's sign extension is checked by reading the code, not
  by a run.
- **Detail.** Reimp catalogue:893-940.

### D34. The destroyed-object table has no end

- **What happens.** Every distinct destroyed or replaced object appends a
  5-byte record, without a limit. Record 31 overwrites the target camera's
  depth and the F7/F8 navigation flag `0xB838`; from record 134 the
  world-lookup result `0xBA3A`-`0xBA51` is overwritten; from 139 the event log
  `0xBA56+`. Past 256 records a byte-compare leak (Q3) makes every miss read
  as a hit. The likely cause of "phantom planes, invisible mountains, and
  finally a crash" on long missions; the crash itself is not measured.
- **Where.** VGAME `0x00F3D`; table `[0xB79E]`, count `[0x9932]`; writers
  `0x07549`, `0x043EC`; readers `0x006E3`, `0x00D43`, `0x00FBD`.
- **Fix available: `--fix D34`,** the Reimp's design: the first 30 records
  stay in the table, later ones go to an extension outside the guest.
  Overrides cover every place a record is reached - the append `0x0F97`, the
  lookup `0x0FBD`, and the type write `0x0F7E` and read `0x0D5E` through the
  index the lookup leaves in `[0x950C]` - and VGAME's entry (`0xE6BE`)
  empties the extension. Each declines until the table is full, so a fixed
  flight is the original's, instruction for instruction, until record 31:
  the `strike` route ends in the same final state either way. Staged check
  (`tools/d34_check.py --stage [--fix D34]`, the count set to 30 after
  mission setup): unfixed, the Maverick hit makes record 31 and its type
  byte lands on the F7/F8 flag `B838` as 0x4A, the value the Reimp measured
  on the original; fixed, the count stays 30, `B834`-`B838` are untouched,
  record 31 is kept past the table and found again by the game's lookup, the
  target stays destroyed, and both engines agree.
- **Detail.** Reimp catalogue:1331-1404.
- **Remastered** looks up destroyed objects for its far scenery itself, and now asks the extension too. Checked with a
  full table: a destroyed radar site 12 km away stood intact in Remastered before, and is destroyed now.

### D35. Fast machines stop after the intro (reported)

- **Disposition.** Closed: not reproduced in this machine. The community
  report remains historical evidence, not a demonstrated MicroProse diagnosis.
- **What happens.** Reported (DOS Days): the game hangs after the intro on
  anything faster than a 486SX-25 unless caches are disabled. Suspects: the
  retrace calibrations in START and PLAYER, and the AdLib logo driver's
  delay-loop calibration (ASOUND.LOG `0x00FE`), which averages sixteen PIT
  deltas across `loop 0x100` and divides `0x5140` by the result: a delta of
  0 would be an integer divide by zero, "R6003".
- **In this recompilation.** The modelled ISA I/O delays keep the
  calibration's measured PIT delta above zero, so raising `--ips` does not
  by itself reproduce the fault. The same driver's AdLib detection
  (`0x0140`: start OPL timer 1, poll the status port 200 times, expect
  `0xC0`) is why this project models ISA I/O timing at all (see
  [architecture.md](architecture.md#time)).
- **Checked:** not reproduced. All 18 fresh startup probes reach START at
  200, 1,000 and 5,000 MIPS, under the interpreter and the recompiled code,
  with speaker, AdLib and Roland. They skip the intros with normal Enter
  inputs, so they verify driver initialisation and the move to START, not
  complete movie playback at every speed. No speculative calibration fix or
  speed cap is added.
- **Reopen when:** an identified DOS version and machine configuration
  reproduce the failure, with a trace identifying the failed wait or
  calibration. A reference-hardware reproduction may expose a machine-model
  gap even if our engines agree.
- **Detail.** Reimp catalogue:1408-1426. Evidence and commands:
  [Closed historical reports](#closed-historical-reports).

### D104. The PC speaker's engine note ignores the airspeed

- **The original.** VGAME sends request 17h every frame with the airspeed in knots pushed before the id (`0x02802`). The AdLib and
  Roland handlers (`ASOUND.117` `cs:03D5`, `RSOUND.117` `cs:124C`) read the airspeed from `[BP+8]`. The PC speaker's
  (`ISOUND.117` `cs:06D4`, image `0x2094`) reads `[BP+6]`, which is the id, so it stores 23 (17h) as the speed every time. Its own
  limit of 02BCh (700 knots) shows that the speed was meant. All three entries set up the same frame.
- **Seen.** In a recompiled training flight with the PC speaker, the driver's speed word (`[0250]`) was 23 at
  clock 2,400,000,000 (0 knots) and at 2,500,000,000 (176 knots).
- **Effect.** The engine note never changes with speed and does not stop when the aircraft stands still.
- **Fix.** `--fix D104` (on in normal play) replaces the handler at `cs:06D4`: it stores the airspeed from `[BP+8]`, limited to 700
  as the driver's own code does. It matters only when the PC speaker driver is loaded.
- **Checked.** `check_d104` (fix off and on, both engines, whole and single-step): 80 runs, 0 failures. In a flight at five
  clocks the driver's word is 0, 0, 43, 176 and 289 with the fix, equal to the airspeed sent, against 23 throughout without it.
  Rendered at a standstill, the original whistles and the fixed driver is silent. Not yet listened to.

### D105. Jets parked at a runway end can stand inside a building

- **The original.** The per-frame world update (VGAME `0x03ADA`) parks two jets near the nearest field (`0x03F3B`): map cell = the
  field's position (`[B2D0]`, `[B2D2]`) plus 0Ah east and `((field + slot) & 3) << 4` north, height 0, marked busy (`+18h` bit 1) so
  approach traffic never takes them, fine position = cell << 5, heading a random 0 to 90 degrees each mission. Nothing checks what
  stands on that spot.
- **Observed.** The Sigonella tower base in Libya, a Persian Gulf shelter and a long building in Central Europe
  were visible in flight replays. A static scan of nine theatre snapshots found the same three layouts at 21 of 116
  land parking positions. Aircraft on carriers use a different placement rule. Parked jets are air units with zero
  endurance. No missile acquires them (the class-7 sweep at `0x68C0` needs non-zero endurance), but cannon tracers hit them
  (`0x9FCC`) and the kill counts: `airunit_kill` (`0x72D8`) masks a zero-endurance unit's flags to 01C1h, so the busy bit clears,
  and the jets are placed again, busy, at the next field visit. They never take off.
- **Geometry.** Decode the closest detail level with `scene_mesh_decode`. At full detail the parked model is half
  the scale of a level-one building. Compare polygon edges against triangles in both directions. The live view
  omits hidden faces. At Gulf position `68CA:5CE0`, looking down the runway at heading 0000 shows no cut,
  although the full mesh crosses the hidden wall. F000, E000, D000 and C000 show cuts. Use all faces for clearance.
  For each moved unit, subtract 61 scene units (a conservative radius enclosing the jet at every heading)
  from the horizontal distance to the nearest building box. These lower bounds allow for the wings and tail.

  | Theatre | Positions | Map offset (x, y) | Minimum building gap in scene units |
  |---|---:|---:|---:|
  | Central Europe | 5 | +3, 0 | 51 |
  | Kuwait (shelters) | 4 | +2, 0, nose out | 90 each side |
  | Libya | 2 | +4, 0 | 83 |
  | Middle East (shelters) | 3 | +2, 0, nose out | 42 each side |
  | Persian Gulf (shelters) | 7 | +2, 0, nose out | 42 each side |

  The 14 shelter positions (18 Dec) lie on a shelter's open end, two cells west of its centre line, so most of the headings the game
  rolls put a wing through a side wall. D105 moves those jets two cells east onto the centre line and gives them heading 0, one of the
  game's own headings: nose out, front half outside, back half inside, no part in a wall (`private/a105/shelter.c` finds no cut).
  The first version moved them 4 east and 6 south, out of the shelter.

- **Scope.** At world-update entry, D105 checks for a parked unit at zero altitude on a listed cell and changes
  its two map coordinates and their fine equivalents. The list does not change routes, objectives, scoring rules
  or AI; the shelter positions also set the heading (0), elsewhere the game's roll stays. A shot at the old coordinates can miss the relocated aircraft. The flight tests cover
  the recorded inputs only. Compare the complete save directories and exit clocks with `--fix none` and
  `--fix D105`. Use `F117_D105_LOG=1` to see which positions a route visits. `F117_D105_TRY=X:Y:DX:DY`
  replaces the list for a single-position trial. `F117_D105_HEADING=H` overrides the heading for diagnostics.
- **Checked (18 Dec).** All nine theatres' recorded routes, `--fix none` against `--fix D105`: same exit clock and
  byte-identical save directories in every theatre. State hashes are identical where no listed spot is visited
  (Middle East, North Cape, Vietnam, Korea, Central America on their routes). Mid-flight memory dumps in Libya,
  Persian Gulf, Central Europe and Kuwait differ only in the two parked unit records and in drawing scratch
  (DS 4B80-4C7F, 65AA-6840, C985-C9CE, D81C-D840), apart from Central Europe: there the moved jet is cheaper to
  draw, frames come about 0.1% sooner (frame 3721 against 3717 at the same moment), as on a marginally faster
  PC, and the mission ends the same. Before/after pictures of all 21 spots, at the mission heading and at the
  heading that cut deepest, were taken with a render-copy staging camera and reviewed one by one.
- **Kill test (19 Dec).** `tools/d105_kill_pilot.py` takes off from `central_europe_airair`, stays near the home field (the
  jets follow the nearest field; 3,000 cells south or north the next field takes them) and strafes the moved jet (unit 10) with
  the cannon. With `--fix D105` it dies at its moved spot (x 3405) at 5.060 G, without the fix at 3402 at 5.047 G; both
  pictures show "F-1B DESTROYED BY GUNFIRE" and the mission's event lists are identical (two kill events `[3, 10]`), so the
  scoring record is unchanged. With `--land` the pilot then goes round west of the take-off field (a right turn crosses a hill to
  the east), lands there with the landing pilot's controls and plays the debriefing; the mission's own home (Neuberg) lies
  behind ridges above 8,000. Both runs land safely; the debriefing reads "landed safely but failed to accomplish either assigned
  objective", rating 0, "Friendly forces are outraged by the attack and destruction of their aircraft" (the parked jets are
  friendly), time 07:33:52, score 0, and every saved file (`Roster.Fil` and the mission files) is byte-identical with the fix on
  and off. The debriefing pictures that differ show the flights' small differences (ten more cannon rounds fired with the fix,
  the map's pan caught at another moment), not the text.
- **Scored mission (19 Dec).** `tools/airair_pilot.py --strafe-parked --debrief` (the kill pilot's `Strafer`, then the
  `airair_type6` mission: Central Europe air-to-air, floor 11000, no nudge) destroys the parked jet, shoots down the special
  aircraft, lands at Neuberg and lets START save the sortie. Fix off (landing aim 50): "landed safely after accomplishing the
  primary objective", rating 89. Fix on (aim 20; aims 50, 100 and 150 crashed on landing): the same words and rating 66, with a
  Purple Heart "for being wounded in combat". Both event logs hold the parked-jet kill `[3, 10]` twice and the primary kill
  `[131, 15]`; they differ only in `(7, 4)` and `(5, 18)` against `(5, 20)`, the enemies' actions in two different flights.
  The flights cannot be made identical: replaying the fix-off keys with the fix on misses the jet, as frames come about 0.1%
  sooner (above). The scorer (END `3021`, matched `end_debrief_log_score`) weighs each record's kind and unit by class tables
  and a factor from the pilot record (field 3Ah), and reads no position, so the moved jet's kill counts the same.

### D106. A parked aircraft seen from above has a second shadow cutting through it

- **The original.** The aircraft loop (VGAME `0x9C07` to `0x9CA5`) gives every aircraft below altitude 999, at
  detail 0, a flat shadow, model 4 (page 0, three level faces, 176 wide, 256 long), at the ground's height:
  0, or 128 over a carrier's field (`[bp-1Ch]`). It then draws the aircraft's own model 16 lower than its
  altitude (`0x9CD4`, unless a second view is in use, `[C0A6]` bit 7). The model carries its own flat outline
  16 below its base. An aircraft standing on the ground (altitude 0, or 128 on a deck) is therefore drawn
  with its base 16 under the shadow's plane, which cuts through it just above the wings. Seen from above,
  the shadow shows as a second, larger outline over the jet; seen from the ground the plane is edge-on and
  nothing shows. The original already leaves model 4 out while `[2DF4]` is 128 (`0x9C68`).
- **Observed (owner, 18 Dec).** "A shadow hovering above the plane as well as the shadow below." Probed in a
  Remastered picture of a Middle East parked jet from above: the lighter outline is model 4. Drawing the jet
  16 higher (the staging camera's altitude input) made it disappear.
- **The fix.** The hook is the model drawing routine's entry (`0xBB0D`). Only the call from the shadow site
  (return address `0x9CA8`, model 4) is examined: when the aircraft is drawn below the shadow's plane, the
  call returns at once and the caller drops its arguments as after a drawing. The model's built-in outline
  stays, so a parked jet keeps the shadow under it. Flying aircraft, and every view where the aircraft is
  drawn at its altitude, are unchanged. Only drawing changes: no state, position or timer is written.
  A hook inside the aircraft loop (`0x9C68`) was tried first: the render copies seldom reached it, so
  most Remastered pictures kept the outline. A routine's entry is a call target every engine dispatches
  through. `F117_D106_LOG=1` prints each test.
- **Checked (18 Dec).** Nine theatres' recorded routes, `--fix none` against `--fix D106`: byte-identical save
  directories (five files each) in all nine. Libya, Kuwait, North Cape, Korea and Central America never draw
  a grounded aircraft's shadow on their routes: identical state hashes and exit clocks. Persian Gulf
  (155 shadows left out), Central Europe (123), Middle East (337) and Vietnam (353) skip them while the
  player sits on the runway; drawing less makes frames slightly cheaper, so the state hash differs and
  the game's own exit comes 9, 65 and 101 instructions apart in three of them (of 4 to 6 billion).
  Before/after pictures: Middle East and Persian Gulf parked jets from above with the render-copy staging
  camera, the outline over the jet gone with D106 on and the shadow under it kept.

### D107. AdLib speech plays about 5 per cent higher than the PC speaker's

- **What.** ASOUND.117 sends SPEECH.117 one sample every 150 PIT counts (7,955 a second); ISOUND.117,
  which also speaks for the Roland driver, plays it at 7,552 a second. The same words are about 5 per
  cent higher and quicker on an AdLib (`docs/sound-code-proof.md`, "Speech rates"; heard by the owner
  on the sound board).
- **Fix (host only, 19 Dec).** With `adlib-speech` `dac` or `dac-levels`, the mix queues each speech
  sample as the driver writes it and plays the queue at 7,552 a second (`src/host/audio.c`,
  `speech_push` / `speech_take`); `opl` is unchanged. The driver's writes and timing are untouched,
  so a word ends about 5 per cent later than its writes (0.856 s against 0.812 s for "cleared for take
  off").
- **Checked (19 Dec).** The AdLib replay of session 124753 ends in the same machine hash
  (5e2a62da84cf04b2 at 2.5 G) with D107 on and off and with each speech mode (`dac`, `dac-levels`,
  `opl`); the speech lasts 5.4 per cent longer with D107 (7,955 / 7,552 = 1.053).

### D108. A Persian Gulf bridge runs into the pad at its end

- **The original.** One level-one tile layout in PG.3DT (records of flag, x, z, height and model, at file offset 747 on) puts
  a river section with a bridge (model 13F: deck 64 wide and 640 long, with ramps) at (0, 1024) and a walled pad with
  buildings (model 128) at (256, 1536). The bridge's north ramp ends 32 units inside the pad's 64-high north-west building,
  in all 96 places the layout is used (the owner saw it on the bridge at Madevan, 19 Dec).
- **Audit (19 Dec).** `private/bridge/bridge.c bridges` lists every model with a raised narrow deck in the nine theatre
  snapshots and everything whose faces meet the deck or its ramps. Bridges: 13F (Persian Gulf, Kuwait, Middle East),
  131 (Central Europe, Korea, Vietnam) and 142 (Korea). Only the Persian Gulf's 96 meet a raised object; every other
  bridge meets only the flat river pieces under it. The other hits (14B, 149, 13D, one per theatre) are one composite
  whose parts meet by design, which the edge-cut audit (`private/audit105.c`) does not flag.
- **Fix (data).** The pad's x becomes 320, 64 units east (file offset 756, 00h to 40h), leaving a 32-unit gap. With the
  change in a snapshot, the edge-cut audit lists none of the 96 and no new pair at a 32, 48 or 64 shift.
- **Checked (19 Dec).** The Persian Gulf route (`f117run`, to 3.3 G) with D108 off and on: saves byte-identical, the
  same registers at the end, and the 1 MB memory differing only in that byte (41DCDh). Before/after pictures from above
  and from the side: `Desktop/ONShots/20261219-234600-d108-bridge-pad-*-before-after.png`.

### D109. A Middle East desert patch floats above the clouds

Level 3 tile 19 puts the one-sided patch 125h at (0, 1024, 1024). The last coordinate
places it 16,384 units above ground at ten distinct sites. All twelve other entries
for this model put it at zero height. The duplicate coordinate suggests a typo.
Mac 2.1.0 carries the same placement file. The author's intent is unconfirmed.

`--fix D109` clears the high byte of that height (offset 2401, 04h to 00h)
when reading the 3,164-byte ME.3DT. The installed file stays untouched.
Normal play and `--fix all` include D109. `--fix none` preserves the original height.

### SEA. A strip of green ground shows in Vietnam's water

- **What happens.** The western corners of open-water model 20 in VN.3DX stop short of its neighbour, so bright green ground shows
  through as a strip. Seen in the Airair recording at clock 6305000000, in the original 320x200 view and in Remastered (owner issue R105).
- **Fix (data).** `--fix SEA` moves the two corners by 8 of 4,096 tile units as the 50,745-byte file is read. The neighbouring coast model and
  the installed file stay unchanged. It applies to every use of that water model in Vietnam.
- **Checked.** With the fix, 40 pictures per view at 50 ms steps from clock 6296000000 show no green strip. Other times and theatres were not searched.

### D110. Expired flares and chaff keep working

- **What happens.** Markers are 12-byte records at `39D8`: kind at +6 (1 flare, 2 chaff, 3 decoy), timer at +8. The missile
  loop at `7139`-`71C5` tests the kind only, and `4738` never clears it, so an expired flare or chaff keeps diverting missiles
  until its record is reused. The map (`8E87`) does test the timer, so the player no longer sees it.
- **Second fault, same routine.** `4738` counts down only the first running record each frame. A running decoy freezes the
  flare and chaff timers, and several markers run one after another.
- **Evidence.** In a full staged Persian Gulf mission a missile launched at least 221 frames after the chaff expired still flew straight
  (heading 16378); with the kind cleared after expiry it turned to 17499, the same as with no chaff. The original `4738` run
  for 60 frames leaves chaff at 45 while a decoy runs. The manual (pp. 80-83) says missiles resume seeking. Both Macs clear
  the kind on expiry.
- **Effect of a fix.** Countermeasures become weaker than DOS players are used to.

### D111. Two faults once the frame counter passes 32,767

The frame counter `[3D8E]` starts at 0-4,088 and is divided as a signed number in two places. At 15 updates a second it turns
negative after about 32 to 36 minutes and stays so for another 36.

- **Aircraft stop scanning.** `6275`-`629D` picks the aircraft due for a radar check by the remainder. A negative remainder
  matches only slot 0. Over 32,768-65,535 the original code gave slots 1-11 no checks at all. In two replays with the counter
  advanced, air checks fell from 60-76 per 1,000 frames to 6-7, all by slot 0; the +16,384 control was normal.
- **Map pointers zeroed.** `47D6`-`47E0` picks a tracer slot by the remainder, and `48A5` clears that slot on odd frames even
  when the gun is idle. A negative slot lies before the table, so 15 object-list pointers of map levels 2 to 4 become 0. Seen
  in four replays within about 360-740 frames of the jump, never in the +0 and +16,384 controls. MicroProse aircraft only.
  **Visible effect: large near some places.** One flight, one instant, pointers intact and then cleared, with no difference
  between repeats: in `cargo` distant mountains vanished and sea was drawn as land, up to 10,125 of the 30,400 pixels of the
  outside view. In `strike` the most was about 350. An earlier note here called the effect small, from distant views only.
- **Other uses.** Fuel (`2519`) divides unsigned, ground scheduling (`50D8`) uses bits the sign does not change, and
  `435D` tests only for zero. The radio-beacon label (`B012`) also takes a signed remainder, so its margin turns negative
  (code only, cosmetic). Both Macs share the scan fault; Mac 2.1.0 also has the tracer divide.
- **Fix candidate.** Divide unsigned in both places.
- **In our normal play.** D1REAL runs 15 updates a second, or 30 in accelerated time, so the fault comes after about 36 minutes, or 18.

### D112. Infrared missile generations are swapped

- **What happens.** Seeker kind -1 is the first generation (AA-2, SA-N-5, infrared AA-6, AA-7, AA-9) and 0 the second (AA-8,
  AIM-9W, SA-13, SA-14, infrared AA-10). The jammer rule at `7123` treats them that way. The seeker's tail test at `72B0`
  runs for kind 0 only, so the older missiles home from any angle and the newer ones only from behind.
- **Evidence.** The original `7243` over 130 angles: kind -1 sees the player from all 130, kind 0 from 34. The manual says
  first-generation missiles need the tail and second-generation ones do not. Both Macs have the same test.
- **Effect of a fix.** Difficulty moves both ways: older missiles become avoidable by turning, newer ones dangerous head-on.

### D113. The Lockheed gear penalty depends on unrelated switches

- **What happens.** `4566` adds 20 to the signature when the whole word `[9B34]` is zero. Only bit 0 is the gear. With the gear
  down, flaps, brakes, jammers, F9 (landing display), an open bay or training mode remove the penalty.
- **Evidence.** All 65,536 words run through the original code: 32,767 lose the 20 wrongly. Isolated original code with only F9
  changed: signature plus return 112 against 92 (identified or not), and 113 against 93 (missile launched or not). In seven
  Lockheed replays 147 checks ran without the penalty and none crossed the threshold because of it. The gear key and lamp use
  bit 0 only. Both Macs test the whole word.

### D114. An exact half-turn passes angle checks

- **What happens.** The absolute-value routine `EE0C` leaves -32,768 negative. The return strength (`561A`), aircraft scan cone
  (`647E`), launch cone (`65DB`) and missile seeker (`7286`) then treat a target exactly behind as in front.
- **Evidence.** Original code, target due north at 20 km: headings 7FFF / 8000 / 8001 gave returns 0 / 75 / 0, and only the
  middle one launched. In 16,894 recorded checks the exact value came up once. One unit is 0.0055 degrees, so it is rare.
- **Ejection too.** `CD04` adds the roll to the speed to decide survival. At 493 knots, rolls of 7F00, 7FFF and 8001 kill the pilot and exactly 8000 does not.
- **Photos too.** The camera's heading check (`A66A`) uses the same routine. On a recon target, headings off by 0 and 1000h counted, 2000h, 7FFF and 8001 did not, and exactly 8000, facing directly away, did.
- **Two more tests, found in the second check (code reading).** The seeker's tail test (`72C7`) takes an exact head-on for a tail view, and the weapon release (`7670`), refused above 67.5 degrees of roll, is allowed at exactly 180. `5B6A` has a harmless one.
- **For the fix.** The developers handled this value themselves at `3068`, `C050` and `C56B`. About 100 places call or inline `EE0C`, drawing code among them (`BC06`, `C6BA`, `DAA9`), so correct the tests and not the routine.

### D115. A long-range radar return can overflow

- **What happens.** `5582` keeps the low 16 bits of a signed product before shifting it. For an F-5 or MiG-21 radar (40 km) on
  Elite against a broadside target, 494 km returns -2043 and 495 km returns +2047, an instant lock.
- **Evidence.** Isolated original code, and one full mission with staged positions that raised the alarm. None in 18 recorded
  flights. Only sensors 19 and 22 can overflow this product at ordinary angles, both on Elite with exposure 12.

### D116. The ground-scan cooldown wraps

- **What happens.** `5286` decrements the shared cooldown `[3D98]` without a floor. After 32,770 updates with no radar return
  it wraps to a large positive value and `5138` blocks ground scans until it runs down or a return resets it.
- **Evidence.** Stock instructions run for 65,540 iterations, and one staged mission. The longest quiet gap in 18 recorded
  flights was 456 frames, so this is very unlikely in play.
- **For the fix.** The floor is -1, not 0: at 0 `5138` still blocks scans, and `504B` and `50A6` give 0 a meaning of its own.

### D117. Enemy cannon shots last one frame

- **What happens.** A fighter within 200h cells fires only when `frame & 3` is 0 (`5B4E`), into slot `(frame >> 2) & 3` of four
  tracer slots after the player's (`E47A + 12 * [B198]` on). `5876` clears that same slot at the start of every frame, not
  only the first of the four, so the shot is gone on the next frame.
- **Evidence.** All 222 enemy shots in ten recorded flights (two of them share 18 shots) were gone by the next frame's clear. With a fighter held
  60, 160 and 320 cells behind a level player, 0 of 145 shots came within the 32-cell hit distance. With only the repeated clear
  undone, 19 of 20, 35 of 40 and 7 of 39 did.
- **Why it is a slip.** The shot is given a velocity and is moved each frame with the player's, both pointless for one frame.
  The wreck-smoke clear just above (`585F`) is limited to the first frame of its pair. The manual (p. 144) gives enemy cannon an
  effective range of 3 km. Mac 2.3.2 has the same clear (`CODE13:01780`-`017B4`).
- **Effect of a fix.** Enemy fighters become dangerous at gun range, so the game gets harder. Fix D118 with it, or shots from
  behind still would not count in the forward view.

### D118. Gunfire counts only when it is on screen

- **What happens.** The tracer routine `9EFA` skips a tracer (`A1F2`-`A240`) unless both its ends project into the current view.
  The hit tests on the player (`A062`-`A0C8`), on aircraft and on the ground come after that skip.
- **Evidence.** An enemy tracer placed 4 cells from the jet for 23 frames. Forward view: 23 hits if ahead, 0 if behind, left or
  right. Rear view: 23 only if behind. Side view: 23 only on the side in view. Chase view: 23 from every side. Each hit did damage.
- **Extent.** Staged only. D117 hides it in normal play. The player's own shots use the same skip (code reading, not run).
- **With both faults undone (22 Dec, trial patch).** One fighter placed 100, 200 and 400 cells behind, left and ahead, nine passes of 20 s, jet not evading. Shots and hits by opponent level: Green 92 and 2, Regular 66 and 2, Veteran 65 and 3, Elite 62 and 44. A second flight: 87 and 2, 64 and 2, 62 and 3, 62 and 43. One head-on pass on Elite hit 23 to 25 times in about six seconds. At about 8 updates a second: Regular 1 hit, Elite 39 of 49. With D118 alone undone: Regular 2, Elite 3 to 4.
- **Why Elite differs.** The damage distance is 32 / (4 - level) cells: 8, 10, 16 and 32. A hit breaks up to level + 1 systems and adds a fuel leak. "Hit by gunfire" appears for any shot within 32 cells, with or without damage.
- **What counts as a hit.** One that does damage (`761A`). A shot scores once at most: `A0C8`-`A0ED` empties its slot as soon as it comes within 32 cells, 500 m, damage or not. So below Elite most shots are used up at 250 to 500 m without harm, and on Elite every shot that comes that close does damage. Of Elite's 44 hits, 2 passed inside the Veteran distance.
- **For the fix.** Resume at `9F9C`, not `9FA1`: it clears the "player hit" flag `[bp-1Eh]`.
- **Remastered** draws every picture with the original's code on a copy of the game, where it draws the rounds itself. The fix stays out of that copy: its hit tests belong to the game alone.

### D119. Home and End move the mission clock

- **What happens.** While the navigation display is up (`[E008]` = 14h), `D2D4` takes 60 from the mission clock `[9912]` for Home
  or keypad 7, and `D2CC` adds 60 for End or keypad 1. The waypoint arrow keys beside them are refused under keyboard control. These two are
  not, and keypad 7 and 1 are also the diagonal steering keys. The manual's key diagram (p. 53) gives them no function, so
  they may be a leftover test control.
- **Evidence.** One press moved the clock 74 to 14 and back. Keypad 1 held for a second at ten key repeats added about
  600 seconds in each of four flights, while the jet banked. With the weapons display up nothing jumped.
- **Consequence.** Landing, supply-drop and target objectives compare this clock with a deadline (`41F0`, `6E8B`, `4392`). Same
  recorded flight, `secret_airstrip`: the landing earns its credit at 516 s, and with the clock written 1,080 s later (18 presses)
  it earns none. By the same test Home should win back a missed deadline. That and the supply and target cases are from code only.

### D120. The autopilot depends on the view

- **What happens.** The bearing the autopilot steers to (`[C0A4]`) and the step to the next waypoint within 200h cells (`7F97`-`7FDD`) are
  computed by the HUD drawing routine `79BE`. In any other view it does not run. With the small HUD (`C` key) the bearing
  is updated but the waypoint never steps on.
- **Evidence.** One flight, autopilot on, two staged waypoints, 80 seconds. Forward view: reached the first and turned to the second. Left
  view and chase view: flew straight on, bearing frozen at 226.0 degrees, 2,100 cells past the first waypoint. Small HUD: turned back
  and circled the first waypoint.
- **Doubt.** The manual says only that the autopilot flies toward the next waypoint. It does not promise automatic stepping.

### D121. Countermeasures can be used up with nothing released

- **What happens.** `462E` takes one from the stock (`[3668 + 2k]`) before `4657` looks for a free marker slot. A decoy can use slot 0
  only, flares and chaff share slots 1 to 3. With no slot free, or for a decoy with damage bit 40h set, no marker starts, but the
  gauge drops and the release sound plays. Only the "released" message is missing.
- **Evidence.** Key presses in one flight. Decoy pressed three times: the first starts, the next two fall from 2 to 0 with nothing released. Flare: the
  first three start, the fourth and fifth are lost. Decoy damaged: all three are lost.
- **Extent.** On Regular a decoy runs about 56 seconds. D110's frozen timers make busy slots more common.
- **Doubt.** Losing a round to a damaged dispenser may be intended, so D121 leaves that as it is. The manual does not mention a one-decoy limit.

### D122. Countermeasures behind a missile kill it

- **What happens.** For every flare or chaff record of a matching kind, `7139`-`71C5` runs the seeker test `7243` on the marker's position. That routine's
  lost-target rule (`7291`-`72A8`) sets the missile's life to 0 when the point is more than 135 degrees off its nose. The marker need not be running (D110).
- **Evidence.** Three recorded flights with spent flare and chaff records kept 1,000 cells behind each missile: 13 of 13 missiles died one frame after launch. With
  no records, 0 of 10 died within four frames.
- **Effect.** Flares or chaff used early can disarm later missiles launched past them. The staging kept the records behind every missile, so how often it happens in
  normal play is not measured. Fixing D110 would remove the spent ones. A live marker already passed may be meant to defeat a missile.
- **With our D1SLOT fix on.** D1SLOT frees the launcher as soon as the missile dies, so it fires again at once. Same staging in `strike`: 49 missiles launched and 46 died within four frames; with D1SLOT off, 6 and 6; with it on and no markers, 14 and none.
- **A gentler fix, measured (22 Dec, trial patch).** Delete the missile only if it had been following that flare or chaff. Seven recorded flights with D110 undone and countermeasures dropped: 115 launches, 6 hits, against 8 with D110 alone and 16 with D110 and the whole rule removed.

### D123. A fifth weapon in flight is wasted

- **What happens.** `7663` takes the store (`76F6`) and logs the release (`7721`) before looking for a free slot among 8 to 11. With none free it leaves without a launch,
  message or sound.
- **Evidence.** One key press with three slots busy: count 5 to 4 and a weapon launched. With four busy: count 5 to 4, log entry added, nothing launched.

### D124. Cannon rounds are judged at the last explosion

- **What happens.** A round reaching the ground records its position only if no explosion is running (`A101`-`A123`), then `A135` looks up the target at the recorded position.
  An explosion runs for 16 frames after a kill or a missile hit.
- **Evidence.** 26 sites the cannon can hurt. Rounds on the site: 13 destroyed. Rounds landing about 45 cells away with an old explosion on the site: 13 destroyed.
  The same rounds with no explosion: 0.
- **Effect.** After a missile hits but does not destroy a target, strafing anywhere on screen can finish it. After a kill, rounds on the next target are lost for 16 frames (code reading).

### D125. Mountains cannot be hit in outside views

- **What happens.** Contact is found while drawing, when the eye is inside a solid model, and sets `[9F96]`. `42E5` ignores it when the view word has bit 80h,
  which every outside view has.
- **Evidence.** Six mountain points in four theatre flights. Chase and slot views: contact flagged, no crash, 6 of 6. Rear cockpit view at the same points: crash, 6 of 6.
- **Doubt.** In those views the eye is the camera, not the jet, so ignoring the camera's result was probably deliberate. Nothing checks the jet itself instead, and the owner does not believe that flying through mountains was intended (22 Dec).
- **The other aircraft's check is not good enough.** `78FD` checks a position, but it has the blind spots of D167. Reusing it was the plan for part of 22 Dec and was dropped.
- **The cockpit's own check, run again, is (22 Dec).** The scene pass `03CE` was run a second time with the camera at the jet, stopped at `04B1`, nothing drawn and everything put back. At 19,882 positions in 12 scripted flights, 12,625 of them inside something solid, at any heading, pitch and bank, it gave the cockpit's answer every time. The same held when it was asked from an outside view and the cockpit was drawn next at the same place. It took 0.4 to 0.8 ms. Contact with other aircraft uses the same pass and was not staged. Script: `private/detection1222/recheck/mon12.c`.
- **The finished fix (23 Dec).** Four flights, 1,200 solid and 1,200 empty places found from the cockpit, asked again in the chase and slot views. Off: no solid place stopped the jet. On: all 1,200 did, and two empty ones, both the same spot at the edge of a mountain. In realistic flight the crash comes at the same moment as from the cockpit.

### D126. The carrier catapult works in mid-air

- **What happens.** Retracting the brakes with the throttle at 100% sets the speed to 50 knots (`2025`-`2033`) if the jet is over a carrier's deck area (`[C0CE]`). Neither test looks at height.
- **Evidence.** At 3,000 feet over a carrier: 487 knots, then 57 after the brakes are retracted. 200 cells to the side: 485, then 486.

### D127. Stalls depend on the frame rate

- **What happens.** Below stall speed `293C`-`2986` lowers the nose by the speed shortfall each frame. The other rates in the routine are divided by the frame rate S.
- **Evidence.** Speed held at 60 knots: about 14 degrees a second at S 5 and 41 at S 14.
- **In our normal play.** D1REAL holds S at 15, the harshest case: about 44 degrees a second, against 26 at S 9.

### D128. The carrier glide slope reverses below 128 feet

- **What happens.** `97E3`-`9814` subtracts the 128-foot deck height, then shifts the result as unsigned (`9811`), so a small negative height becomes a large positive one.
- **Evidence.** 200h cells from a carrier the bar is on row 41 at 129 feet and row 72, its lowest, at 127. The bar then tells a pilot who is too low to descend.
- **For the fix.** Land runways share the shift at `9811`, where a height above 32,768 feet is valid as unsigned. Keep the sign on the carrier path only (`97FA`-`97FE`).

### D129. The wait after parking disappears on faster machines

- **What happens.** A parked jet counts up every 16th frame and the flight ends above 16 / S (`425C`). The wait should grow with S. From S 9 the count needed is 1, so the
  flight ends with the first message.
- **Evidence.** Recorded `landing`, S 11: the count reaches 2 at frame 15,024 and the flight ends at 15,025.
- **In our normal play.** D1REAL holds S at 15, so the wait is always missing.
- **Frames counted (22 Dec, staged).** From the message to the end: 1 frame at S 15, 17 frames at S 8 and 33 at S 5, which is 2 seconds at 8 updates a second and 6.6 at 5.

### D130. The autopilot settles 4,096 feet too low

- **What happens.** `2285`-`229D` takes the set height minus the jet's height, times 16, in 16 bits. Above 2,048 feet the sign flips and the autopilot pitches down. It levels off 4,096 feet lower, where the sum wraps to zero.
- **Evidence.** Set at 10,096 feet, throttle closed until the jet had sunk, then full power. After losing 1,539 feet it climbed back to 10,076. After losing 2,452 feet it dived and held 5,983, with the autopilot still on.
- **Both ways.** Far above the set height the same overflow makes it climb and settle 4,096 feet too high (code reading). The climb rate `[98F6]`, up to 7,680, is subtracted afterwards and can overflow as well, so a fix must work out the whole sum in 32 bits.

### D131. Aircraft can head for a site that does not exist

- **What happens.** The patrol pick (`5969`-`5975`) adds 1 to a random number that already runs to the last entry, so it can read one entry too many. That entry is all zero: the corner of the map.
- **Evidence.** Recorded `airair_type5` and `airair_type6`: one aircraft each took the entry past the end (39 of 39, 75 of 75). `strike` and `cargo`: none in the time watched.

### D132. The fuel projection is too hopeful

- **What happens.** The burn (`2519`-`2551`) is throttle squared / 1000, plus 2, every two seconds. The projection (`90BD`-`90E9`) leaves out the 2 and hides it with a factor that is right only near full throttle.
- **Evidence.** Fuel burned in 50 seconds against the projection's own formula: throttle 100, 300 and 300; throttle 50, 96 and 60; throttle 30, 52 and 0. The burn was measured, the projection worked out from the code.
- **Map step.** One step of the estimate is 8 seconds, so the true burn is 4 x (throttle squared / 1000 + 2 + leak).

### D133. Laser-guided bombs stay locked on targets behind the jet

- **What happens.** The lock test (`A3CE`-`A3F1`) reads the depth of the last projected point. The projection (`B5DC`) leaves the old value when the target is out of view, so a target that was ahead still counts as ahead.
- **Evidence.** Bomb selected, target flown over: locked at every bearing, 180 degrees included. Released 72 cells before the target, the bomb hit. Released 70, 131 and 169 cells past it with LOCK lit, it missed each time. The Maverick control never locked.
- **Where a lock would be true.** The bomb homes on the designated target, LOCK or not, while it is within 1000h (22.5 degrees) of its nose (`7286`). Original code, target 160 to 640 cells away, heights 4,000 to 20,000 feet, 250 to 550 knots, `strike` and `cargo`: released at 20 and 21 degrees all bombs arrived, at 22 all but one, at 23 to 180 none. LOCK was often lit in those misses. From 80 cells some releases missed at smaller angles, and from 40 cells all did.
- **The range test too.** `A3B2` reads the same old depth. From 20,000 feet, a target 40 degrees off the nose was locked at 630 and 700 cells, where one straight ahead or 15 degrees off was refused.

### D134. Destroyed buildings mark their copies

- **What happens.** Map tiles share one object list. Destroying an object sets bit 7 of its type in that list (`0FB1`). Drawing ignores the bit where no override exists, but the hit code does not: `74CC` counts type + 80h, which for types from 4 up lies inside the aircraft table at `C16A`, and logs the wrong type.
- **Evidence.** `strike`: two copies of type 27h, 26,000 cells apart. The second one hit alone: logged as 27h, counter `C10D` up by 1. Hit after the first: read as A7h before being touched, logged as A7h, `C18D` (aircraft record 0) up by 1 and `C10D` unchanged. Bombs were moved onto the buildings. From the code only: the satellite map (`13F1`) also stops drawing the copies.
- **With D34.** D34 replaces the table routines beside this one (`0F97`, `0FBD`) and returns to `0FB1`, so it neither cures nor worsens this. A fix must also cover the records D34 keeps outside the table.
- **For the fix.** `792E` needs the mark, or it would refuse copies altogether. The wreck choice (`74E5`-`7527`) reads the same marked type.

### D135. The logo hangs at half past the hour

- **What happens.** The logo's timer (`0045:0062`) keeps only the low 16 bits of the BIOS clock, as a signed number. When they pass 7FFFh the wait loop (`0006:026B`) can never end, and it does not read the keyboard. That happens once an hour, near half past.
- **Evidence.** Recorded start with the clock shifted so the change fell 1.1, 2.5, 3.8 and 5.2 seconds in: still in the logo at 60 seconds, 4 of 4. Unshifted: the logo ended at 7.5 seconds.

### D136. Shift can leave the keyboard stick stuck

- **What happens.** The keyboard handler (`1132:006C`, not in `matched.c`) skips keypad keys while Shift is down, releases included. The stick stays where it was and the other arrows do nothing until the same key is tapped again.
- **Evidence.** Keypad 2 held, Shift pressed, 2 released, Shift released: the jet kept looping with no key down, and the left arrow did nothing. Tapping 2 stopped it. With Shift released first, the pitch stayed put.

### D137. The world screen saves the old choices

- **What happens.** The choices go to the pilot's live record. The save on leaving the screen (`5DF8`-`5E01`, `7272`) writes the roster table, which has not been updated from it. They reach the file at the next START after a flight, or through the roster and options screens. Quitting first loses them.
- **Evidence.** Recorded `korea_release_eject`: live record 8, 1, 1 on leaving START, table and `ROSTER.FIL` still 0, 2, 3. The loss was then run: 8, 2, 3 chosen, quit after leaving the world screen, file still 0, 2, 3.

### D138. A joystick that stops answering kills START

- **What happens.** A read that times out gives FFFFh. START (`84B1`-`84E4`) and END (`441D`-`4450`) compare it as signed, take it as below centre and overflow a division. VGAME compares unsigned and reads full deflection.
- **Evidence.** Calibrated joystick unplugged 3 seconds into START: START ended at once and the launcher went straight to VGAME. Left plugged in: START ran on. END's menu gave the same result.
- **MicroProse fixed it once (22 Dec).** 473.01 has the signed test (`JNS`) in all three programs. 473.02 has the unsigned one (`JA`) in all three. 473.03 and 473.04 keep `JA` in VGAME, but their START and END are back to `JNS` (START `84C7`, END `4433`). With `JA` a reading of FFFFh lies above the calibrated maximum and takes the full-deflection exit, so nothing is divided.

### D139. START and END crash on monochrome VGA

- **What happens.** With bit 1 of 0040:0089 set, the palette routine takes a grey path that returns without restoring BP (START `8424`, END `4390`), so it returns to a wrong address. The VGAME and PLAYER copies are right.
- **Evidence.** Bit set when START loaded: invalid instruction in START. Bit clear: normal. A VGA BIOS sets it for a monochrome monitor. END crashed the same way (`197A:7749`).
- **Disposition.** Closed: left as it is (owner, 22 December 2026). The app always provides a colour display.

### D140. Unauthorised ground targets go unreported

- **What happens.** `3237`-`3253` adds the penalty (-5) and then counts the target only if the penalty is zero, which it never is. The matching code for air kills and other ground hits counts it.
- **Evidence.** One such entry placed in the event log: at war level 0 neither counter moves (`6D88`, `6984`). At level 1 `6984` becomes 1.

### D141. Parked jets can stand at the wrong height

- **What happens.** `6152` takes the height from the field nearest the player, not the jet's own field. With a carrier nearest, jets on land fields get the deck height.
- **Evidence.** Recorded `strike`: aircraft 3 and 9 stood on land fields at height 140 instead of 12. None in `airair_type5`, `airair_type6` or `cargo`.

### D142. Closing the throttle stops a fuel leak

- **What happens.** The whole fuel burn (`252A`), leak included, is skipped at zero throttle.
- **Evidence.** Leak set to 40. Throttle 10 used 546 fuel in 26 seconds. Throttle 0 used none in 28 seconds.

### D143. The fuel bar is full when fuel is nearly gone

- **What happens.** The bar takes the estimated burn of each leg from the fuel left. The limiter (`9285`, `C67A`) treats a shortage beyond 16,384 as a wrapped position and returns the maximum.
- **Evidence.** Fuel set to 200. At 400 knots the bar was nearly empty. At 130 and 150 knots it was full, in the reserve colour.
- **With a full tank too (22 Dec).** The running total (`91ED`) wraps at 16 bits. `strike`, fuel 10,000, full throttle: at 83 and 105 knots the bar was full in the reserve colour, at 203 knots it ran out on the first leg.

### D144. The bomb bracket is wrong in a steep bank

- **What happens.** Above 45 degrees the impact point is not worked out (`AD7D`-`AD86`), but the bracket width (`AEA5`-`AED5`) still uses it and reads leftover stack values.
- **Evidence.** Same place, speed and pitch: 44 degrees gave a narrow bracket, 51 degrees the full width. Two and three approaches agreed. The bank was set in memory, not flown.
- **Disposition.** Closed: the same fault as [Q21](#q21-the-steering-brackets-width-comes-from-stale-stack), found again by reading on 22 Dec 2026. Q21's fix was corrected on 23 Dec 2026.

### D145. "Secondary Target" can name the wrong thing

- **What happens.** The caption compares the site number with the objective's target number. The primary arm first checks that the objective is not an aircraft (`AA00`). The secondary arm (`AA22`) does not, so an aircraft and a site with the same number match.
- **Evidence.** Objective set to aircraft 1 with site 1 on camera: captioned as secondary, not captioned as primary. With a ground objective both captions were right.
- **Disposition.** Closed: cannot happen in play (22 Dec double check). START rejects a secondary objective of kinds 5 to 8 and swaps the two so that an aircraft is always the primary (`484B`-`4858`). Every aircraft kind in its table (`11DE`) is 5 to 8. The test above forced a state START never makes. No fix needed.

### D146. The supply message checks the wrong thing

- **What happens.** `B083` tests only the count on station 0.
- **Evidence.** Beside a supply beacon: one Maverick on station 0 brought up the message. Station 0 empty and a store on station 1 did not.

### D147. A full event log can award the Medal of Honor

- **What happens.** The log stops at 255 entries (`4ABA`), so the end-of-flight entry can be lost. END (`3059`) then keeps a negative score, and the award code (`2476`) reads it as unsigned. Extends D12.
- **Evidence.** Three -8 entries without the end entry: rating -24, Medal of Honor given, best rating stored as 65512. With the end entry: rating 0, nothing given. Filling the log takes about 2.3 hours of position entries. That was calculated, not flown.
- **D12 covers half.** With `--fix D12` the best rating stays 405 instead of becoming 65512. The Medal of Honor is still given.

### D148. A points medal hides the Purple Heart

- **What happens.** One field (`643A`) holds the award to show. `2476` sets it for the Purple Heart and then overwrites it with the points medal.
- **Evidence.** Wounds plus a good rating: the pilot's Purple Heart was recorded, but the award shown was the points medal (5 or 2).

### D149. Capture does not stop a promotion on mission 99

- **What happens.** The capture test in `2AFA` is skipped at rank 5 with exactly 99 missions. This may be deliberate, as there is no later mission to wait for.
- **Evidence.** Rank 5, captured: promoted at 99 missions, not at 98. Rank 3 with 50 missions: promoted when free, delayed when captured.
- **Disposition.** Closed: left as it is (owner, 22 December 2026). It may be deliberate.

### D150. Alt+Q then N garbles the debriefing

- **What happens.** The quit question (`3E61`, called at `2197`) does not restore the page state the report uses to clear its text.
- **Evidence.** Pictures after Alt+Q, N show the next report text over the old. The same steps without Alt+Q are clean.

### D151. The last box on the briefing map cannot be clicked

- **What happens.** The search loop (`0FF7`-`0FFF`) stops one entry early.
- **Evidence.** With a ring placed on sites 34 and 35, site 34 answered and 35, the last, did not. With the limit raised by one, 35 answered. In all 8 recorded briefings the last site has no ring, so players may never meet it.

### D152. An MT-32 sound sends invalid pitch bends

- **What happens.** Sound 11 (`023E:04B9`, `0371`) adds to the bend without limiting it. Same kind as Q16, whose fix does not cover it.
- **Evidence.** The recorded MIDI for sound 11 holds data bytes up to 8Bh. The limit is 7Fh.
- **How it sounds.** The same on Munt with the fix on and off, sample for sample (23 December).

### D153. The MT-32 landing music leaves notes stuck

- **What happens.** The driver remembers four notes for each channel (`23A2h`), but the tune has chords of six. The fifth and sixth notes are written over the next channel's four (`01EF`), so neither they nor that channel's own notes are ever ended (`03D6`-`0443`).
- **Evidence.** 166 seconds of tune 39's MIDI, recorded in flight (23 December). The tune repeats every 11 seconds, and five notes are left down in each round: two in the bass until the tune plays them again 11 seconds later, three for up to 4.5 seconds. With the fix, those five end with the rest of their chord. Another chord still rings on: that is [D179](#d179-held-mt-32-chords-are-never-ended). Tune 37 has none. The title music was suspected too, but its recording shows none.
- **How it sounds.** Small. The MT-32's notes fade by themselves, so on Munt the chord 7 to 8 seconds into each round rings on 2 to 3 seconds too long.
- **Is it a fault, or a wish?** The owner asked on 23 December, because the fixed chord ends more abruptly. The music data has that chord for 50 ticks (0.9 seconds) and then a rest of 120 (2.1 seconds): four of its notes stop on time, two ring through the rest. The bass C sounds on for 11 seconds under a bass line that has moved to D. The AdLib version of the tune rests at the same place and ends its bass C on time. So it is a fault, though the extra notes do work like a sustain pedal.

### D154. AdLib explosions always sound the same

- **What happens.** `01B6:0876` and `085F` choose a variation from BX, which always holds the caller's value, so the same entry is used each time. The Roland versions use a random number.
- **Evidence.** The dispatcher (`0B98`-`0BAD`) sets BX to twice the sound number just before the call, for sounds 4 and 5, so the same entry is certain. Sound 4 (a hit, mostly on the player's own aircraft) always takes the first of its four entries and sound 5 (a target or aircraft destroyed) always its second.
- **How it sounds.** All eight entries were played through the driver one at a time (23 December). They are the same low note with different settings of the chip's two oscillators. Half of the sound's energy lies below 221, 370, 373 and 262 Hz for sound 4's four entries, and below 228, 214, 190 and 160 Hz for sound 5's, so sound 4 varies clearly and sound 5 only a little. The driver's random routine (`03C4`) picks each entry a quarter of the time over its 63,331 steps.

### D155. The fourth missile has no camera view

- **What happens.** The camera needs a missile slot above 8 (`A81B`). The player's missiles use slots 11 down to 8, so the last one fails the test.
- **Evidence.** One Maverick in flight, moved between slots: slots 11 and 9 showed its view, slot 8 the ordinary target camera. It needs four of the player's weapons in flight.
- **Second test.** `B449` has the same limit and must change with it.

### D156. The quiz can leave out the right answer

- **What happens.** The list drops two of 20 names. If those two are neighbours, only one is skipped (`057E`) and the list ends before the last name. If that name is the answer, it cannot be picked.
- **Evidence.** The list code was run for every case: the answer was missing in 36 of 6,840 (0.53%, about 1 quiz in 190). The quiz is off in this release and appears only with `--fix QUIZ`.

### D157. A promotion hides the Purple Heart

- **What happens.** After a promotion, the end of `2A01` clears the award to show (`643A`) if it is the Purple Heart. The debriefing calls it (`22DA`) before announcing awards (`2703`). The medal is still recorded for the pilot. A points medal hides it too (D148).
- **Evidence.** Wounds staged with a promotion: only the promotion page. The same wounds without one: the Purple Heart page appeared.

### D158. The waypoint clock runs past midnight

- **What happens.** `92CD`-`9319` adds the flight time to the start time and never wraps at 24 hours.
- **Evidence.** Night flight with the clock set to 6.5 hours: TIME read 24:47 and arrival times ran to 26:03. The same flight at 4 hours and a day flight were right. Night flights start between about 18:00 and 20:08, so the time needs roughly 4 to 6 hours of mission time. Arrival times get there sooner.
- **Two routines.** `92CD`-`9319` writes the arrival times and `9335`-`9381` the current time.

### D159. A gun hit moves the designated target

- **What happens.** A designated building that is not a listed site is held in record 0. A shell's ground hit (`A135`) calls `B850`, which writes the building it hit into the same record.
- **Evidence.** Three of three staged runs: record 0 moved to the building the shell hit. Four bomb hits on other buildings did not move it.

### D160. A missing file leaves the timer hooked

- **What happens.** The error exit does not put INT 8 back, so the timer calls memory that the next program may overwrite.
- **Evidence.** `LABSLOGO.SS` removed: after MPS_LOGO ended, INT 8 still pointed into it while F117.COM and START ran. `KO.WLD` removed: INT 8 still pointed into START while VGAME ran. An intact copy, and copies without `PALETTES.PAL`, `MEDALS.PIC` or `TASS.PIC`, were normal. Only a damaged installation can meet it.
- **END too (22 Dec, second pass).** `ADV.PIC` and `MEDALS.PIC` removed: END stopped and INT 8 still pointed into it when the game returned to DOS. DSWAP without `SWAP.PIC` and `END.EXE`, and SETUP without `MISC.EXE` or `ASOUND.117`, left the timer right.
- **Disposition.** Closed: left as it is (owner, 22 December 2026). Only a damaged installation can meet it.

### D161. The logo hangs when the sound card is missing

- **What happens.** `play_intro` (`0006:0072`) calls the sound driver's open routine (`00DA:0307`). If it fails, the code jumps back and calls it again, with no limit and no way out by keyboard.
- **Evidence.** Test machine with its AdLib removed (`strike`, `landing`), and with Roland chosen but no MIDI port: still in the logo after 60 seconds, and Space, Enter, Esc and Ctrl+C did nothing. The same runs with the card present went on to the briefing. Only a PC set up for a card it does not have, or does not detect, can meet it.
- **Disposition.** Closed: left as it is (owner, 22 December 2026). The app provides the sound card that was chosen.

### D162. The parachute is drawn in the wrong place

- **What happens.** When an enemy aircraft is destroyed (`72D8`), its parachute is drawn by `9DE7`-`9E36` through `BB0D`. The range test there takes the absolute value of only the low 16 bits of a 32-bit distance, so far distances wrap round and pass as near ones.
- **Evidence.** Parachute moved in `strike` and `cargo`, compared with the same picture without it. Right from 0.2 to 1.6 km. Gone from about 2.2 km (about 1 km while it is still rising). Back near 8, 16 and 24 km: at 516 map cells (8 km) it changed 472 pixels, over the gunsight.
- **Not the supply drop.** The dropped crate (class 26h) uses the same model, number 11, but it is a separate object in the weapon slots, drawn much larger and only within 256 map cells (4 km), so it does not wrap. This object's position is set only by `72D8`, which runs only when an aircraft is shot down (`6FC2`, `A028`). It shoots upward, then sinks at a steady rate. That it stands for the pilot ejecting is inferred from this; no text in the game says so.
- **In normal play.** The four recorded air kills were 15 to 31 km away, where the parachute was missing. One passed through the 24 km band and still showed nothing, because it was about 3,700 feet below the jet. To see one drawn too near, the kill must be close to the jet's own height.
- **Limit on a fix.** This is the low-word range test that Q11 "repaired" for every model. **Corrected 22 Dec:** the two parked jets do not depend on it; our Q11 was built wrongly ([Q11](#q11-retired-far-model-positions-wrap-into-the-nearby-scene)). A fix must first correct the constant at `BB50`, or the parachute never appears.
- **Only the parachute is affected (22 Dec).** Every model drawn through `BB0D` in twelve recorded flights was checked against its real distance: about 8,700 aircraft, shadows and missiles, none out of range, because their callers test the distance first. The parachute was out of range in all 1,139 drawings.
- **Mac.** Same test (`CODE11:01880`) and same call (`CODE10:0087C`).
- **Remastered** draws the parachute as a black dot where the game does not draw it. It used the original's wrapped distance to decide, so with the fix on the dot was missing near every 8 km. Now it uses the whole distance: the dot stood at the right place at 8.6, 11.7 and 23 km, and up close the parachute itself is drawn, the same with the fix on and off.

### D163. The two Rockeye bombs are swapped

- **What happens.** The effectiveness table (`3898`, 16 bytes a weapon) gives weapon 7, "Mk 20 Rockeye", the ratings the manual (p. 139) lists for "Rockeye II": 5 against depots, missiles and oil, 4 against ships. Weapon 11, "Rockeye II", has the plain Rockeye's 4 and 3. The rating sets how far off a bomb may land and still destroy the target (`6DC0`-`6DD0`), so the plain bomb reaches 25% further.
- **Evidence.** Both dropped beside lone type 27h objects in `strike`, original code. Difficulty 0: weapon 7 destroyed at 156 cells and missed at 166 (rule: 160); weapon 11 destroyed at 124 and missed at 136 (rule: 128). At 150 cells, two targets each: weapon 7 destroyed both, weapon 11 missed both. Difficulty 1: weapon 7 100 yes, 112 no; weapon 11 82 yes, 92 no.
- **Doubt.** The Mac versions have the same rows. The owner was convinced by the manual's three texts (22 Dec): fix.
- **A second copy.** START holds the same table (DS `1D86`, file offset CA56h for weapon 7) and picks default weapons with it (`5282`).
- **Other sources (22 Dec).** The F-19 manual of 1988 and the F-117A manual's own weapon pages (pp. 150-151) also call ships a poor target for the plain Rockeye only. So three texts agree against the table. The table is the same in every DOS release, 473.01 to 473.04, and so is START's copy.

### D164. Ctrl+Break is left pointing into END

- **What happens.** END takes over INT 1Bh (`4557`). Its exit (`3F62`-`3F69`) puts it back only if the flag `[2608]` is set, and that flag is set only when Ctrl+Break has been pressed.
- **Evidence.** Recorded `ejection_tass` and `korea_release_eject`, nothing removed: back in DOS, INT 1Bh still pointed to END's handler (`197A:4597`). After quitting from START it was right.
- **Effect.** Pressing Ctrl+Break at the DOS prompt afterwards would run whatever is in that memory. Not run. It cannot happen in our app, which closes with the game.
- **Disposition.** Closed: left as it is (owner, 22 December 2026). The app closes with the game.

### D165. The briefing and debriefing hang at midnight

- **What happens.** `1708` adds 4 to the BIOS tick count and waits until the count reaches the result. The count goes back to 0 at midnight (1800B0h), so a wait that starts at 1800ACh or later never ends.
- **Evidence.** Recorded `ejection_tass` with only its starting time moved. Fade started at 1800AC: still in END five minutes after the recording's end. At 18009E and at 16, just after midnight: finished normally. The window is 4 ticks, 0.22 s, once a day.
- **Mac.** Not affected. Its waits use a counter that runs from switching on.
- **START has the same wait** (`31AD`, called from `3190`), found and run on 22 Dec. `strike` and `cargo` with the clock set as the first fade began: at 1800AC and 1800AF still in START after 422 s, at 1800AB, 18009E and unshifted the flight began.

### D166. Speech across midnight loses a day

- **What happens.** The sound driver blocks the timer while it speaks (ASOUND `26CB`-`26D2`), then sets the DOS time from the PC's clock (`2734`). If midnight passes during the speech, DOS never learns of it, and setting the time writes the old date back. RSOUND and ISOUND have the same code.
- **Evidence.** The driver's own bytes run on MS-DOS 5.00 in 86Box from 23:59:57 on 10 May. Timer blocked: afterwards 10 May, 00:00:01, and the PC's own clock also said the 10th. Timer running: 11 May. Timer blocked but the time not set: the PC's clock said the 11th.
- **Effect.** The computer's date stays a day behind until someone corrects it. Nothing in the game changes. It cannot happen in our app, which does not set the PC's clock.
- **Mac.** Does not apply. This is the DOS sound driver.
- **Disposition.** Closed: left as it is (owner, 22 December 2026). The app never sets the PC's clock.

### D167. Missiles and other aircraft miss mountains

- **What happens.** `78FD` (through `1007`) tells missiles to explode (`6CC6`) and other aircraft to climb (`5E55`) inside a mountain. It misses many:
  - Its counter starts at 1 (`10B4`) but its pointer at object 0, so the last object of every map cell is never tested.
  - It looks only at map level 4. Libya's mountains (types 9 and 10) are all on levels 3 and 2.
  - It skips every object type with bit 10h or 40h set (`10BF`). That drops four of Vietnam's six solid types and one of Korea's two.
  - It tests only the object whose centre is nearest.
- **Evidence.** Random points inside mountains, original code, share missed: Libya 48 of 48, Vietnam 225 of 439, Middle East 218 of 702, Cuba 21 of 85, Persian Gulf 74 of 397, Korea 19 of 109. No false alarms at 5,293 empty points. With the counter at 0: Middle East 52, Persian Gulf 40, Cuba 4, Korea 15, Libya and Vietnam unchanged. North Cape, Central Europe and Kuwait were not run.
- **In play.** Three enemy missiles flew into a mountain and carried on, one each in the scripted flights `strike`, `airair_type5` and `airair_type6`. No launch site stands inside a mountain (289 checked in six theatres).
- **For the fix.** The same pass as D125's, limited to types with flag 10h and without moving objects. The Mac was not checked. Script: `private/detection1222/recheck/mon10.c`.

### D168. Missiles that guide themselves need their launcher

- **What happens.** Beyond 200h cells (8 km) a missile flies straight unless its launcher still tracks you (`71C8`-`7204`). The test never looks at the missile's type. Only launcher numbers 1 and 2 are left out, and the unused infantry missile is given number 1.
- **Which missiles.** All heat-seekers, and the radar AA-10: it "has its own radar in the nose" and homes "independent of launching aircraft" (manual pp. 140, 147). It shares seeker kind 3 with the SA-10, SA-12 and SA-N-6, which do need theirs.
- **Evidence.** The original code run for 27 of the 29 enemy missile types (all but AIM-7W and AIM-9W; the code never looks at the type), from a site and from an aircraft: with the launcher tracking, or at 512 cells, all kept homing; at 513 cells with it lost, none did, heat-seekers included.
- **Why it is a slip.** The manual (p. 81) says that after launch "tracking radar is unnecessary, because the missile guides itself".
- **Effect of a fix.** Harder: hiding from the launcher no longer shakes off a distant heat-seeker. How often it matters was not measured. The Mac was not checked. Script: `private/detection1222/launcher-heat.py`.

### D169. Friendly aircraft give you away

- **What happens.** `63F2` runs the hostile detection for every flying aircraft, friendly approach traffic included, and a success above 192 calls the alarm (`654F` to `56BB`). Ground sites have two rules that the aircraft code lacks: friendly ones never scan (`5172`) and neutral ones do not raise the alarm (`541A`).
- **Evidence.** All 16 successful checks by aircraft with sensor -1 in the recorded flights were friendly F-15s, A-10s and F-18s. In Vietnam (staged, Q13a on) an A-10 took the alarm from zero and put 15 sites on guard. Neutral C-5s over Qatar did the same (staged).
- **As built.** The fix goes by the aircraft's type. The game gives F-18s (types 8 and 10), F-15s (21) and A-10s (28) to friendly traffic only, and A-6s (24) and C-5s (27) to neutral traffic only (`3E85`-`3FC2`). The home field
  cannot be used: an enemy fighter's can be overwritten with a friendly or neutral one (`6213`).

### D170. Detection without a signal

- **What happens.** `5582` returns the radar's signal: 0 for no radar (sensor 0 or -1), 0 in map squares of strength 0 (`B1A0`, bits 2-3), 0 when the height difference is too steep, and a negative number past the listed range. `63F2` sets it to 0 when a pulse-type aircraft radar points away (`6484`). `650E` and `53DA` then test only signal + EMV `[3D8A]` > 100, so an EMV above 100 is enough by itself. `567F` ends accelerated time on the same sum.
- **Evidence.** Original code, Central Europe, jet over square (8, 10): at EMV 100 none of 21 radar sites detects it, at EMV 101 all 21 do. North Cape: 15 of 15, the farthest at 511 km with a listed 350. Cuba: 13 of 13. The arithmetic puts the reach of any radar at exactly its listed range for EMV 100. At EMV 120 on Regular a head-on SA-5 radar reaches 691 km instead of 350, at 140 it reaches 1,041.
- **Recorded flights.** EMV was above 100 in 1,025 of 171,384 frames, always with the bay open. 28 checks succeeded without a positive signal: 17 aircraft without a radar, 5 aircraft radars pointing away, 4 ground sites just inside their range and 2 just past it. The highest EMV possible is about 148 in the MicroProse jet and 116 in the Lockheed one.
- **Why it is a fault.** The manual (p. 49): "If an incoming signal overlaps your EMV bar, it has detected you." The bar is clamped at 99 (`5078`), and no bar is drawn for a signal of 0 or less (`6432`). 17 of the 20 zero squares contain mountains, which should hide you (p. 74).
- **For the fix.** Require a signal above 0 at `6504`, `53D1` and `5678`. An aircraft without a radar that is not friendly keeps the present test within the visual range of `6559`-`6565` (8 km, 4 at night; manual p. 95). Its distance must be worked out, because `5582` leaves without one and Q13a writes 7FFFh. Scripts: `private/detection1222/anyrange.py`, `reach.py`.

### D171. Awareness survives a landing

- **What happens.** `66F8` starts an aircraft's flight without clearing its awareness `[C18C]`.
- **Evidence.** 2 of 54 recorded take-offs began with an old value, both friendly aircraft.
- **Disposition.** Closed: left as it is (owner, 23 Dec). A crew does not forget the player by landing. In the air the value fades in about two minutes, on the ground it stays.

### D172. A fighter can be given a base it cannot use

- **What happens.** START picks a fighter's base at random (`4CDB`-`4D36`) and gives up after 21 tries, keeping the last pick even if it is a missile site, a friendly base or already taken. Writing the aircraft there also changes that site's record. `66F8` never launches the fighter.
- **Evidence.** Simulated missions with such a fighter: Kuwait 4.4%, Central Europe 3.2%, Korea 0.7%, the others 0.2% or less.
- **For the fix.** When the tries run out, take the next entry with (flags & 0801h) = 1 and no aircraft (`+0Ah` = 0).

### D173. A carrier lifts the jet onto its deck

- **What happens.** Near a carrier the ground height `[C0CE]` becomes 80h at any altitude (`4109`), and `2A98`-`2AAC` raises the jet to it. The touchdown checks are skipped, because they look only at a jet coming from above (`2AFA`).
- **Evidence.** Staged in `strike`: 39 feet above the sea at the stern, 128 feet one frame later, no contact, and it flew on. Script: `gameplay1222/hull.py`.
- **The ship is not solid either (23 Dec).** With only the lift removed, the jet flew through the ship. The game's contact check found nothing at any of 1,020 places in and around the hull, from 10 to 125 feet: its models carry no solid flag. The owner approved a crash, so the fix gives the hull its shape.
- **The shape.** Eight theatres have a carrier (all but Central Europe), and all draw the same ship; Korea, Kuwait, the Middle East and the Persian Gulf have it turned round. What the ship covers both ways, in map cells of 15.6 m from its centre: 4.5 to each side and 26 fore and aft below 112 feet, 7.5 and 30 for the deck's edge above that. The game's landing rectangle is larger (8 by 30, or 12 by 38 in realistic flight), so it could not be used: the jet would have crashed beside the ship.
- **Landings are not affected (23 Dec).** 256 staged approaches in two theatres, both directions, both flight models, each from a fresh start with the fix on and off. All 150 that reached the ship at
  deck height (128 feet) or higher and came down on it are the same, step for step. 90 arrived lower. The original lifted 88 of them aboard; now 74 hit the ship and 14 end
  in the sea. The other two went into the sea either way. Script: `private/deck1223/land.py`.

### D174. A destroyed launcher goes on guiding

- **What happens.** Destroying a site (`73C8`) or aircraft (`72D8`) leaves its tracking mark set, so the check at `71C8`-`7204` still passes and the missile keeps turning after you.
- **Evidence.** Staged ground and air kills; clearing the mark stopped the missile. The manual (p. 79) says a radar missile needs continued tracking. Scripts: `launcher-dos.py`, `launcher-loss.py`, `air-loss.py`.

### D175 to D177. Weapon data that differs from the manual

Every enemy missile and aircraft radar was compared with the manual's pages (pp. 140-172) on 23 December 2026. All four DOS releases have the same data. Everything not listed here agrees, apart from three turning ratings that are one step off (SA-N-5, AA-7, AA-10).

| | Item | Data | Manual | Decision (owner, 23 Dec) |
|---|---|---|---|---|
| D175 | AIM-9W, SA-9 | second-generation heat-seekers (kind 0) | first generation (pp. 140, 141) | fix |
| D176 | SA-2 turning | 4, as the Rapier | "Very poor" (pp. 141, 157); the Rapier is "very good" | fix: 1 |
| D177 | SA-12 range / radar range / radar quality | 125 km / 250 km / 5 | 150 km / 290 km / "good", as the Hawk, which has 6 (pp. 141, 158) | fix |
| D177 | SA-N-4 and SA-N-7 radars | Doppler, pulse | pulse, Doppler (p. 141) | fix |
| D177R | Tu-95 radar | none | very good long-range pulse radars (p. 172) | fix: the SA-11's radar, 200 km, pulse |
| D177R | F-14 as mission target in the Persian Gulf (type 12, chosen at START `4AA2`) | none; the MiG-29 it replaces has 80 km | excellent range, high quality Doppler (p. 165) | fix: the other F-14s' radar, 80 km |
| - | IL-76 radar range | 200 km | "300+ mile" in the theatre pages (pp. 105, 134); its data page (p. 172) gives no figure | leave |

**The SA-12 is certain.** START has its own copy of the missile, radar, aircraft and effectiveness tables, for the briefing. Copy and original agree in every entry but one: START's SA-12 has 150 km, 290 km and quality 6. So the briefing showed one missile and the flight had another, in 473.01 as in 473.04. Script: `private/detection1222/twocopies.py`.

**The weapon chart (p. 139)** was compared again, by script (`private/detection1222/chart139.py`). An earlier version of this page said that only the Rockeyes (D163) and the cannon differ, and that the cannon is lower throughout. Both were wrong:

| Weapon | Game | Chart |
|---|---|---|
| Cannon | planes, missiles, oil 3; towers and buildings, depots, platforms 2; ships 1; hangars 2; nuclear sites and bunkers 1; radars 2 | 4; 4; 3; useless; useless; 2 |
| CBU-72 fuel-air bomb | depots 6, oil 6, missiles 2, radars 2 | useless against all four |
| HARM, Harpoon, Penguin | radars 8, ships 8, ships 6 | 6, 6, 4: no difference, because from 4 up a missile always destroys what it hits (`6FF2`-`700A`) |
| Durandal | runways 8 | 7: it may land a seventh further off |

They are left as they are: they differ both ways, so nothing points to a slip.

**The new radars look forward only.** An aircraft radar sees 69 degrees to each side of the nose (`6452`-`6484`) unless its flag 2 is set, as only the IL-76's is. `check_wave1` flies each aircraft one step with the game's own movement code and puts the jet all round it: seen within the cone about the direction of flight, never outside it. Neither aircraft carries a missile, like the mission's target aircraft in all nine theatres, so they can only raise the alarm.

D110 to D188 come from the [detection audit](detection-audit.md) and the [gameplay audit](gameplay-audit.md). The first also lists suspected bugs, cleared leads and what is
still unchecked. The second compares every one with the [Mac code](gameplay-audit.md#mac-232-comparison). Everything approved is built: Q21 (D144), waves 1 to 3 and SA-14, below. What was left alone, and why, is in the [fix plan](fix-plan.md#left-alone).

### D178. Enemy cannon rounds go the wrong way up or down

- **What happens.** An enemy round's vertical speed is the sine of the fighter's pitch with the sign flipped (`5BA1`-`5BAA`: `neg ax`). The
  fighter's own height changes by the sine of its pitch, not flipped (`603C`-`6045`), and so does a round of the player's (`4830`-`4841`).
  So a fighter diving at you fires over your head, and one climbing at you fires below you. Only a fighter at your own height fires straight.
- **Evidence.** In the running game, a fighter at 12.5 degrees of dive gave its rounds a vertical speed of +96, upwards. With a
  fighter held at six places 100 to 300 cells behind and 500 to 3,000 feet above, 24 passes each, 3,466 of 3,470 rounds went the opposite way to the
  fighter (the other 4 were level) and none hit. With the one instruction skipped all follow the fighter's nose.
- **Why it is a slip.** The game aims the fighter at you to within 5.6 degrees, up and down as well as sideways, before it fires (`5B6F`-`5B7E`). It
  would not do that and then fire the other way. D117 hid it: no round lived long enough to show it. All four DOS releases and Mac 2.3.2 have it (`CODE13:01D8E`).
- **Effect of the fix.** Measured with D117 and D118 on, one fighter starting 200 cells away and then flying itself, 24 passes each at a jet that does not evade:

  | Fighter starts | Green | Regular | Veteran | Elite |
  |---|---|---|---|---|
  | 2,000 feet below, before / after | 0 / 0 of 190 | 0 / 0 of 1 | 0 / 0 of 1 | 0 / 1 of 14 |
  | at your height | 0 / 0 of 190 | 0 / 0 of 6 | 0 / 0 of 5 | 4 / 4 of 6 |
  | 2,000 feet above | 0 / 0 of 190 | 0 / 0 of 6 | 0 / 0 of 5 | 0 / 4 of 4 |

  Worst case, on Regular, with a fighter held exactly behind, above and aimed: 1,027 hits in 3,472 shots instead of none.
- **Enemy rounds on the ground.** The code after the hit tests (`A0F3`-`A1D3`) treats every round that comes down as the player's: it destroys what
  stands there (`73C8`), logs it as the player's and can complete the mission (`7594`). In the original no enemy round lived long enough. In the
  held-fighter runs 264 of 3,472 came down, and 7 destroyed something: two enemy sites and five plain buildings. D117 therefore also makes an
  enemy round that comes down do nothing but raise its dust (`A12D`).
- **In whole missions, D117, D118 and D178 together (24 Dec).** Sixteen missions (nine theatres, half of them air-to-air) from the menus at each level, flown by a robot pilot that flies high, drops flares and
  chaff but does not evade. Nearly every flight ends shot down by missiles.

  | Opponent | Enemy rounds | Hits | Flights hit | Minutes flown, fixes on / off | Missions done, on / off |
  |---|---|---|---|---|---|
  | Green | 329 | 0 | 0 | 430 / not flown | 8 / - |
  | Regular | 267 | 0 | 0 | 248 / not flown | 7 / - |
  | Veteran | 172 | 2 | 1 | 183 / 183 | 5 / 5 |
  | Elite | 180 | 95 | 8 | 135 / 144 | 2 / 2 |

  On Veteran every flight lasts as long as without the fixes, to the second. On Elite eight do, seven are shorter, one is longer; only one is much shorter (447 seconds, 877 without). A cannon hit is
  not fatal by itself: one jet took 33 and flew on until a missile ended it. A pilot who shakes off the missiles would notice the guns more. Levels other than Elite stay as the original felt.

### D179. Held MT-32 chords are never ended

- **What happens.** A note with a negative gap is held into the next one (`[bx+7]`). A single note after it ends the old one first (`02F2`), but a chord (`019A`-`023D`) only starts its own notes and forgets the old ones.
- **Evidence.** The landing music (tune 39) has this chord 6.5 seconds into each round: E, G, E, G for 80 ticks, held, then a chord of six. In the recorded MIDI three of its notes ring for 5.5 seconds, until the tune plays them again. It is the same with D153 on and off. Found on 23 December, while checking D153 for the owner.
- **Disposition.** Closed: left as it is (owner, 23 December 2026, who hears no difference between the versions). No key hangs for good, because the tune plays the notes again. Ending them would make the tune drier still.

### D180. Some infrared missiles light the radar lamp

- **What happens.** `6A77` lights the RAD lamp unless the missile's seeker kind is 0. First-generation infrared missiles are kind -1 (SA-N-5, AA-2, and the infrared AA-6, AA-7 and AA-9), so they light RAD and IR together. The F3 map (`8D45`) does treat -1 as infrared.
- **Evidence.** Each type was put behind the jet in the running game: those five lit both lamps, the kind 0 missiles only IR, the radar missiles only RAD. The manual calls the lamps the only indication of what kind of missile is coming, and the wrong one invites chaff instead of flares.
- **Doubt.** None: the game's own F3 map treats the same missiles as infrared. The Mac has the same fault (`13:04370`-`04372`).
- **Fix.** `--fix D180`, on by default: infrared means kind 0 or below (`6A7B`). Found in the [second read](gameplay-audit.md#second-read).

### D181. A target exactly north gets no guidance

- **What happens.** `6AAD` takes a bearing of 0 to mean "no target". Bearing 0 is also due north, so a weapon in the same map column as its target, south of it, is not steered. Your guided weapons and missiles coming at you are both affected. The next test (`6AB6`) already asks whether there is a target.
- **Evidence.** A Maverick released 700 cells due south of its target passed over it at 8,000 feet; the same shot from one cell to the side hit.
- **Doubt.** None: the test right after it asks the same question properly. The Mac has the same fault (`13:043B6`).
- **Fix.** `--fix D181`, on by default: the bearing test is left out (`6AB1`).

### D182. The G readout shows eighths as tenths

- **What happens.** The load factor is kept in sixteenths. `25FC`-`2606` halves the remainder and prints it after the point, so the digit runs from 0 to 7. The minus sign is also lost between 0 and -1 G.
- **Evidence.** In recorded flights 15/16 G shows as "0.7G", 46/16 (2.88) as "2.7G" and 62/16 (3.88) as "3.7G"; 8 and 9 never appear.
- **Doubt.** None that the number shown is wrong. Halving the remainder may have been a deliberate shortcut to save a multiplication. The Mac does the same (`12:02E42`-`02E46`).
- **Fix.** `--fix D182`, on by default: real tenths, cut off rather than rounded (`2600`), and the minus sign kept between 0 and -1 (`25E6`). Only the text changes.

### D183. A supply beacon recolours the detection ring

- **What happens.** The ring and label around whoever detected you take their colour from `[98A2]`, set once per detection. While the "Radio Beacon" label is shown, `B019` stores its own green there in every picture.
- **Evidence.** In the supply mission a detection's colour 2Ah became 0Ah in 5 of 5 pictures within range of the beacon, and stayed 2Ah out of range.
- **Which colour is right.** The manual: the arcs on the map and the HUD have the colours of the EMV gauge, "so that you can easily locate the radar that has detected you": red, pink (faintly detected) or yellow (fully) for a ground radar, light blue or white for an aircraft. The code sets the same: 2Ah, 29h from strength 50 and 11h from 100 (`52D6`-`52F8`), 0Bh and 0Fh (`64A7`-`64BB`). Green is none of them.
- **Doubt.** None: the colour changed only with a beacon nearby, never with who saw the jet. It is cosmetic. The Mac has the same fault (`10:02834`-`0283C`).
- **Fix.** `--fix D183`, on by default: the beacon leaves `[98A2]` alone (`B01A`), and a marker's label is written in the colour it was given (`B554`). The two other callers give it `[98A2]` anyway.

### D184. The landing picture always shows the takeoff sky

- **What happens.** END holds three skies for this picture: the painted dawn or dusk (`1396`), day (`1336`) and night (`13F6`). `372F` was meant to mix them by the length of the flight, complete after an hour on
  the game's clock (1,800 units of two seconds, which is 30 minutes of flying). It looks for the landing in the event log and finds the takeoff, which has the same code and always comes first. So no time ever passes.
- **Evidence.** Five recorded flights of up to 27 minutes: the search stopped at the takeoff every time and the painted sky was shown. With only the search put right the sky turns lime green, beige, or red, blue and cyan,
  because the sum behind it is wrong three ways: it divides by the time where it should multiply, leaves out the starting colour, and uses one target colour for all 32.
- **Doubt.** None that it was meant to change: the tables, the hour and the sum have no other use. How it should look is inferred from the same three tables.
- **Fix.** `--fix D184`, on by default (approved by the owner, 23 December 2026): `3781` takes the log's last entry, which the end of a flight always writes, and mixes the program's own tables. If the
  [realistic lighting](roadmap.md) is built, this picture must follow it.

### D185. A radar that is off for repairs is missing from the briefing

- **What happens.** `40F0` marks up to two radars a mission "Believed to be under repair". One marked radar in three is switched off for the whole mission. For that one `4221` also clears the radar type, and the
  briefing map shows only sites with a type (or an airbase). So the note appears only on radars that work, and the one that is off is not on the map at all.
- **Evidence.** About 25 generated missions. In the flight the switched-off radar stands there intact and its dish turns (48 of 48 pictures equal to a working one), but it never searches, shows on no
  instrument, and cannot be locked.
- **Doubt.** Some about the intent: leaving it off the map could have been meant. But the note is then never true. The Mac has the same code (`02:03786`-`0380E`).
- **Fix.** `--fix D185`, on by default (approved by the owner, 23 December 2026): the type is kept (`4221`) and cleared when the mission is handed to the flight (`5625`). The flight itself does not change.

### D186. A damaged jet stops shaking above 500 feet

- **What happens.** The jet shakes from turbulence near the ground, from the gear above 200 knots, and from flight control damage, all added up. Turbulence is (500 - height) x speed (`22C6`-`22D6`): above 500 feet it goes
  below zero and cancels the other two. The easiest landing setting leaves turbulence out, so only there does the shaking last at every height.
- **Evidence.** Roll per step at 420 knots with heavy damage: 44 at 200 feet, 26 at 600, 8 at 1,000, 0 from 2,000 up; on the easiest setting 31 at every height. The shaking is the only effect flight control
  damage has, and the manual (page 51) names no height: it "makes the F-117A more difficult to control".
- **Doubt.** None. The Mac has the same sum (`12:02918`).
- **Fix.** `--fix D186`, on by default (approved by the owner, 23 December 2026): turbulence stops at 0 (`22D6`).

### D187. Ground targets raise the alarm on the easy levels only

- **What happens.** When a ground target is destroyed, `7586` asks for the level and raises the full alarm at the jet's position only on Green and Regular. On Veteran and Elite the enemy does not react to a bombed target.
- **Evidence.** Bombed targets raised it 6 of 6 times on the two easy levels. On the two hard ones 1 of 6, and that one came from a radar that saw the jet. The manual names no level: "when you destroy the target, the enemy will
  certainly be alerted" (page 24), and destroying radar sites "may draw off enemy interceptors" (page 97).
- **Doubt.** Real: every DOS version and the Mac (`13:0520C`) have the same test, so it may have been a choice. The owner decided: people near a ground target would report the attack. Veteran and Elite become harder.
- **What it covers.** Every ground installation, target or not and friend or enemy, destroyed by bomb, missile or cannon (`73C8`, called from `6DD6`, `700F` and `A1B7`). For a missile hit `701E` then moves the mark to the
  place that was hit and starts the same 250 seconds on every level, so there the fix only adds the more watchful radars. For bombs and the cannon it adds the whole alarm, at the jet's position.
- **Aircraft kills stay silent, on purpose.** Nothing raises an alarm for them on any level. The alarm marks the jet's place, and the target's two escorts do not know it until they see the jet: the manual says "if the fighter
  escorts get a visual ID on your plane" (page 96). The scoring fits (END `3021`): being identified by an aircraft costs 20 points in a cold war and 12 in a limited one, shooting that aircraft down gives them back, and
  shooting down one that has not identified you costs only 2 in a cold war and earns points otherwise. The owner agreed on 24 December 2026: no alarm for air kills is intended gameplay.
- **Fix.** `--fix D187`, on by default (approved by the owner, 23 December 2026): the test of the level is skipped (`758B`). While a decoy is out, the alarm marks the decoy's place, as on the easy levels.

### D188. Spelling mistakes in the game's texts

- **What happens.** START: "decription" (a help line of the briefing), "photograhped", "sabatoged", "surveilance", "replinishmet", "weaponand" (orders), "that analyst can", "a a surprise", "of the the report", "against against".
  END: "achievment" (promotion), "lieuteneant", "ehough" and "Schwarzkoff" (closing remarks).
- **Evidence.** The texts themselves, and the real screens before and after for all fourteen: eight mission briefings, the help line, a weapon's help, a promotion and three closing remarks.
- **Doubt.** None.
- **Fix.** `--fix D188`, on by default (approved by the owner, 24 December 2026): START and END break a text into lines with the same routine, and the line is corrected after it is copied, before it is measured
  (START `382B`, END `1B2A`). If the correction makes the line too wide, its last word goes to the next line (START `383E`, END `1B3D`): with a long pilot name "achievement" ran over the edge.
  The text in memory stays as it is.

### D189. Hangars are painted over the jet in front of them

- **What happens.** In the outside views (Shift+F1 to F6) a hangar, a tower or another building that stands behind your jet is painted over it. The owner saw it on 24 December 2026 in Shift+F3 after takeoff.
- **Evidence.** The game paints from far to near and sorts by distance. It places aircraft and weapons at 2, 4 or 8 times their real size and distance to keep fine positions (`BB0D`), and sorts by that
  distance (`E2B6`): the jet counts as at least twice as far away as it is. The original shows it in the same place as our Enhanced.
- **Doubt.** None.
- **Disposition.** Closed: left as it is (owner, 24 December 2026). Original and Enhanced keep the original's drawing, faults included. Remastered sorts by true depth and never had this one.
  A fix built that morning (`BC59`) was taken out the same day; no release had it. `--fix D189` in an old log or command line is accepted and does nothing.

### D190. The parachute's cable shows with the parachute stowed

- **What happens.** With the gear down, a thin bar stretches from the jet's tail to the place where the braking parachute would be.
- **Evidence.** In the jet's model with its gear down (33 in STFLT.3DX) faces 4Eh and 4Fh draw the cable without a condition. Every piece of the parachute itself (model 35) has the condition "parachute out".
- **Doubt.** None: the cable leads to a parachute that is not there.
- **Fix.** `--fix D190`, on by default (24 December 2026): the two faces get the parachute's own condition (12 bytes of the loaded data). With the parachute out nothing changes: seen from 12 angles, in and out, in Enhanced and Remastered.

### D191. The right aileron is painted over

- **What happens.** From above, the left wing of your jet has a lighter strip and an aileron along its rear edge. The right wing is one plain dark shape. In Remastered the hidden aileron showed through as a broken line along the edge.
- **Evidence.** In both of the jet's models in STFLT.3DX (31, gear up, whose data model 24 shares, and 33, gear down) face 1 paints the top of the two wings: the left wing's sheet (colour 9Eh), then both strips (9Ch) and both ailerons (9Bh). The right wing's sheet is a face of its own (5) in the same plane, painted later, so it covers its strip and its aileron completely. The model holds both ailerons, the same size on both sides.
- **Doubt.** None: a part that is in the model and can never be seen.
- **Fix.** `--fix D191`, on by default (24 December 2026): the two faces trade their paint (8 bytes of the loaded data), so the right wing's sheet comes first, as the left one's does.

### D192. The radar of a destroyed tower stays in the air

- **What happens.** In Libya (8 towers) and the Persian Gulf (21) every control tower has a turning radar panel above its roof. Destroy the tower and a wreck takes its place, but the panel stays where it was and goes on turning in the empty air.
- **Evidence.** The panel is an object of its own (model 73 in LB.3DX, 83 in PG.3DX), placed at height 72; the tower's roof is at 64. A hit changes only the record of the object that was struck (`74BE` to `7549`, `0F3D`): the tower becomes model 74 or 88 (24 or 48 high).
  The panel is plain scenery (class 0): nothing can hit it and it has no destroyed state. Seen in Enhanced and Remastered after writing the bytes such a hit writes for the tower at Libya's home base.
- **The panel does nothing else.** It is in no list of radars that can see you. The other seven theatres have no radar on their towers; some have a mast that belongs to the tower's own model and goes with it. The same panel stands on the aircraft carriers, four times as large, as the whole ship is.
- **Its size.** The panel is 28 wide and 8 high everywhere; the roof under it is 48 wide in Libya and 32 in the Persian Gulf. Its two end posts and two lights are never thinner than one pixel of the original, so from the runway it looks half as wide again as from close by, in the game's own drawing and in Remastered alike.
- **Doubt.** None about the panel. How often a player destroys a tower in these two theatres is not known.
- **Aircraft carriers have the same fault** (found 24 December 2026, while the fix was built). The bridge and the radar of each of the ten carriers, in every theatre but Central Europe, are objects of their own above the hull (32 and 64 up, in units four times as large).
  Destroy the ship and the wreck takes the hull's place only. All ten are American, so on your side.
- **Fix.** `--fix D192`, on by default (owner, 24 December 2026: "Fix it"). While the game draws the map's scenery it passes over an object that stands on a destroyed one (`E2B6`, on the scene walk's own call; Remastered chooses its scenery by the same rule in `rerun.c`).
  "Stands on" means: in the same map tile, at most 100 above the ground, and at most 100 to the side of an object on the ground. Over all 3,360 objects in the nine theatres' tiles, 38 of them above the ground, this finds the radars of the 29 towers and the bridge and radar of the ten carriers, and nothing else.
  An object that was hit but keeps its own model keeps what stands on it. Aircraft, missiles and parachutes are placed by another routine and are never left out.

### D193. Some models paint a far part over a near one

- **What happens.** From some directions part of a model is painted over a part that is nearer. The clearest cases, with the largest wrong area in pixels of the original's 320 x 200 picture:
  the control tower of Central Europe (18 of them; its platform covers the shaft, so the cabin seems to float; 1,683 pixels, 20 of 48 directions), the control tower of Libya (8; the roof covers the windows on one side; 1,524, 9 of 48),
  a building at a Kuwait chemical plant (4; 675, 11 of 48), a large building in Korea (41; a dark patch on its roof; 636, 11 of 48), the missile launchers of Vietnam (112; the missile and a fin cover the launcher; 426, 45 of 48),
  and a six-sided shelter among the mission targets (model 36 in PHOTO.3DX; the wall behind covers its front; 3,293, 40 of 48; which missions use it is not known).
- **Evidence.** All 988 shapes in the eleven model files were drawn twice from 48 to 60 directions, once in the order the file gives and once by true distance. Every suspect that stands in the game world was then looked at there, in Enhanced and Remastered: those above are wrong in Enhanced and right in Remastered (the shelter was put in the place of another object to see it).
  The others differ by a few pixels or not at all: towers and a hangar in Kuwait, a carrier's radar mast (North Cape), a mast in Cuba, a crate in Libya, and the fins of bombs and missiles.
- **Also checked, nothing found:** open outlines, missing corners, faces without area, and parts present on one side of an aircraft, ship or building only (the jet's right aileron is [D191](#d191-the-right-aileron-is-painted-over)).
- **Doubt.** None that the order is wrong. The game sorts a model's faces with a fixed plan stored in the file, so such mistakes come from the tool that made it.
- **Disposition.** Closed: left as it is (owner, 24 December 2026). Original and Enhanced keep the original's drawing. Remastered draws by true distance and shows all of them correctly.

### D194. Wrecks are painted as if they lay flat

- **What happens.** An aircraft that stands or flies behind the wreck of a destroyed building or ship is painted over it. The owner saw it on 24 December 2026 at the control tower of Libya's home base: the parked jet behind the wreck stood on top of it.
- **Evidence.** Every model has a class byte in the theatre's .WLD file. With bit 7 set the game sorts the object by distance (`E2B6`, `DB3C`); without it the object is painted at once, together with the ground, and everything sorted goes over it.
  The tower has the bit (class 83h), its wreck does not (00h). The wreck is not flat: model 74 in LB.3DX is a stump 24 high with leaning walls; the tower is 64 high.
  Each theatre has one wreck for land targets and one for ships (the first two bytes of its .WLD file). None of the 18 has the bit, and all have height: 12 to 32 on land, 48 for ships.
- **Doubt.** None about the order. Whether the makers left the bit out on purpose, to save time, is not known.
- **Disposition.** Closed: left as it is (owner's rule of 24 December 2026). Original and Enhanced keep the original's drawing. Remastered draws by true distance: the wreck hides what is behind it.

### D195. A fuel leak lights the FIRE warning lamp instead of FUEL

- **What happens.** When enemy fire holes the fuel tank (bit `20h` of `[0x3664]`, deducted every frame at VGAME `0x2530`), the cockpit's **FIRE** lamp lights up instead of **FUEL**, and the painted **FUEL** lamp beside it can never light at all.
- **Evidence.** The cockpit panel `256PIT.PIC` paints a 3x3 warning grid (`MW`, `ENG`, `FC`; `JAM`, `FIRE`, `FUEL`; `BD`, `AV`, plus a blank ninth cell), and VGAME's element table at `DS:4708` defines all nine `18 x 8` rectangles — including element 9 at `(24, 127)` for `FIRE` and element 10 at `(44, 127)` for `FUEL`. In the lamp table at `DS:3F30`, lamp `0Fh` (`DS:3F8A`, driven by bit `20h` in `0x83E9`) names element 9 instead of element 10, leaving element 10 unreferenced. Confirmed in two staged hidden flights (`H5`, `H6`).
- **The eighth damage roll is left alone.** `0x761A` picks `rnd(8)` (`0..7`), and `DS:3F30` has an eighth entry (`11h`) pointing at the blank ninth cell (element 13, `44, 137`), while `0x83E9` loops only `0..6` and no flight routine tests bit `80h`. The manual (PDF 53) attributes `FIRE` to fire-control damage, an eighth system that was never finished. Inventing an effect for bit `80h` or changing `rnd(8)` to `rnd(7)` would alter gameplay odds and random-number streams, so bit `80h` stays inert.
- **Doubt.** None for the `FUEL` lamp: its exact `18 x 8` rectangle is already in `DS:4708` (`4780h`) and bit `20h` is the fuel leak.
- **Fix.** `--fix D195`, on by default (owner, 26 December 2026): as VGAME starts (`0x0027`), word `DS:3F8A` is changed from `9` to `10` if it holds `9`.

### D196. Four weapon names are misspelled in part of the game

- **What happens.** START (`DS:A48E`) and END (`DS:123A`) call the infrared Maverick **"AGM-650 MAVERICK"** / **"AGM-650 Maverick"**, while VGAME (`DS:3712`) rightly calls it **"AGM-65D"** (`D` misread as `0`; the manual's screenshot on PDF 36 and HUD drawing on PDF 43 repeat START's `"AGM-650"`). Conversely, VGAME calls the Harpoon **"AGM-86A"** (`DS:36F8`; `AGM-86` is the Boeing air-launched cruise missile) and the incendiary bomb **"Fireeye"** (`DS:37D2`), whereas START, END and the manual's weapon tables (PDF 139–141, 151, 155) rightly print **"AGM-84A"** and **"MK 122 FIREYE"** / **"MK 122 Fireye"**. VGAME also has **"ISC B-1"** (`DS:3816`) for the minelets that START and END call **"ISCB-1"**; the manual prints both (PDF 36; PDF 139 and 154).
- **What a player sees.** "AGM-650" in the armoury and the debriefing, and "FIREEYE" in flight. The flight never shows "AGM-86A" or "ISC B-1": its weapon records (`DS:3690`, 26 bytes each) hold a designation and, 10 bytes on, a name, and its code reads only the name. In two hidden flights that differed only in the designations, overwritten in one of them, all 33 pictures of the HUD, the weapons display and the bay were the same; with the names overwritten instead, all 33 differed.
- **Doubt.** None: the game's own three executables contradict each other on all four names, and the real designations are AGM-65D, AGM-84A, Mk 122 Fireye and ISCB-1 ([sources](manual-errata.md#where-some-of-these-came-from)).
- **Fix.** `--fix D196`, on by default (owner, 26 December 2026): corrected in memory inside each program's existing fixed-width or equal-length string slot as the program starts (VGAME `0x002D`, START `0x0013`, END `0x0010`), shifting no offsets. The minelets were added later the same day (owner: "ISCB-1 is real. Look online.", then "Yes, fix all of these."). Correcting the two designations that are never shown changes nothing on the screen; it only makes the three programs agree.

### D197. Fourteen towns are misspelled on the maps

- **What happens.** The names in the theatres' `.WLD` files have plain slips, seen on the briefing map, in the orders, in flight and in the debriefing.

  | Map | As shipped | Corrected |
  |---|---|---|
  | Central Europe | Stupsk, Grossenhaim, Konmarno, Neuberg, Poznam, Kaiserlautern, Bruno | Slupsk, Grossenhain, Komarno, Neuburg, Poznan, Kaiserslautern, Brno |
  | North Cape | Kildenstroy, Sodanklya, Alakurtii | Kildinstroy, Sodankyla, Alakurtti |
  | Persian Gulf | Bandar Khomenyi, Oaysumah | Bandar Khomeini, Qaysumah |
  | Cuba | Cunapua | Cunagua |
  | Vietnam | Pnom Penh | Phnom Penh |
- **Evidence.** Each town was compared with the place it marks: their places on the maps lie 18 to 102 km from the real towns, about the error of the maps themselves (cities whose names are right are up to 112 km off). The manual spells Kaiserslautern, Brno, Cunagua and Phnom Penh (PDF 128) correctly, and shares nine of the slips.
- **Doubt.** None for these. Older or other spellings of real names are not slips and stay: Strassburg, Udorn, Tadmur, Halab, Ruweiss, Huffuf, Nahodka and others. Wittenburg stays too: a town of that name exists in Mecklenburg, and the place on the map is nearer to it than to Wittenberg.
- **Fix.** `--fix D197`, on by default (owner, 26 December 2026: "The one that seems worth fixing maybe is 6?"). START reads all the names of a map at once (`54BB`) and hands them to the flight and the debriefing, so they are corrected there, at `7D71`, the next routine it calls. Three names change length, so the names after them move up or down and the table of their addresses (`DC70`) is made again. No map comes near the end of its space. The files on disk are not changed.

### D198. Four theatres are paid with numbers from another table

- **What happens.** The manual says that you are "rewarded more lavishly" in the more dangerous theatres (PDF 32), and the debriefing does multiply a mission's score by a number for its theatre. That table has five numbers, but there are nine theatres. The Middle East, Desert Storm, Cuba and Korea read past its end, into the table for the mission type. The same mission is worth less in Korea, one of the most dangerous theatres, than in the Persian Gulf.
- **Evidence.** END `0x3531` multiplies the score by the word at `DS:0E68 + 2 x theatre` and divides by 8. The next step, `0x3556`, does the same with the mission type and `DS:0E72`, so the first table can hold five words: 8, 10, 12, 13, 8. The theatres are numbered Libya, Persian Gulf, North Cape, Central Europe, Vietnam, Middle East, Desert Storm, Cuba, Korea. One recorded mission was flown to its debriefing nine times with only the theatre's number changed:

  | | Libya | Persian Gulf | North Cape | Central Europe | Vietnam | Middle East | Desert Storm | Cuba | Korea |
  |---|---|---|---|---|---|---|---|---|---|
  | Risk the game gives the theatre | 0 | 2 | 5 | 6 | 3 | 3 | 4 | 2 | 5 |
  | Multiplier used, in eighths | 8 | 10 | 12 | 13 | 8 | 8 | 9 | 8 | 9 |
  | Score of the same mission | 243 | 303 | 365 | 396 | 243 | 243 | 273 | 243 | 273 |
- **The menus' table has all nine.** START adds up a mission's risk from the same fields of the pilot's record (`0x02C5`), and its table for the theatre (`DS:0060`) has nine numbers, the ones in the first row above. So the theatres are nine to the menus and five to the debriefing.
- **Vietnam.** It is the fifth, so 8 is its own number, but it is the number of Libya, which the manual calls "a relatively easy situation" (PDF 32). It calls Vietnam "a very dangerous arena" (PDF 33), and the game's risk for it is 3 against Libya's 0.
- **Doubt.** Reading past the end is certain, and so is that Vietnam pays no more than the easiest theatre; why it does is not known. The numbers the authors would have used are not known either: MicroProse's Macintosh releases 2.1.0 and 2.3.2 have the same five numbers and the same mistake (`CODE 7`, checked 26 Dec 2026), and nothing was found online.
- **Fix.** `--fix D198`, on by default (owner, 26 December 2026: "Yes, fix all of these."). The five newer theatres get the number that the game's own scale gives for their risk: Vietnam, the Middle East and Desert Storm 11, Cuba 10, Korea 12. The first four theatres pay 8, 10, 12 and 13 for risks of 0, 2, 5 and 6, and the opponents' quality 8, 11, 14 and 17 for 0, 3, 5 and 8. Scores there rise by 22% to 38%, so promotions and medals come sooner. Set at END `0x354B`, after the game has read its own number.

### D199. A wreck has white walls in the Macintosh graphics

- **What happens.** With *Mac graphics* on, in Original and Enhanced, some buildings in Central Europe leave a patch of scorched earth with
  bright white pieces of wall. The owner, 29 December 2026: "Bright white seems wrong for scorched earth. Verify and investigate."
- **Evidence.** Both releases paint those walls with colour number 0 of the models; the files with the models are the same byte for byte. On DOS
  number 0 is black. A Macintosh keeps number 0 of its screen white and has its black at 255, and the program's four tables from the models'
  numbers to the screen's (`EE46`, `F246`, `F046`, `EC46`) turn 0 into 0. They were adapted elsewhere: 0Dh, the flickering
  colour of fires, became 0Fh, which flickers on the Macintosh.
- **What else has number 0.** Of the 989 models in the eleven files, one has surfaces with it: this wreck (49h in `CE.3DX`). Six have one or two short
  lines with it: the same wreck, a pole in the North Cape (20h), and four aircraft (`CU.3DX` 4Ch, `NC.3DX` 4Dh, `STFLT.3DX` 13h, `PHOTO.3DX` 20h). DOS draws
  them black too. White things have other numbers.
- **Doubt.** None that it differs from DOS. Whether MicroProse saw it is not known.
- **Fix.** `--fix D199`, on by default (owner, 29 December 2026: "Ok, make it an optional fix that defaults to on, right?"): number 0 becomes
  the Macintosh's plain black (`00FF`, which its shading by light leaves alone) in the four tables. Nothing in the DOS program changes, and without Macintosh graphics there is nothing to see. Remastered
  paints its own world, where the walls were always black; there it only matters in the cockpit's camera picture.

### D200. Due west is read as due east

- **What happens.** While you turn through west, the compass sometimes shows east for one step (an eighth of a second), and in that step
  the jet moves back east by one step's distance. Mostly it then flies on as before. In about one case of eight it does not: the jet has
  turned right round, the world ahead is another one, and you fly east.
- **Evidence.** VGAME `2CB9` turns the jet's rotation matrix into heading, pitch and bank. The arc routines give an angle between north and
  south on the east side only; `2D43`-`2D51` turns it over to the west when the east-west part `[2D98]` is negative and the north-south part
  `[2DA4]` is above zero, and another test covers `[2DA4]` below zero. When `[2DA4]` is exactly 0 neither test applies, and C000h (west)
  stays 4000h (east). `1EB0` then moves the jet by the sine and cosine of that heading. The matrix is still right, so the next step
  is right again. But after every eighth turn of the matrix (`2C87`) the game makes it anew from the three angles; when that falls into the same
  step, the wrong heading becomes the real one.
- **How often.** Flown on 30 December 2026 in the running game, with nothing changed in it and the arrow keys as the only control: 22 flights, 873 passes through west. 15 times the heading
  was wrong for one step and twice the jet stayed turned round. One step each: heading 269.8, **90.0**, 270.2 degrees; position +73h east instead of -73h; the target's range 18.0, **18.1**, 18.0 km.
  Turned round for good: 270.2, **90.0**, 89.8, 89.7 degrees and on. The routine alone, started from 63 turning states of the recorded flights with every heading near west, gives
  7% of the passes on average and 19% at most; it depends on how fast you turn and pitch.
- **The bank has the same gap.** A bank of exactly 90 degrees to the left reads as 90 to the right (`[2D9C]` = 0 and `[2D9A]` below zero, `2D92`-`2DCB`).
  Seen by running the routine, not in play.
- **Enhanced and Remastered.** They draw pictures between the steps and follow the wrong heading out and back: in Enhanced the compass runs through
  a full circle within a quarter of a second. The outside views were not looked at in these modes.
- **The Macintosh** asks for the zero first (`12:039AE`-`03BF0`) and also refuses such jumps ([M22](mac-audit.md#rules-that-differ)), so MicroProse corrected it there.
- **Searched for the same mistake (30 Dec 2026, by reading).** The missing zero test is in `2CB9` only, three times: the heading, the bank, and the heading when the jet points straight up or down.
  The game's other routines that turn two sides into an angle, VGAME `C702` and START `5743`, ask for the zero first. A fourth, `1452:0063`, is used only by `1452:04D9`, which nothing calls.
- **Fixed on 30 December 2026** with `--fix D200`, on by default (owner). At `2E1F`, where all ways through `2CB9` meet, a heading or a bank whose part is exactly 0 on the left side is turned over,
  as the Macintosh does. The third place, the jet straight up or down, is left alone: both versions use the same rule there, and it is wrong in more ways than this one
  ([D205](#d205-straight-up-or-down-the-jet-can-turn-to-another-direction)).
- **Checked in the running game.** Thirteen of the recorded flights again: without the fix 17 wrong headings in 586 passes through west, with it none in 386.
  (The passes are fewer because a flight that is no longer turned round goes elsewhere, and its recorded keys then no longer fit.)

### D201. Key West is missing from the moving map

- **What happens.** Flying home to Key West (Cuba), the moving map shows a bright blue ring of shallow water, two grey town blocks and the base's red mark, but no land:
  inside the ring the map has the colour of the open sea. Out of the window the island is there, dark green with its lights.
- **Evidence.** Seen in a player's video (30 December 2026) and drawn again by the original code with the jet moved there, at map zooms 2 to 4. Cuba and Florida are green in the same pictures.
- **Why.** Models name their colours by a number that a table turns into what is painted. The view has three such tables (`DS:7F90`, `8190`, `8390`), the map its own (`DS:7D90`).
  Land is number 32h: "leave the ground as it is" in the view, colour 4 (green) on the map. The island (Cuba's model 0) uses number 22h, which in the view turns the sea back into ground
  (`FE7F`), but which the map's table paints in colour 2 (`FF02`), the very colour of the sea, 31h.
- **How often.** Once: only this model uses 22h, in one place (map position 304, 464 km).
- **Searched for the same mistake (30 Dec 2026).** Every scenery model of all nine theatres, at all four levels, was checked for colours that are land in the view and sea on the map. This island is the only one.
  The table itself is right for the sister number 26h, used at North Cape and in the Persian Gulf: the map paints it like the land it stands for (`FF06`). So 22h is a slip, not a rule.
- **Fixed on 30 December 2026** with `--fix D201`, on by default (owner): one word, `[7DD4]` = `FF04`, set as the flight program starts (`0030`).
  Checked in the player's own recording: at the same moment of the flight home (18:47:16) the island under the jet is sea blue without the fix and green with it; nothing else in the picture changes.
- **One corner differs.** At the western tip a triangle 4 km wide is land on the map and shallow water from the cockpit: the files paint land over shallows there, and out of the window that leaves the shallow colour. The original does the same.
- **At wider zooms the island was not drawn at all,** with or without this fix: see [D221](#d221-the-wide-zooms-of-the-map-lack-islands-and-shallow-water).

### D202. A MiG-29 hunting you rolls over and over

- **What happens.** A MiG-29 keeps rolling to the right, one turn in about 13 seconds, for minutes on end, with nobody near it.
- **Evidence.** Seen by the owner in a player's video (30 December 2026): a MiG-29 44 km behind the jet, not shot at, climbing steeply and rolling. The original routine
  `5852`, run alone from a captured flight (no player near, 6 minutes a run), with the enemy alarmed and aircraft within 24 km of the place where the player was last seen: MiG-29s
  made up to 12 turns at 15 steps a second and up to 18 at 10 steps, all to the right. MiG-23 and F-14 records made up to 3 and 9, the MiG-25 fewer than 2. On patrol, with no
  alarm, 36 MiG-29s over 10 minutes made none.
- **Where they hunt.** An alarmed aircraft flies to the place where you were last seen (`[B2CC]`, `[B786]`) or, while a decoy is out (`[39E0]`), to the decoy (`63B4`-`63E7`). Within 400h map units
  (16 km) of it it starts its dogfight manoeuvres (`5C06`), whether or not you are there.
- **Why it rolls.** Beyond 90 degrees of bank it is told to level out (`5D1A`-`5D33`), and the change is held to the type's limit by `C67A`. That routine
  takes a value of -90 degrees or less for one that has wrapped round and answers with the upper limit (`C68F`-`C692`), so an aircraft banked past 90 degrees to the right is
  turned further right, through upside down, instead of back. To the left it works. It needs a bank past 90 degrees: the MiG-29's limit is 112, among the highest; the others get there only by pulling over the top.
- **Seen step by step.** Bank 45E6h, wanted 0, change asked -45E6h, change given +500h, and so on to 7FFFh and round.
- **The same helper** gives the fuel bar its wrong full reading ([D143](#d143-the-fuel-bar-is-full-when-fuel-is-nearly-gone)) and sends aircraft the wrong way round
  ([D203](#d203-aircraft-turn-right-for-a-goal-on-their-left), with the list of every place that uses it).
- **Fixed on 30 December 2026** with `--fix D202`, on by default (owner). At `5DC6` the change towards level, or towards a bank to the right, is held by an ordinary limit. It is reckoned without
  wrapping, so an aircraft always rolls back through level and never on through upside down.
- **Checked in the player's own recording.** It was replayed twice, the second time with the fix switched on a minute before the MiG-29 starts to roll. Without it the MiG makes four rolling spells of 1.5, 3.3, 2.0 and 1.0 turns within
  four and a half minutes; with it none.

### D203. Aircraft turn right for a goal on their left

- **What happens.** An aircraft that should turn left by more than 45 degrees turns right instead and goes the long way round. A MiG-23 with its goal 50 degrees to the left turns
  302 degrees to the right, which takes 40 seconds; with the goal 50 degrees to the right it needs 9. Up to 45 degrees both sides work.
- **Evidence.** Found on 30 December 2026 while looking for more places with D202's mistake. The original routine `5852`, run alone from a captured flight at 15 steps a second, on patrol
  towards a field, goals from 150 degrees left to 150 right. MiG-23, MiG-25, MiG-29 and F-14, all flying level, turned right for every goal of 50 degrees or more to the left.
  Already banked slightly left, the MiG-29 and the Su-27 turned left correctly for 50, 60 and 80 degrees, but not for 100 and 150; the MiG-23 was wrong every time.
- **In whole flights.** Every computer-flown aircraft was watched at every step of 13 recorded flights, with nothing changed in the game. With the goal 50 to 170 degrees on the left they turned right for
  933 seconds and left for 72; with the goal on the right, right for 2,827 and left for 20. In a player's own flight of 34 minutes: right for 117 seconds, left for none. (Fighters that are told to
  hold in a circle, `5D63`, because enough others are already on you, always circle to the right. That is a rule, not this fault, and is not counted.)
- **Why.** The limiter `C67A` answers a value of -90 degrees or less with the upper limit instead of the lower. The turn passes through it three times: the heading error, held to 45 degrees
  (`5D47`, wrong from 90 degrees left); twice that as the bank wanted, held to the type's limit (`5D9E`: exactly -90 from 45 degrees left on, wrong for every type whose limit is
  67 degrees or less); and the change of bank (`5DC6`, wrong for the others unless they are banked left already).
- **Where it matters.** Patrols and hunters farther than 400h map units (16 km) from their goal steer this way. Inside that distance the dogfight table decides, and its left turns of 90 degrees of bank
  (35 of 192 entries) pass through `5D9E` and `5DC6` too.
- **Every place that uses `C67A`** (52 calls) was read, not run: only `5852` (this, and D202) and the fuel bar (D143) can hand it a value of -90 degrees (-16384) or less in a way that shows. The throttle, needles, bars,
  ammunition and sounds stay far from it. For the map's centre (`84B4`, `84F5`) the odd rule is right: there such a value really is a large one that wrapped. The four calls that steer missiles
  (`6AE4`, `6AFF`, `6BA9`, `6BC3`) look safe because a weapon steers only while its target is near its nose.
- **Fixed on 30 December 2026** with `--fix D203`, on by default (owner): the heading error (`5D47`), the bank wanted (`5D9E`) and the change to a bank on the left (`5DC3`) are held by an ordinary limit.
  In the player's flight the turns to the wrong side fell from 117 seconds to none. In the 13 flights: from 933 to 46 seconds, the moments in which an aircraft rolls from one side to the other, and wrong turns of more than four seconds from 83 to none.
- **How much harder is it?** Twenty missions were flown twice by pilots that steer by what they see, with every other default fix on. Ten air-to-air missions: the jet was lost in all 20 flights, after 1,197 seconds
  on average without D200 to D204 and 1,126 with them. Ten strike missions: it survived all 20. So fighters come a little sooner; the balance is much the same.

### D204. Radar dishes turn by the picture, not by time

- **What happens.** A turning radar dish moves on by a fixed angle, 33.75 degrees, for every picture the game draws. On a 386DX-33 (5.5 pictures a second) that is 31 turns a minute, on a 486DX-33 45, at our
  15 pictures 84. A player who has the game on a 386 noticed it (30 December 2026).
- **Why.** VGAME `D87C` ends the drawing of a scene and adds `[4ED0]` (6) times 400h to one dish angle, `[C07A]`, and 9/8 of that to the other, `[C078]`. Nothing divides it by the picture rate `[368E]`.
  The view is not its only caller: a redraw of the moving map (`11A8`) and the target camera in the right display (`BCEF`, three places) end their scenes there too, and each gives the dishes one more step.
- **Only for the eye.** The dish's angle is used for drawing; detection does not read it.
- **Fixed on 30 December 2026** with `--fix D204`, on by default (owner: "yes, tie it to realtime"): 45 turns a minute whatever the machine does, the speed of a 486DX-33. That is the step for eight pictures a second, the rate
  [D127](#d127-stalls-depend-on-the-frame-rate) uses, and only the view turns the dishes. Checked at every rate from 3 to 60 pictures a second: exactly eight steps a second.
- **Searched for the same mistake (30 Dec 2026).** My first search (893 counters) called only the falling wreck a second case. That was wrong: it missed the smoke, the blasts, what blinks, the gear, the doors,
  the guns and the take-offs. The second search and its result are under [D208](#d208-smoke-explosions-and-flames-run-by-the-picture).

### D205. Straight up or down, the jet can turn to another direction

- **What happens.** When the nose passes within about one degree of straight up or straight down, the jet may come out pointing another way: usually 10 to 30 degrees off, in the worst case half a turn.
- **Evidence.** The original routines alone (`2E5E`, which makes the jet's matrix from its angles, and `2CB9`, which reads them back), 210 attitudes for each pitch. At 88.6 degrees and below the attitude survives to
  within 1.3 degrees. At 89.3 and 89.7 it is off by 10 degrees in the middle case and 37 at most, at 89.9 by 28 and 98, at exactly 90 by up to 175, and straight down almost always by half a turn.
  In play: loops flown by a script turned the jet by more than 5 degrees in one step 29 times in 26 passes.
- **Why.** Near the vertical the heading and the bank are read from numbers that are almost 0, and with the pitch's cosine exactly 0 (`2D92`'s other branch, from `[2D96]`) the quarter is chosen by the bank's words, which say nothing
  about it. Above 80 degrees the matrix is made anew from the angles at every step (`[2DFB]`), so the error stays.
- **The Macintosh** has the same rule (`12:03C76`). Found on 30 December 2026 while fixing [D200](#d200-due-west-is-read-as-due-east).
- **Fixed on 30 December 2026** with `--fix D205`, on by default (owner). Above 80 degrees the heading comes from its own two numbers, the pitch from three instead of one and the bank from the whole matrix, so the angles make the
  same attitude again. The same loops: no turn of more than 5 degrees in 17 passes within 2 degrees of the vertical.
- **A second rule had to follow (`259D`).** The pilot may pull only what 8 G leaves over after the G of a level turn at the jet's bank, whatever the pitch: nothing at all from 84 to 96 degrees of bank. Straight down the bank only
  says which way the wings point, so with the right attitude my first version let the jet hang on its nose, stick held back, until it hit the ground; the wrong angles used to shake it loose. Above 80 degrees of pitch the level turn's
  share now shrinks with the cosine of the pitch, to nothing straight up or down. The longest time above 84 degrees in the loops is 0.46 seconds, 0.51 in the original.
- **Searched for the same mistake.** `2CB9` is the only place that reads angles back from a matrix; other aircraft and missiles keep theirs as angles.

### D206. A shot-down aircraft falls by the picture, not by time

- **What happens.** The burning wreck of an aircraft you shot down falls 16 height units a picture once it is falling, whatever the rate: at our 15 pictures a second nearly twice as fast as at eight. (This entry first said 24: wrong.)
- **Evidence.** VGAME `4958` takes 12 from the falling speed `[B782]` (it starts at 128) until it is -16, then adds it to the height `[C62E]` once a picture. Found on 30 December 2026 while looking for more of
  [D204](#d204-radar-dishes-turn-by-the-picture-not-by-time). Only for the eye: nothing but the drawing (`983E`) reads that height.
- **Fixed on 30 December 2026** with `--fix D206`, on by default (owner: "I don't want anything playing too fast or too slow"): it falls as at eight pictures a second, a little in every picture.

### D207. Withdrawn: the autopilot does not rock the wings

- **What I claimed.** That on a slow machine and at high speed the autopilot never settles and rocks the wings by 4 to 6 degrees.
- **What is true.** The autopilot was off in that flight. The stick's steady swing between two values came from the keys of my own test pilot. In flights with the autopilot really on, none of 1,406 steps rocks. Nothing to fix.

### D208. Smoke, explosions and flames run by the picture

- **What happens.** The smoke over a burning target rises, drifts and renews itself by a fixed step for every picture; so do the smoke behind a burning aircraft (one puff every second picture), an explosion (16 pictures), the flames
  in the target camera's picture and the pulse of the seeker's cross and bracket. At our 15 pictures a second all of it runs nearly twice as fast as on a 486DX-33, which draws about eight; an explosion lasts 1.1 seconds instead of 2.
- **Why.** VGAME `48B8`, `5858`, `5EBB`, `A2E3`, `C4D0`, `C5A4`, `B2C2` and `B380` count once a picture, without the picture rate `[368E]`.
- **Only for the eye**, except that an explosion that has not ended keeps its place busy a little longer.
- **Fixed on 30 December 2026** with `--fix D208`, on by default (owner, as for D206; 22:10: "fix anything that should be tied to realtime"): eight steps a second, spread over the pictures. At exactly eight pictures a second this fix, and
  D206 and D209 to D218, leave the original's code alone.
- **Searched for the same mistake, second time (30 Dec 2026).** Every place in VGAME that changes a word in memory by a constant (122), adds a register to one without the rate nearby (21) or stores a changed value back (34), and every place
  that looks at the low bits of a counter. That gave D206 and D208 to D214.
  - *Tied to time already:* the scan of the radar sites (`5111`), the enemy's decision to fire (`6275`), the enemy's bank, pitch and heading, the life of missiles, the wait of [D129](#d129-the-wait-after-parking-disappears-on-faster-machines),
    the stall warning's flash that [D1ACCEL](#d1accel-incoming-missile-acceleration-depends-on-s) covers (`7221`), and the counters `[3D90]`, `[3DBC]` to `[3DC0]`, `[39E0]`, `[40CC]`, `[43F4]`, `[9D3A]` and `[DF04]`.
  - *Left alone, no speed to be seen:* which place of a ring is next (`2B8B`, `2C18`, `30E7`), how often the jet's matrix is made anew (`2C8B`), sizes set once, and steps made by a key.
- **Searched for the same mistake, third time (31 Dec 2026).** The second search asked what *counts* pictures. The owner asked why I had left the rings and the speed of the rounds alone, and I had no good reason. So I also read
  every place that *divides* by the pictures a second (79) and every place that changes a word from its own value (309): what is cut to a whole number in every picture loses more the more pictures there are. That gave
  [D215](#d215-the-rings-of-a-detection-and-the-beacon-grow-by-the-picture) to [D218](#d218-missiles-and-bombs-lose-what-is-cut-from-each-step) and the speed of the rounds in [D211](#d211-the-cannons-fire-by-the-picture).
  - *Left alone, about one part in a hundred:* your jet's own movement and that of other aircraft, cut in thirty-seconds of a map unit; a missile's climb; and what is taken from large numbers (heading, pitch, fuel).
  - *Exact at 15 already:* an aircraft's loss of speed (`617D`, 60 a second).

### D209. What blinks, blinks by the picture

- **What happens.** Everything that blinks looks at the lowest bit of the picture counter `[3D8E]`, so it is on in one picture and off in the next: 15 changes a second here, eight on a 486DX-33. That is the stall warning, marks of the
  head-up display, the camera's messages, contacts near you, the seeker, the lamps of the gear, the bay doors and the missile warning, and the warning's beeps (every fourth picture). The mark on the map for whoever has detected you looks at
  the lowest bit of the second's countdown `[3D98]` (`51F2`, `523D`); my first list missed those two.
- **Fixed on 30 December 2026** with `--fix D209`, on by default: at most eight changes a second. Below eight pictures a second nothing changes. The Macintosh graphics' map follows the same rule.
- **Searched for the same mistake:** every reading of `[3D8E]` and `[3D98]` in VGAME, listed with D208.

### D210. Gear, bay doors, ejection and short waits count pictures

- **What happens.** The landing gear moves through three stages and the bay doors through two, one each picture: 0.2 and 0.13 seconds here, 0.4 and 0.25 on a 486DX-33. The ejection seat rises and falls by the picture, the empty jet
  blows up in one of four pictures, and four waits count pictures: the camera's shutter `[4222]`, the change of target `[B2BA]`, the pause between two releases `[43EC]` (0.27 seconds here, 0.5) and a key's repeat `[2E0E]`.
- **Fixed on 30 December 2026** with `--fix D210`, on by default: all at eight pictures a second's speed. Remastered still draws gear and doors smoothly. The camera judges a picture once, and the empty jet blows up once.
- **Searched for the same mistake:** with D208.

### D211. The cannons fire by the picture

- **What happens.** Your cannon fires a round in every second picture and an enemy's one in every fourth: 7.5 and 3.75 rounds a second here, 4 and 2 on a 486DX-33. The game makes up for that where a hit is judged: the faster the
  pictures, the closer a round must pass (`9F5E`). The ammunition is meant to be 20 units a second everywhere, but a round costs 40 divided by the pictures a second, cut to a whole number (`4806`): 5 at eight, 2 instead of 2.67 at 15. So
  the cannon uses 20 a second on a 486DX-33 and 15 here.
- **And a round of yours vanishes early.** There are 16 places for rounds. Above eight pictures a second the oldest is overwritten before its four seconds are over: at 15 after 2.1 seconds, half its reach.
- **Fixed on 30 December 2026** with `--fix D211`, on by default: 4 and 2 rounds a second, each of your rounds flies its four seconds, and a round counts from as far off as at eight pictures a second (about 30% farther than at 15).
  A round costs 5 units again, so holding the trigger uses 20 a second, not 15. Below eight pictures a second nothing changes.
- **In a real flight** (the 16 December session, trigger held for six seconds): 45 rounds become 24, 7.5 a second become 4.0; each flies 4.00 seconds instead of 2.13; 90 units of ammunition become 120.
- **The speed of a round** is 112 map units a second, an enemy's 224, but the game divides by the pictures a second, cuts to a whole number and moves the round by that in every picture (`4829`, `5B99`): 105 and 210 here. So
  short a step also points up to 5 degrees beside your aim, not 2.6. First I called that "a rounding" and left it; since 31 December a round has the step of eight pictures a second, spread over the pictures
  (`4798`, `4825`, `5B95`), and its streak is as long as on a 486DX-33.
- **Searched for the same mistake:** with D208; the troops' fire ([SA-14](#sa-14-infantry-missiles-never-fire)) and the missiles' launches count seconds.

### D212. Take-offs and resting radars go by the picture

- **What happens.** Every 128th picture an aircraft may take off from the field nearest to you: every 8.5 seconds here, every 16 on a 486DX-33. The same radars rest for 1,024 pictures: 68 seconds, or 128. An aircraft that has just left
  the ground raises its nose by 1.4 degrees a picture: 21 degrees a second, or 11.
- **Why.** VGAME `4023`, `4038`, `50DA` and `5DEA` read the picture counter or add a constant.
- **Fixed on 30 December 2026** with `--fix D212`, on by default: 16 seconds, 128 seconds and 11 degrees a second on any machine.
- **Searched for the same mistake:** with D208.

### D213. Your own missiles gain speed by the picture

- **What happens.** A missile of yours gains a unit of speed in every second picture until it has its full speed (`6943`), so it gets there nearly twice as fast here as on a 486DX-33.
  [D1ACCEL](#d1accel-incoming-missile-acceleration-depends-on-s) is the same fault in the enemy's missiles.
- **Fixed on 30 December 2026** with `--fix D213`, on by default: four units a second on any machine.

### D214. Turbulence shakes the jet by the picture

- **What happens.** Turbulence, the lowered gear at speed and damage push the jet by chance, anew in every picture (`2332`): 15 small pushes a second here, eight larger-looking ones on a 486DX-33.
- **Fixed on 30 December 2026** with `--fix D214`, on by default: above eight pictures a second a push stays for an eighth of a second, so the shaking is as fast and as strong as at eight.
- **Searched for the same mistake:** with D208; `2332` is the only routine that pushes the jet by chance.

### D215. The rings of a detection and the beacon grow by the picture

- **What happens.** When something is detected a ring grows round it for a second, and the beacon's ring grows every second: by one pixel in every picture (`A4F0`, `AD29`: pictures a second less the second's countdown `[3D98]`;
  `B00E`: the picture counter modulo the pictures a second). So to 15 pixels here and to 8 on a 486DX-33. Only for the eye: no range is behind it. The game draws the ring only while all of it fits
  the window, so near an edge the big one vanished early. (The arc on the map, `51B5`, does show a range, and takes a second on any machine.)
- **Fixed on 31 December 2026** with `--fix D215`, on by default: eight pixels a second on any machine. Remastered draws the sizes between.
- **Searched for the same mistake:** with [D208](#d208-smoke-explosions-and-flames-run-by-the-picture).

### D216. The engine follows the throttle by the picture

- **What happens.** In every picture the engine's thrust nears the throttle by a quarter of what is missing divided by the pictures a second, cut to a whole percent, and by one percent more (`24E4` to `2516`). From nothing to full
  thrust that takes 7.2 seconds on a 486DX-33 and 5.3 here; from 75 to 100 percent 3.1 and 1.7. Less thrust comes at once on any machine.
- **Fixed on 31 December 2026** with `--fix D216`, on by default: the step of eight pictures a second, eight times a second.
- **Searched for the same mistake:** with D208.

### D217. Other aircraft gain speed by a cut number

- **What happens.** An aircraft slower than it wants to be gains 40 units of speed a second, but `5E09` adds 40 divided by the pictures a second, cut to a whole number: 2 in every picture here, so 30 a second.
- **Fixed on 31 December 2026** with `--fix D217`, on by default: 40 a second on any machine.
- **Searched for the same mistake:** with D208.

### D218. Missiles and bombs lose what is cut from each step

- **What happens.** A missile or bomb, yours or the enemy's, moves in every picture by 4 times its speed divided by the pictures a second, cut to whole map units, and then its parts to the east and to the south are rounded again (`6C63`
  to `6C88`). On a 486DX-33 a missile of 900 knots covers 56 map units a second, here 45; one of 1,200 knots 72 and 60; one of 500 knots (Harpoon, Penguin, when the jet is no faster) 24 and 15. The faster it is, the less is
  lost. So short a step also points up to 12 degrees beside its heading, not 5. How long a missile flies is set in seconds at launch (`77B7`, `6661`), so a slower one also falls short: 900 knots a fifth of its reach. A free-falling
  bomb comes down up to 83 map units short of where it does on a 486DX-33, with the fix 3.
- **Fixed on 31 December 2026** with `--fix D218`, on by default: the step of eight pictures a second, spread over the pictures; what is left over is kept for the next picture. **So slow missiles, the enemy's too, are faster than before,
  as fast as on a 486DX-33.** Remastered draws the exact place, so the view from behind a missile stays smooth (Harpoon and AIM-120: no difference to before).
- **In a real flight** (the 16 December session), map units a second and degrees beside the heading: an SA-5 108 and 3.6, with the fix 111 and 0.7; a Harpoon at 11 units of speed 33.5 and 3.3, now 43.1 and 1.5.
- **Why not the speed in the name.** Your jet moves true to scale: 27/16 feet a second for a knot (`2A5B`; exact is 1.688), a map unit being 32 feet. Missiles use 2 feet a second for a knot, so most are faster than their name says:
  900 knots would be 47 map units a second. The flight times are worked out with the same 2, so the 486DX-33's speeds are what the game was built with (owner asked, 31 Dec 01:36).
- **Not touched:** a missile launched from the ground gets its flight time from its starting speed, 1 (`5500` to `551B`), so 16 seconds for every unit of range, the same on any machine. Known from
  [D1TTL](#d1ttl-long-lived-sa-5-missiles-cannot-cause-proximity-damage).
- **Searched for the same mistake:** with D208.

### D219. What has no close form is never on the map

- **What happens.** In Cuba, Korea and Vietnam part of each river is made of pieces 2 km long (models 65 and 84 to 86: 197, 278 and 1,353 of them). The moving map never draws those stretches, at any zoom. Out of the window the river is there.
  In Libya, the Persian Gulf, the Middle East and Desert Storm the towns (models 43 and 46: 12, 24, 12 and 11) are missing at zooms 4 and 5, where the other theatres show theirs as grey blocks, and 17 villages of Desert Storm at zooms 6 to 9.
- **Evidence.** Found on 31 December 2026 by comparing the map with the scenery files, in pictures drawn by the original code.
- **Why.** Such a piece has two forms: something to see from afar and nothing from close by, because close by the next finer scenery level draws the thing itself (a broad band of water, the streets). The map takes the close form, and the
  finer level is not on the map (the finest never is: the five passes of `0CFC` are levels 4, 3, 2, then 4 and 3 again for what stands up) or not at that zoom.
- **Searched for more of the same.** All models of all nine theatres. One more has nothing close by, 32 in Cuba and Korea: from afar it is a single point of light, nothing the map would show. It stays out.
- **Fixed on 31 December 2026** with `--fix D219`, on by default. `1439` hands the model routine the piece's height, always 0. For a model with nothing close by it now hands over a height that reaches the first form with something in it.
  The map looks straight down and makes nothing smaller with distance, so the height changes nothing else. The routine multiplies the height by the map's own scale (`[7B32]`, a quarter), so the height handed over is the
  range divided by that scale; the first version forgot this, passed its staged test and did nothing in the game, which the run over all theatres showed.
- **The world from the cockpit** has the near water where the pieces are empty, in all three theatres; where the two did not meet is [D223](#d223-a-river-in-cuba-breaks-off). A second trace of the same empty close form is
  under [the size class](#pieces-with-no-close-form-have-the-smallest-size-class).

### D220. Dark strips between the pieces of the map

- **What happens.** At the two closest zooms thin dark strips cross the map, also over open sea: one pixel wide at zoom 8, three at zoom 9. They look like roads; the files have none there.
- **Evidence.** Drawn by the original code itself (run byte by byte), 31 December 2026, in Cuba at (256, 256) and (384, 384) km, both ways. At (323, 256) km the one that runs west to east showed in every theatre but the Persian Gulf.
- **Why.** The strips lie where the largest pieces, 128 km wide, meet, and have the colour of the bare ground behind them. In the files the pieces touch exactly; drawn, each comes out a little too small. The map's flat projection (`120A:08D6`) halves every
  corner down to a whole number as often as the zoom asks. At the two closest zooms the scale is so large that it must double instead, and there (`08B8`) it takes the whole number first and doubles it afterwards, once
  at zoom 8 and twice at zoom 9. So a right-hand corner that belongs at pixel 2048 comes out at 2044, a left-hand one at -2048: four pixels short, of which the fill covers one. Less than a pixel is lost on the
  other zooms. A second, much smaller loss is the game's "1.0", which is 7FFFh: about two parts in 32,768 for each product.
- **Remastered (31 December 2026, owner 16:50: "Agreed. Fix it.").** Takes back the whole number of map units every corner stands for and places it by the zoom alone (`present_ortho_exact`, `nearclip.c`), so the pieces meet at
  every zoom. Checked on ten map pictures at three crossings of such borders, zooms 3 and 5 to 9: no strip left, and all 6,000 or so corners on the files' own places. Original keeps the strips. `F117_MAP_JOIN=0` brings them back for comparing builds.
- **Searched for the same mistake.** Nothing else draws through `08B8`: only the map (`11FE`) asks for the flat projection, and only its largest pieces at zooms 8 and 9 reach that branch. The views out of the window use the other
  projection, which divides and keeps the fraction until then. There the same borders show a thin dark line for another reason, the rounding of each piece's own turn; seen over open sea at 384 km with the old rounding, closed in Remastered (R125).

### D221. The wide zooms of the map lack islands and shallow water

- **What happens.** On the moving map at zooms 2 and 3 (a flight starts at 2) Key West and its ring of shallow water are missing, as are the smaller shallows along the coasts of all nine theatres; at zooms 4 and 5 the narrow waters of North Cape
  (992 pieces) and five lakes in Desert Storm and the Middle East. Two or more steps in they are there.
- **Why.** The map leaves out a scenery level whose squares would be 16 pixels across or less (`1248`): zooms 2 and 3 show only the coarsest, 4 and 5 two, 6 to 9 three. That keeps small things from crowding a wide map, but large pieces of land
  and water are stored on the finer levels too.
- **Owner, 31 December 2026,** after pictures with every detail: keep the original's style, but land and water such as that island must be there.
- **Fixed** with `--fix D221`, on by default: each zoom also draws one level further down (squares of 8 or 16 pixels, `1248`), and of that level only flat pieces at least half of whose areas have the colours of land and water (`127F`). Lines stay
  out, so the wide zooms have no more rivers and roads than before. Two levels further down would not work: the squares would be 2 or 4 pixels across and positions overflow.
- **Searched for more of the same.** What the finest level has in water, it has beside water of the coarser levels; only five ponds of 1 km in the Persian Gulf stand alone, and they stay off the map with the rest of that level.

### D222. Ground stored a little high is not on the map

- **What happens.** 125 patches of ground in Vietnam (model 15) and the two upper parts of each aircraft carrier are never on the moving map; the 2,289 other patches and the carriers' hulls are.
- **Why.** `1283` leaves out every piece whose height is not 0. That keeps the clouds off the map (Libya, the Persian Gulf and the Middle East, stored at 128; ten patches of the Middle East at 1,024), but these pieces are stored at 2, 8, 32 or 64.
- **Fixed on 31 December 2026** with `--fix D222`, on by default: only what is stored at 128 or higher counts as being in the air.
  In pictures the patches are plain to see (229, 115 km); the carriers look the same with and without the fix at zooms 6 and 7.

### D223. A river in Cuba breaks off

- **What happens.** Cuba's rivers are drawn twice: as thin lines in 2 km pieces from afar (level 2) and as broad water from near (level 1). Nine squares of 8 km use two lists whose lines do not follow the near water: in one the line ends 2 km beside the next
  stretch, in the other its southernmost piece is turned the wrong way. In those nine places the river breaks off, from the cockpit in the distance and, with D219, on the map.
- **Found on 31 December 2026** by following every river of every theatre from piece to piece and comparing the far line with the near water. Korea's lines follow their water everywhere; Vietnam's cut four bends but stay connected.
- **Fixed** with `--fix D223`, on by default: three bytes of `CU.3DT` (1538, 1549, 1554) as it is loaded: two kinds of piece and one place. The line now follows the near water.

### D224. What reaches in from the next square vanishes from the map

- **What happens.** The map draws the pieces of the squares its picture touches (`11FE`, the bounds from `1360`). A piece may reach over the border of its own square: shallows in Cuba by up to 32 km, lakes and parts of coasts in Central Europe, Vietnam, the Middle
  East, Desert Storm and Korea by 2 to 16 km. As soon as the picture lies wholly in the next square such a piece is gone at once, although part of it belongs in the picture. Cuba, zoom 6: with the jet at (110, 300) km only a corner of the blue shallows is left, at (97, 301) nothing.
- **Fixed on 31 December 2026** with `--fix D224`, on by default: the walk goes one square further on each side (`1273`), and of those squares it draws only what reaches into the picture (`1289`, `130E`). No piece reaches further than a quarter of a square.
- **The world from the cockpit** does not have this fault in Remastered, which chooses every object by itself with three squares to spare. Original looks at the nine squares round the jet.

### D225. Five mountains in Cuba shrink as you come near

- **What happens.** Model 4 of Cuba, a mountain used five times (at (366, 68), (430, 68), (334, 100), (46, 388) and (334, 484) km), has a close form half as wide and half as high as its far form: within 4 km it is 4 km wide and 250 m high, beyond 8 km wide and 500 m high. The map, which
  uses close forms, shows it small.
- **Evidence.** The theatres' model files, 31 December 2026. Remastered draws the close form at any distance (Model detail: Full), so there they are always small. No other theatre's mountain does this: Vietnam's model 4 is 8 km wide in both forms. Cuba's close form is as large as that of its neighbour, model 3.
- **Also:** Desert Storm's model 4, five dark patches, is a full square of 8 km from beyond 16 km and a smaller, uneven patch from nearer. That looks like a simplification on purpose.
- **Open.** Which size is meant is a guess (probably the large one), and a change would move ground that can be flown into: the owner decides.

### D226. Shallow water turns grey from some directions

- **What happens.** The shallows at (128, 304) km in Cuba are a large grey patch when seen looking north or east, and blue like all other shallows when seen looking west.
- **Evidence.** The original program, 31 December 2026, from four sides (eyes (110, 290), (85, 302), (118, 335) and (165, 302) km); noticed by the owner on a picture ("Why is the shallow water gray?").
- **Why.** Water recolours what is already painted: the ground's stripes 70h-7Fh become deep water by OR 80h (colour 31h, `FD80`) and shallow water by AND 6Fh (39h, `FE6F`), which gives 60h-6Fh whether or not there was sea below. That holds only if the
  sea is painted first. These shallows belong to the square beside that sea. When their square is painted first, the sea comes second and turns 60h-6Fh into E0h-EFh, which are the greys of towns and concrete.
- **Searched for more of the same.** Every coloured-in piece of water and land of all nine theatres against every sea of another square: only Cuba has such places, six pieces of shallow water (models 7, 8 and 9) over seas of four squares. Everywhere else shallow water lies on a
  finer level, which is painted after the sea.
- **Remastered (owner, 31 December 2026: "Yes").** The sea leaves shallow water as it is (`band_palette_or`), on the processor and on both graphics-card paths. Original keeps the grey.

### D227. Rivers are drawn twice

- **What happens.** Beside a bend of the river a second, straight one runs through the land. Out of the window the original shows both; on its map too in Central Europe, the Persian Gulf, the Middle East and Desert Storm, and only the straight one in Vietnam, Korea and Cuba, until
  [D219](#d219-what-has-no-close-form-is-never-on-the-map) brought the other.
- **Why.** The straight one is made of 8 km pieces (level 3), the one with bends of 2 km pieces (level 2). Where the theatre has broad water close by (level 1) it follows the bends, so that is the real river and the straight one its stand-in for afar. The game never takes the stand-in away.
- **Searched for more of the same.** Every line of all nine theatres, followed from end to end. Straight pieces with the finer river between the same two ends: Central Europe 320, Vietnam 258, the Middle East 206, Desert Storm 169, the Persian Gulf 66, Korea 44, Cuba 2. Eight in Cuba and seven in Korea
  have no finer river, or only half of one: they stay. Libya and North Cape have no river lines. Roads have no such copies: none of the 1,906 coarse ones has a finer road between its ends.
- **Fixed on 31 December 2026** with `--fix D227`, on by default (owner: "Yes", and "make sure we aren't drawing the simplified rivers when we can be showing the more complex ones").
  On the map (`128C`) the stand-ins are left out at zooms 6 to 9; at zooms 4 and 5, where the original has only them, the river with its bends takes their place through [D221](#d221-the-wide-zooms-of-the-map-lack-islands-and-shallow-water)'s extra level (`127F`). Zooms 2 and 3 show no rivers, as before.
  In Remastered they are left out of the window view as far as the finer river is drawn: about 235 km at the Far and Maximum draw distances, 50 km at Near (`river_hidden`, `rerun.c`). Beyond that, and at the draw distance "original", they stay. The Original look keeps both out of the window.

### Pieces with no close form, from the cockpit

- **Remastered** left them out at any distance, until [R179](owner-issues.md).
- **Original, left alone.** Each model has a size class (`[0A60]`, from the theatre's `.3DX` header) by which the 3D view decides whether an object whose middle is outside the picture still reaches into it (`E3BF`). For these models it was made from the empty form: class 0, radius 1, although the
  far form reaches 1.4 km (rivers) or 2.8 km (desert towns). So the original drops such a piece as soon as its middle leaves the picture (seen in Cuba: the river ends short of the picture's right edge). Remastered allows more room and shows it. Drawing faults are corrected in Remastered only.

## SA-14. Infantry missiles never fire

- **What happens.** VGAME `5737` launches a shoulder-fired SA-14 at you over enemy troops, at most one try every 16 seconds. Nothing calls it, in this or
  any other DOS release, so it never runs.
- **Evidence.** Run directly, it launched 59 of 59 times in a marked 32 km square and 0 of 59 in an unmarked one. START thins the marked squares by
  difficulty (`4EE0`) and the briefing map draws them as Enemy Troops. The manual (pp. 33, 81, 82) describes the ambushes, and the missile code
  has an exception for the launcher number this routine uses (`71D3`). Script: `private/detection1222/sa14.py`.
- **Doubt.** It may have been cut on purpose. Turning it on restores a feature and makes the game harder.
- **Where the troops are.** In 32 km squares marked in the theatre files: Persian Gulf 17 of 256, Libya 15, North Cape 10, Central Europe 8, Korea 6,
  Desert Storm 5, Cuba 4, Middle East and Vietnam none. They surround enemy airfields, headquarters and Libya's camps, as the manual says (pp. 81, 82);
  no friendly or neutral airfield lies in one (the nearest is 25 km off, a secret airstrip in Libya 12 km). START keeps each with a chance of 0 (Green), 20, 40 or 60 percent (Elite).
- **Fixed on 23 December 2026** with `--fix SA14`, on by default (owner). `4382`, in the frame routine's once-a-second part, now calls `5737`, which keeps
  to its own rules: every 16th second, a marked square, a free missile slot, and only by day: the routine asks the
  game's own darkness flag `[98A4]`. The missile lives about 18 seconds at about 0.7 km a second (measured 23 Dec; an earlier note said 7 km in all)
  and does not explode in its last 4, so it reaches about 10 km, or up to 14 km towards a jet that is coming closer.
- **In flight, with every square marked and daylight forced.** Every fix on, `airair_type7`: 53 launches on Veteran and Elite gave 7 hits, 21 on
  Regular gave none. With only D112 and SA14 on, six flights: 580 launches, 16 hits (Regular 3, Veteran 6, Elite 7), none from further than 16 km.
  Launched 4 to 8 km straight ahead it hit 8 of 8 times; with one flare dropped at 1 to 3 km, 0 of 12. The next point repeats this over a really marked square. Without D112 it never hits from ahead (0 of 191 in
  flight, 0 of 10 placed ahead), because the original lets it see the jet from behind only. The ten recorded flights cross no really marked square.
- **Over a really marked square (23 Dec, second test).** Persian Gulf by day, every fix on, Veteran, 380 knots, 400 and 600 feet, damage on. Forty flights, each with its own launch
  point and flown six ways. In 39 a missile was fired, 8 to 28 km away; the ones that hit had been fired from 9 to 14 km. A later missile never came near in the time watched.

  | What the pilot did | First missile hit |
  |---|---|
  | Nothing | 3 of 39 |
  | Turned only, at 2.5 km | 4 of 39 |
  | One flare at 1.5, 2.5 or 3.5 km | 0 of 39 each |
  | Flare and turn at 2.5 km | 0 of 39 |

  So it is a mild threat: most launches are too far away, and a flare at 1.5 to 3.5 km beat all four that would have hit. Turning alone did not help. A missile follows a flare only while
  the flare is within 22.5 degrees of its nose (`7243`). A training mission switches damage off (bit 10h of `[9B35]`), so a hit there only shows its message.
- **In ordinary missions (24 Dec, third test).** Missions taken from the menus, every fix on, no memory changed. The pilot flew at 1,500 to 6,000 feet to a square the game itself had marked
  and circled in it for five minutes without evading. 57 flights in seven theatres; 18 reached such a square by day (the others were shot down on the way, or it was still dark).

  | Opponent | Flights in a square by day | SA-14s fired | Fired from | Hits |
  |---|---|---|---|---|
  | Regular | 9 | 19 | 14 km or more | 0 |
  | Veteran | 4 | 21 | 7 km or more | 2 |
  | Elite | 5 | 31 | 4 km or more | 8 |

  Every one was fired from a marked square, by day and on a sixteenth second, and none from closer than its level allows (12, 8 and 4 km, as the game reckons distance). The ones that hit had been
  fired from 4 to 9 km. With one flare at 2.5 km, the five Elite flights saw 30 fired and 2 hits. The same five with SA14 off saw none fired.
  In the app (Remastered) the HUD says SA-14 FIRED, the IR lamp lights and the missile comes up from the ground.
- **How often it is met.** Not often: only by day, and 23 of 86 mission starts tried were by day. Green keeps no troops, and the Middle East and Vietnam have none.
- **Withdrawn.** An earlier table here gave 7 of 16 hits without a flare and up to 9 of 14 in a turn. Its flights shared one launch point, so they were one situation repeated.
  Scripts: `private/deck1223/rnd.py`, `rndsum.py`.

### How wave 1 is fixed

Each row is one switch. Every hook replaces one faulty instruction or corrects one value; the staged checks (`tests/check_wave1.c`, one group per process) run the original code in both engines with the fix off, which must show the fault, and on.

| Fix | Where | What changes | Check |
|---|---|---|---|
| D110, D110T | `475B`; `4775` | A flare or chaff loses its kind with its timer; every timer runs | countermeasures |
| D111 | `627F`, `47D9`, `B011` | The frame counter is divided unsigned | seekers |
| D112 | `72B0` | The tail test applies to kind -1 only | seekers |
| D113 | `4566` | Only the gear bit is tested | switches |
| D114 | `561A` `647E` `65DB` `7285` `72C6` `766F` `A679` `CD33` | An angle of 8000h counts as 7FFFh | seekers, switches, detection |
| D115 | `5656` | The whole 32-bit product is scaled, then limited to 16 bits | detection |
| D116 | `5286` | The pause stops at -1 | detection |
| D117 | `5876`; `A12D` | An enemy round's slot is emptied on the first of its four frames only; an enemy round that comes down destroys nothing | cannon |
| D118 | `A239` | A round off the screen skips its drawing, not its hit tests | cannon |
| D121 | `4640` | Nothing is spent without a free record | countermeasures |
| D122 | `71B4` `72A5` `551B` `6661` `581E` `46AF` | Only a flare or chaff the missile followed can lose it; what it followed is kept outside the game's memory and saved with it | countermeasures |
| D123 | `76F4` | Nothing is spent without a free slot | switches |
| D131 | `5974` | The entry past the end of the site table is drawn again | detection |
| D163 | `8A87`; START `52B2`, `52EA` | Rows 7 and 11 are exchanged as they are read | switches |
| D168 | `71C8` | Heat-seekers and type 21 skip the launcher test | launchers |
| D169 | `63F2` | Friendly types (8, 10, 21, 28) do not scan | detection |
| D169N | `654F` | Neutral types (24, 27) skip the alarm | neutrals |
| D170 | `6504`, `53D1`, `5678` | No detection without a signal, but for aircraft without a radar within visual range | detection |
| D172 | START `4D13` | After the last try, the next proper base is taken | bases |
| D174 | `71CF` | A launcher marked destroyed counts as not tracking | launchers |
| D178 | `5BA5` | The sign of the fighter's pitch is not flipped | cannon |
| D175, D176, D177, D177R | `0019`, `001E`, `0021`, `0024`; START `0010` | The words are corrected in memory as the program starts, if they are the shipped ones | numbers, aim |

### How wave 2 is fixed

As for wave 1. Staged checks: `tests/check_wave2.c` (groups keys, autopilot, rounds, flight, displays), each with the fix off, which must show the fault, and on, in both engines. What needs the world in memory was flown in the original program, off and on.

| Fix | Where | What changes | Check |
|---|---|---|---|
| D119 | `D2CC`, `D2D4` | Both sums on the mission clock are skipped | keys; in flight |
| D120 | `79EF`, `7A97`, `8080`; back at `7FEF` | The views that skipped the bearing, and the small HUD, go through the game's own calculation and then on their way | autopilot; in flight: every view steps to the next waypoint |
| D124 | `A101`, `A1DC` | A round that lands during an explosion is judged at its own place; the explosion then comes back unless the round destroyed something | rounds; in flight |
| D159 | `A123`, `A1D9` | Record 0 is kept while a round is judged | rounds; in flight: marker moved 6 of 6 off, 0 of 6 on |
| D125 | `42DE` | In an outside view the cockpit's own scene pass (`03CE` to `04B1`) is run with the eye at the jet, nothing drawn and everything put back; its answer goes to the cockpit's crash code | in flight, 2,400 places |
| D126 | `2025` | The jet must be at the deck's height | flight; in flight: 0 to 81 knots from the deck, no change at 3,000 feet |
| D127 | `297E` | The drop is scaled to 8 steps a second | flight; in flight: 4,100 and 4,300 units a half second at S 5 and 15, before 2,650 and 8,000 |
| D128 | `97FA` | Below the deck the height keeps its sign | flight; in flight |
| D129 | `4258` | The count needed grows with the frame rate: about 2 seconds | flight; in flight |
| D130 | `228E` | The sum is limited before it is cut to 16 bits | flight; in flight: settles at 10,077 of 10,099 feet, before 5,982 |
| D132 | `90DC` | The estimate uses the engine's own burn | displays |
| D133 | `A3B2`, `A3EA` | Out of view, the distance is measured from the map; LOCK needs the target within 22.5 degrees of the nose | displays; in flight |
| D141 | `6152` | The field is the jet's own | displays; in flight |
| D142 | `252A` | With the throttle closed the leak alone is taken off | flight; in flight |
| D143 | `91ED` | The total stops at empty | displays; pictures |
| D146 | `B083` | All four stations are searched for supplies | displays; pictures |
| D155 | `A81B`, `B449` | Slot 8 counts as the player's | displays; pictures |
| D158 | `9319`, `9381` | The hour is taken from 24 | displays; pictures |
| D162 | `9E41` | The distance is worked out in full (with the right constant), and a parachute out of range is not drawn | displays; pictures |
| D167 | `78FD` | Answered by the same scene pass as D125, mountains only | in flight, on four routes: of 1,000 missiles placed where the cockpit had just reported a mountain, 999 explode at once, before 217; of 1,000 placed where it had just reported none, 998 fly on. The three exceptions are at a mountain's surface: missiles are placed on a 16-metre grid and the jet is not. At the exact places of the two that exploded the cockpit reports a mountain too; the third was less than 12 feet from the top of the slope and exploded 12 frames later, when it flew into it |
| D173 | `4109`, `41C0`, `42E5` | The deck holds only a jet at its height or above it the step before; below, the hull is solid in every view | flight; in flight |

D125 (outside views only) and D167 (missiles and other aircraft) run the game's drawing pass once more for each question. Since 23 Dec that pass
leaves out every object the game's own range and reach tests would refuse (`scene_out_of_reach` in `fixes.c`), which halved D167's cost: on `airair`
from 1.0 to about 0.5 ms a game step (there are 15 a second). The answers are the same: no difference in 28,822 questions from the eight test flights
and 996,660 random places in the nine theatres (about 59,000 of them inside something solid), and the eight flights end in the same state.
Timing of all fixes together: [frame-benchmark.md](frame-benchmark.md#the-fixes-of-23-december-against-v20261222).

### How wave 3 is fixed

As for wave 1. Staged checks: `tests/check_wave3.c` (groups copies, roster, scoring, awards, screens, clocks, stick, map, map_border) and `tests/check_drivers.c` for the sound drivers, each with the fix off, which must show the fault, and on, in both engines. The rest was run in the original programs, off and on.

| Fix | Where | What changes | Check |
|---|---|---|---|
| D134 | `74D0`, `B8E7`, `12AA` | A hit is counted, logged and recorded under the building's plain type; the satellite map keeps drawing the copies, and leaves out only the building that was destroyed | copies; in play a second copy, hit after the first, was logged as an aircraft (kind A7h) and the count went to `C18D`; with the fix it is logged as the building (27h) and counted at `C10D` |
| D135 | MPS_LOGO `0006:0270` | The wait compares how much is left, so the change of sign and midnight do not matter. It takes the timer's own count: the logo reads the two low bytes one after the other, and a tick in between makes its reading 256 ticks too low for a moment | clocks; started 186 to 190.5 seconds before the half hour the logo hung in all 4 trials; with the fix the logo lasts 7.2 s in all 457 starts tried, on every tick of 14 seconds and of the last 11 seconds before the half hour (where the original hung in 146 of 201), and never hangs at midnight |
| D136 | `1132:00BD` | A key's release counts with Shift down; its press still does not | stick; arrow let go with Shift down: the jet went on looping; with the fix the pitch stays where it was. Steering without Shift is unchanged |
| D137 | START `5DFE` | Theatre, tension and mission type go into the pilots' table before it is saved | roster; after the world screen was left the file still held the old theatre, tension and mission type; with the fix it holds the new ones, and nothing else in the file differs |
| D138 | START `84C7`; END `4433` | The reading is compared unsigned, as in 473.02: full deflection | stick; unplugged in the menus: START went straight to the flight, END stopped; with the fix both go on |
| D140 | END `324C` | A target that costs points is counted | scoring; one such hit in peacetime: unauthorised count 0, with the fix 1. The rating is the same, and at war nothing changes |
| D147 | END `0428`, `2BFC` | A negative rating for the whole flight is 0 | scoring; three such hits and no entry for the end: rating -24, best rating 65512 and the Medal of Honor; with the fix rating 0, best 405, no medal. With the end entry nothing changes |
| D148 | END `2583`, `22DD` | The Purple Heart's page comes first, then the other awards' | awards; wounds and 400 points: only the points medal's page; with the fix the Purple Heart's page, then the medal's |
| D157 | END `2AF1` | A promotion no longer clears the Purple Heart's award | awards; wounds and a promotion: no Purple Heart page; with the fix it follows the promotion's. Wounds, promotion and medal together show all three |
| D150 | END `2197`, `219A` | The report's background page is kept during the question and put back | screens; Alt+Q and N on a medal's page: the next text printed over the old; with the fix the page is the same, dot for dot, as without the question |
| D151 | START `0FFC` | The search includes the last box | screens; a click in box 35 did nothing; with the fix it switches like box 34 |
| D156 | START `06A4` | After a name is left out, the next is tested again | screens (all 380 pairs); with names 13 and 14 left out the Il-76 was missing; with the fix it is there |
| D165 | START `31DD`; END `1738` | The wait ends when what is left is not 1 to 4 ticks | clocks; the clock at 1800ACh or 1800AFh during a fade: both programs hung; with the fix they go on. At 1800ABh nothing changes |
| D152 | RSOUND `023E:036E` | The bend's modulator stays within 0 to 7Fh, as Q16 does for two others | drivers; sound 11: 2 of 17 bends held a byte above 7Fh; with the fix none |
| D153 | RSOUND `023E:01CC`, `01EF`, `043F`, `0420` | A chord's fifth note and on are remembered outside the driver and ended with the rest | drivers; tune 39 leaves five notes down in each 11-second round; with the fix none. Tune 37 is unchanged byte for byte |
| D154 | ASOUND `01B6:085F`, `0876` | The variation comes from the driver's own random numbers, as for its other varied sounds. On by default: the owner heard all eight and approved (23 December) | drivers; six explosions of each kind: always one instrument setting; with the fix two or three |

### How the second read's fixes are made

Staged checks: `tests/check_wave3.c`, group second_read, off and on in both engines. D180 to D183 were also run alone in 11 recorded flights, and compared frame by frame with the original on ten of them (70,150 frames). D184 and D185 change nothing in those flights: they work on the landing and briefing screens.

| Fix | Where | What changes | Check |
|---|---|---|---|
| D180 | VGAME `6A7B` | Seeker kinds below 0 skip the RAD lamp too | 14 missile types behind the jet: every infrared one lights only IR, every radar one only RAD. In the flights only the lamp and its drawing change |
| D181 | VGAME `6AB1` | Whether there is a target is asked once, by `6AB6` | The Maverick from due south now lands within 1 cell of its target. In the flights a missile's steering changed on 3 frames, by about a degree at most |
| D182 | VGAME `2600`, `25E6` | Tenths instead of eighths; the minus kept between 0 and -1, except at -1/16, which reads 0.0 | 15/16 shows 0.9, 46/16 shows 2.8 and 62/16 shows 3.8. Only the text changes |
| D183 | VGAME `B01A`, `B554` | The beacon leaves the detection's colour alone; a marker's label uses the colour it is given | Within range of the beacon a detection keeps colour 2Ah in 5 of 5 pictures |
| D184 | END `3781` | The mix of the program's own three skies is worked out from the log's last entry; the faulty search and sum are skipped | In the running program two flights gave the intended colours for 51 and 54 minutes on the game's clock; staged: evening after 30 minutes, day after 2. Pictures looked at |
| D185 | START `4221`, `5625` | The radar type is kept for the briefing and cleared at the handover | The switched-off radar at Sabha is on the briefing map with its data, its ring and the note; the flight starts with the same 896 bytes of sites and aircraft, with and without a switched-off radar |
| D186 | VGAME `22D6` | Turbulence below zero counts as zero | Roll with heavy damage 31 at 600, 1,000 and 8,000 feet, as on the easiest landing setting (before: 26, 8, 0); gear down 11 at each (before: 7, 0, 0); at 200 feet nothing changes. Frame by frame over 80,139 frames of 12 recorded flights: 13,838 differ, all in the seven flights that had flight control damage or the gear down at speed; none in the five without |
| D187 | VGAME `758B` | The test of the level is skipped | Staged on all four levels, with and without a decoy: the alarm starts at the jet's or the decoy's place; Green and Regular unchanged. In the running game three bombed radar sites a level: Veteran and Elite 6 of 6 (before: 0 of 6 in the same test) |
| D188 | START `382B`, `383E`; END `1B2A`, `1B3D` | The line is corrected before it is measured; one that became too wide gives its last word to the next | `check_wave3`, groups spelling (1,024 runs) and spelling_width (336 runs): no failure. All fourteen seen on the real screens; every line fits |
| D190 | STFLT.3DX, 12 bytes at 45131 and 45140 | "If the parachute is out" before the cable | Twelve angles, parachute in and out: the bar is gone when it is stowed and unchanged when it is out |
| D191 | STFLT.3DX, 8 bytes at 38770, 38778, 44116 and 44124 | Words 1 and 5 of the table of faces trade places | Remastered: 144 views (24 angles, six heights and distances; gear up, half down and down; bay open and shut): the right wing now matches the left. Enhanced, the game's own drawing: eight angles from 8 to 60 degrees above, gear up and down, the same |
| D192 | VGAME `E2B6` | Does this object stand on a destroyed one? Then it is not placed | Group wrecks (5,616 runs of the whole scene walk `04E6`: three map levels, 13 positions, the object below whole, destroyed, hit but unchanged, or destroyed in another map square or level; first record, the 30th, and the 31st of [D34](#d34-the-destroyed-object-table-has-no-end)): no failure. Libya: the tower beside the takeoff of 24 December destroyed; only the radar is gone, the jet flying over the wreck and the one parked at it stay. Persian Gulf: a tower and the carrier. Each in Enhanced and Remastered |
| D195 | VGAME, word `3F8A`, set at `0x0027` | Lamp `0Fh` names element 10 (FUEL) instead of 9 (FIRE) | `check_wave1`, group numbers: only that word changes. The running program, hit until the tank leaked: FIRE lit without the fix, FUEL with it, and every other lamp the same |
| D196 | VGAME `36F8`, `37D2`, `3816`; START `A48E`; END `123A` | Eleven bytes in five places, each as its program starts | `check_wave1` numbers and `check_wave3` spelling: only those bytes change. Read from the running programs in one flight without the fix and one with it, from the armoury to the debriefing: all three programs now have the same names |
| D197 | START `7D71` | The names of the map just read, and the table of their addresses | `check_wave3` towns: the nine maps' own names, indexed by the game's own loop: only the fourteen change, every other name keeps its number, nothing after them is written, and the game's loop makes the same table from the corrected names; also with no room to spare. Six flights (Central Europe, North Cape and Vietnam, with and without the fix): every name on the map read in START, VGAME and END, right in all three; the orders in flight show Komarno and Brno |
| D198 | END `354B` | The five newer theatres' numbers replace the one just read | `check_wave3` scoring: nine theatres, four kinds of mission and totals of either sign, through both multiplications: the first four theatres are unchanged and the five others get their own number. Nine real debriefings of one recorded mission, one for each theatre: 243, 303, 365, 396, 335, 335, 335, 303 and 365 points; without the fix the last five were 243, 243, 273, 243 and 273, and the first four were the same |
| D199 | none: the Macintosh program's tables, set before each picture (`src/mac/mac_flight.c`) | Number 0 becomes 255 | 2,814 saved states of 27 flights, nine theatres, each drawn with and without the fix: the picture changes in the seven that show this wreck close by, 65,441 pixels, every one from white to black; the other 2,807 are the same to the pixel |
| D200 | VGAME `2E1F` | A heading or bank of exactly a quarter turn left gets its sign | `check_wave3` directions: 64 headings, three pitches, six banks: right within 2.8 degrees everywhere (the game's own arcs are that rough at a steep pitch); without the fix wrong at exactly those quarters. Thirteen flights: 17 wrong headings in 586 passes, then 0 in 386 |
| D201 | VGAME `7DD4`, at `0030` | One colour of the map's table | `check_wave3`: only that word changes. The player's flight home to Key West, before and after |
| D219 | VGAME `1439` | The height handed to the model routine reaches the first form with something in it | `check_wave3` map; every piece of all nine theatres looked for in 18,891 pictures by the original program |
| D221 | VGAME `1248`, `127F` | One finer level at every zoom, of which only land and water | `check_wave3` map; every piece of all nine theatres looked for in 18,891 pictures by the original program |
| D222 | VGAME `1283` | A height below 128 counts as ground | `check_wave3` map; every piece of all nine theatres looked for in 18,891 pictures by the original program |
| D223 | CU.3DT, bytes 1538, 1549, 1554 | Two pieces of river of another kind, one moved | Drawn from the data: the far line follows the near water in all nine places; every piece of all nine theatres looked for in 18,891 pictures by the original program |
| D224 | VGAME `1273`, `1289`, `130E` | One square further on each side, of those only what reaches into the picture | `check_wave3` map_border; every piece of all nine theatres looked for in 18,891 pictures by the original program |
| D227 | VGAME `128C`, and `127F` with D221 | Straight pieces of level 3 that the finer river joins are left out where that river is drawn; at zooms 4 and 5 the finer one is drawn instead | `check_wave3` river_map; the map at zooms 4 to 7 in all seven theatres, and the view in Remastered |
| D202 | VGAME `5DC6` | The change of bank towards level or right | `check_wave3`: 23 heading errors, 18 banks, three limits, every edge value, against the original limiter written out in C. The player's MiG-29 from the same moment |
| D203 | VGAME `5D47`, `5D9E`, `5DC3` | The heading error, the bank wanted, the change to a bank on the left | the same states; 13 recorded flights and the player's, every aircraft at every step; 40 missions by self-steering pilots |
| D204 | VGAME `D888` | Eight steps a second for the view, none for the map and the right display | `check_wave3`: every rate from 3 to 60, three callers; the dish angle over the player's flight |
| D205 | VGAME `2E34`, `25BB` | The angles near the vertical; the pull a bank leaves there | `check_realtime` vertical, 28,160 runs: the worst error above 80 degrees 5 parts in 32,767, without the fix twice the whole; the pull with and without. Loops flown by a script, before and after |
| D206 | VGAME `4958` | Speed and height by eighths of a second | `check_realtime` fall, 176 runs: every rate from 3 to 60 falls as eight pictures a second do |
| D208 | VGAME `48B8`, `5858`, `5EBB`, `A2E3`, `C4D0`, `C5A4`, `B2C2`, `B380` | Eight steps a second | `check_realtime` smoke, 1,468 runs, both engines: number, age and place of the puffs, an explosion's length, the flames, the pulse |
| D209 | VGAME `7AAC`, `7ABF`, `7AD2` (stall), `7C21`, `7C87`, `7D40` (head-up display), `51F2`, `523D` (map), `6245`, `706A`, `AA45`, `ACA8`, `AF26`, `B493` (displays and seeker), `A798`, `A87E` (camera), `D37F`, `D3D8`, `686C`, `6A67`, `6A7D` (lamps), `6A8D` (beeps) | The lowest bit of a clock of eighths of a second | `check_realtime` blinks, 968 runs: at most eight changes a second above eight pictures, untouched below |
| D210 | VGAME `D356`, `D374`, `D3B1`, `D3C5`, `23DC`, `2463`, `A5F3`, `A7B2`, `98A1`, `D186`, `1FA2` | The counts go by the same clock | `check_realtime` waits, 2,028 runs: every length within a picture of the one at eight |
| D211 | VGAME `47BE`, `47D6`, `4806`, `5B4E`, `5B83`, `5879`, `9F5E`; `4798`, `4825`, `5B95` | Four and two rounds a second; the speed at eight pictures a second | `check_realtime` guns, 176 runs, and near, 44: rounds, places, ammunition, the distance that counts as a hit; flight, 10,080: a round's place after every second |
| D212 | VGAME `4023`, `4038`, `50DA`, `5DEA` | 16 and 128 seconds; 11 degrees a second | `check_realtime` traffic, 1,312 runs |
| D213 | VGAME `6943` | Every quarter of a second | `check_realtime` traffic |
| D214 | VGAME `2332`, `2340`, `2351` | A push stays for an eighth of a second | `check_realtime` pushes, 44 runs |
| D215 | VGAME `A4F0`, `AD29`, `B00E` | Eight pixels a second | `check_realtime` marks, 132 runs |
| D216 | VGAME `24E4` | The step of eight pictures, eight times a second | `check_realtime` gains, 944 runs with D217: the thrust after every second |
| D217 | VGAME `5E09` | 40 a second | `check_realtime` gains |
| D218 | VGAME `6C63`, `6C78`, `6C88` | The step of eight pictures, spread; the rest kept in `machine_t.fix_missile` | `check_realtime` missiles, 20,160 runs, and bombs, 1,536: a missile's place after every second, where a bomb comes down |

### D36. Later MT-32s play no engine sound (reported)

- **Disposition.** Closed: not reproduced on available MT-32 ROMs.
  [DOS Days](https://www.dosdays.co.uk/topics/Games/game_f117.php) reports
  silence while flying on newer MT-32s and the MT-100. Its moved-sample-address
  explanation is unconfirmed for these ROMs; it is not an established defect
  in RSOUND.117. Physical units and MT-100/CM-32L PCM ROMs were not tested.
- **How the engine sound is made.** VGAME sends sound request 0x17 every
  frame with the airspeed in knots (`[0xB07E]` / 27, `0x02802`). RSOUND's
  entry `0x124C` turns it into channel 8's pitch bend (`0x1F40` + 5 x knots)
  and volume (`0x39` + knots / 16); its timer tick (`0x0BAD`) starts the
  engine sequence on that channel once the engine flag is set and the speed
  is above zero: program 7, which the start-up upload makes memory timbre 7
  "Jet Engine" (three PCM partials on waves 24, 7 and 24, one synth partial;
  a 24-semitone bend range), note 23 held. A jet standing braked sends the
  updates but never starts the note.
- **Checked with Munt:** not reproduced. Control ROMs 2.04 and 2.07 have the
  same PCM wave map as 1.07 (all 128 entries equal; waves 24 and 7 loop in
  both). The landing flight's engine renders steadily at about 1,155 RMS on
  1.05 and 1.07, and unsteadily at 750-970 RMS on 2.04 and 2.07: about 3.4 dB
  quieter, not silent. A staged replay holding the first engine note for 20
  seconds produces sound on all seven available control versions (levels in
  [Closed historical reports](#closed-historical-reports)). Munt models the firmware's tables,
  not all of its code, so a real 2.0x unit can still differ; no fix or
  speculative timbre replacement is offered.
- **Reopen when:** a flying recording on an identified physical MT-32/MT-100
  or matching independent emulator reproduces silence with its ROM identities
  and MIDI stream, or an incompatible mapping is demonstrated on an untested
  model.
- **Detail.** Reimp catalogue:1430-1439. Evidence and commands:
  [Closed historical reports](#closed-historical-reports).

## Smaller defects (Q-series)

Re-verified on 25 October 2026 against the DOS instructions, and compared with
Macintosh 2.3.2 and Amiga 3.01 ([other-versions.md](other-versions.md)). Every
verdict is read from code unless a measurement is named; each fix's deciding
instructions were re-read by a second reader. Evidence:
`D:/f117-gate/qsweep/` (`verdicts.md` and the four reviews).

The Reimp catalogue files its D17, D18, D44, D61, D63, D75, D97, D98, D101
and D103 under defects "introduced by this port" (its `catalogue.md:148`):
each records where its own port departed from the original, so the
original's side of each was checked separately. Here D17 is Q18, D44's
take-over arm is Q15 (its expiry arms are a
[quirk](#code-quirks-with-no-effect)), D61 is Q17 and D75 is Q21; D18 and
D101 keep their numbers; D63, D97, D98 and D103 are [not defects of the
original](#not-defects-of-the-original).

Every fix below has its own switch and tests of both states. The seventeen
fixes from the re-verification (the ten defects, the three chosen behaviours
and the four hardening fixes) passed a combined gate:
`D:/f117-gate/bugfixes-20261025/`. Q12b and D101, measured afterwards,
passed combined acceptance with batch be:
`D:/f117-gate/p2-batch-be-accept/combined-final-verdict.json`.

### Defects to fix

The real defects of the re-verification (Q7, Q12, Q14 to Q20; Q11 was retired),
Q12's marker sibling Q12b, and D101.

#### Q7. Zoomed-view distance uses the view limit

- **What happens.** The weapon-seeker frustum (`[0x438E]` set) leaves its
  vertical limit in SI and signed z in DI. The shared range tail at VGAME
  `0x0E513` expects absolute x and z. Its result controls detail and far
  clipping, so visible objects can disappear too early. Macintosh 2.3.2
  recomputes the three absolutes (`CODE11:03864`); Amiga is undetermined.
- **Fix.** `--fix Q7` supplies absolute x and z at `0x0E4AC`, then runs the
  original instructions for absolute y and the shared range calculation.
  Clocks, flags and instruction boundaries remain the original's. The
  containing matched camera routine declines while Q7 is enabled.
- **Check.** `build/check_q7 path/to/VGAME.EXE` runs staged camera points and
  the stack-argument wrapper in both engines with Q7 off and on, comparing
  registers, flags, clocks and all memory. For x=20, y=40, z=1000 and a far
  limit of 1050, the original computes 1080 and rejects the object; Q7
  computes 1015 and keeps it. Negative coordinates, negative z, cockpit
  mode, early rejection and event limits are also checked. This is staged
  evidence of the range and culling decisions, not a measured flight image.
  Acceptance (full gate, two pre-check seeds, presentation checks):
  `D:/f117-gate/q7-20261025/`.
- **What it changes on the screen (24 Dec).** `[438E]` is set only while the cockpit camera display is drawn, so Q7 touches nothing else. Over 1,520 pictures of three flights it changed 112, by 1 to 84 dots of the
  original's screen. Enhanced and Remastered (Near, Far and Maximum) show the same change, up to 190 dots of an 800-line
  picture. In 3 of 60 Remastered pictures up to 17 dots of distant lights outside the display differed too; the cause was not looked for (two equal runs give equal pictures).

#### Q11. Retired: far model positions wrap into the nearby scene

Retired on 1 Nov 2026 (the owner agreed). Found by reading the code on 25 Oct: the placement routine at VGAME `0x0BB0D` keeps
each scaled x/y offset as 32 bits but compares only the low word of its absolute value (the helper at `0x0EE0C`), so an object whose
full offset exceeds 7FFFh can pass the range test and be drawn at the wrapped position. The fix rejected those objects. It was checked
only with staged inputs (108 runs), never in a flight, and no normal route was known to reach the range.

The owner then found that the original game draws two aircraft parked beside the control tower at the end of the Sigonella runway
(crashable, and drawn in GOG's DOSBox) and this build did not. Replaying the same takeoff with Q11 removed from the log's fix list
restores them (`DS:49F4`, the frame's placed-object count, 9 with the fix and 11 without, as in DOSBox), so they are placed through
exactly the wrap Q11 removed. Nothing else showed a wrong object because of the wrap. A version that kept the jets would have to tell
them from objects that are wrongly placed, and there is no flight in which any object is. So the fix and its `check_q11` test are
removed. A session log or command line that still names Q11 is accepted and ignored. The Macintosh release has the same code; the
two parked aircraft are therefore likely original design or an accident the shipped game depends on. See the closed list below.

**Correction, 22 Dec 2026: the explanation above is wrong.** The two jets are where they belong, 1.4 km from the player's jet, and do not need the wrap. The game keeps the
north-south position as 100000h minus y (`3CC6`-`3CD2`), but `BB50`-`BB53` subtracts 1000000h. The low word is the same either way, so the original's 16-bit test never
notices. Q11 compared all 32 bits and so found every object too far away. In twelve recorded flights its test rejects every other aircraft, shadow, missile and parachute,
near or far. From 25 October to 1 November normal play showed none of them; the two jets were only the ones the owner noticed. Retiring it was right. The fault it aimed
at is real, but only the parachute shows it ([D162](#d162-the-parachute-is-drawn-in-the-wrong-place)). Script: `private/detection1222/recheck/mon3.c`.

#### Q12. The cannon's ground test reads a stale stack word

- **What happens.** The display pass's call at `0x0A153` to the ground-impact
  eligibility test (`0x0792E`) pushes no argument, so the callee reads the
  word on top of the stack (the caller's saved register) as the unit hit; the
  other caller `0x074BE` pushes its unit. The wreck test then follows the wrong
  unit's class, so a hit on a wreck can be admitted (a second "destroyed by
  gunfire") or refused. Macintosh passes the unit (`CODE10:00CAC`); Amiga is
  undetermined.
- **Fix.** `--fix Q12` pushes `[bp-0Ah]` (the unit hit) under the call
  (`0x0A153`) and returns to `0x0A154`, inside the CALL's operand and so never
  an instruction start, where a second hook drops the argument and resumes at
  `0x0A156`. The extra word is in the guest stack, so a stop inside the callee
  leaves a consistent machine. When the unit already equals the stale word the
  hook declines. The clock is one instruction longer (the POP). The containing
  matched routine at `0x09EFA` declines while Q12 is placed.
- **Check.** `build/check_q12 path/to/VGAME.EXE` runs the original `0x0792E` and
  `0x0B9F6` in both engines with Q12 off and on: opposite answers for
  different classes, the model-record mark, the decline, the clock, and a stop
  at every instruction count followed by a resume (182 staged runs, 0 failures).
  This proves the decision, not a flight screenshot.

#### Q12b. Projectile map marker size comes from saved SI

- **What happens.** VGAME's call at `0x0707B` supplies x, y and colour to
  `0x08625` but omits the fourth argument, the 2x2-size flag. That argument
  reads the caller's saved SI on the stack (not the current SI register).
  Across all 63 routes, 18 reach the call: 174,256 calls, only 77 zero words,
  **99.956% nonzero**. The original thus almost always draws 2x2 markers. The
  histogram uses a declining call trap on the unchanged route inputs and
  milestones, with no guest writes; all 63 final guest states equal the
  merged-fix acceptance references
  (`D:/f117-gate/d101-q12-measure-20261025/marker-histogram.json`).
- **Fix.** `--fix Q12b` explicitly pushes 1 before the original three
  arguments at `0x07071`; operand byte `0x07072` runs the original colour
  push as a separate continuation. The cleanup at `0x0707E` drops eight
  bytes. Coordinates, colour and saved SI are retained; the covering
  projectile-body guard already spans all three hooks.
- **Check.** `build/check_q12b path/to/VGAME.EXE`: 44 staged runs in both
  states and engines, zero/nonzero saved SI, original coordinates and colour,
  balanced stack, the original marker body drawing one versus four points,
  and a stop/resume at each clock.

#### Q14. An overdue objective never shows "Time expired"

- **What happens.** The objectives panel builds each timed objective's line
  in a local buffer (`[bp-18h]`), then, past the deadline, copies "Time
  expired" into the shared buffer `0x98A6` at `0x0969C`, after that buffer was
  already copied into the line that is displayed. The panel keeps showing
  "Before HH:MM". Macintosh has the same order; Amiga displays the right text.
- **Fix.** `--fix Q14` replaces the push of the shared buffer's address at
  `0x0969C` with BP-18h, so the original string copy writes the displayed line.
  The instruction count is unchanged. The containing matched routine at
  `0x09515` declines while Q14 is placed.
- **Check.** `build/check_q14 path/to/VGAME.EXE` runs the original string
  copy from `0x09699` in both engines with Q14 off and on and compares the
  local line, the shared buffer, registers, memory and clock, then stops at
  every instruction count and resumes (176 staged runs, 0 failures).

#### Q15. AdLib noise take-over reads the wrong generator's count

- **What happens.** ASOUND.117's take-over for noise generator B (IP `0x0F8B`,
  image `0x2AEB`) is generator A's arm (`0x0EF6`) with only the channel changed:
  it tests A's count `[19DCh]` where B's own is `[19FCh]`. Repeated noise effects
  on B's channel lose their re-attack, and with B idle a stray key-off can cut
  another voice (not measured). Only the DOS driver has it.
- **Fix.** `--fix Q15` reads `[19FCh]` into AL at `0x0F8B`; the original AND and
  JE decide on it. The instruction count is unchanged.
- **Check.** `build/check_drivers path/to/ASOUND.117 path/to/RSOUND.117` steps
  the site with four count pairs, fix off and on, and compares AL, AH, the next
  branch, the counts and the clock.

#### Q16. MT-32 volume and pan modulation overrun the data range

- **What happens.** RSOUND.117's modulators add a signed step to the volume
  (`[bx+0Ch]`, step `[bx+2]`, IP `0x0348`) and pan (`[bx+0Eh]`, step `[bx+3]`,
  IP `0x039D`) bytes with no bound, and the senders pass the byte unmasked. The
  title theme's part 3 ramps run on through an 80-tick rest: about 30 bytes of
  80h and above per play, which an MT-32 reads as status bytes (lost updates,
  possibly a stray program change, bend or notes on parts 3 and 7). Munt
  behaves the same. Only the DOS driver has it.
- **Fix.** `--fix Q16` replaces each three-instruction update (load step, add to
  the field, reload the field) with one that saturates at 0 and 7Fh, never masks,
  and leaves AL as the original does; the `sub ah, ah` after it rebuilds the
  flags. It charges the same three instructions.
- **Check.** The same `check_drivers` runs ten field/step cases for both
  modulators, fix off and on: in range the two agree, out of range the original
  wraps and the fix saturates.

#### Q17. Pitch-ladder labels read outside their table

- **What happens.** The HUD pass picks each ladder label from a 23-entry table
  (`2C30h`) by the index `[2C2Ch]`, which is 2 at pitch -90 degrees and 20 at +90.
  A steeper attitude reads index -1 (the index word itself, whose FFh becomes
  MGRAPHIC's colour 7Fh, so ladder labels draw in that colour for the rest of the
  flight) or 23 (the output slot `2C8Ch`). The Amiga port clamps and mirrors;
  Macintosh is undetermined.
- **Fix.** `--fix Q17` at `1058:08FB` (left labels) and `1058:095C` (right) mirrors
  an out-of-table index about the vertical (4 - i below, 40 - i above), clamps it
  to 0..22 and loads DI as the original's three instructions do. In-range indices
  decline. The containing matched HUD pass (`1058:0016`) declines while Q17 is
  placed, after its presentation observer has run.
- **Check.** `build/check_q17 path/to/VGAME.EXE` runs the original index load in
  both engines with Q17 off and on for every index from -6 to 30 on both sides,
  and a hand-back at every instruction count (372 staged runs, 0 failures).
- **Remastered** draws the ladder from the game's state and mirrors the labels in the same way. Checked at a pitch of -92 degrees:
  the labels no longer print over each other. `test_hud_logs LIST Q17` compares its ladder with the fixed game's own calls.

#### Q18. The campaign date runs past December

- **What happens.** START's date routine (`0x025D9`) takes whole months off the
  day count in a loop with no month bound, reading each month's length from
  `8C2h + month`. Past month 12 it reads beyond the 12-entry table, where the
  13th byte is 80 (the "P" of the text that follows), and the single wrap it
  applies after the loop then prints that as January with the rest of up to 80
  days: "Jan 32" to "Jan 59, 1990" on the written orders of Middle East career
  missions 71-98. In the other theatres the first bad date falls after retirement
  at mission 99. Macintosh and Amiga run the same loop with other bytes after
  the table ("Mar N", "Feb N").
- **Fix.** `--fix Q18` at the loop head (`0x02613`) takes 12 off a month past 12
  and counts the year before the table is read; the original loop then runs, and
  its after-loop wrap (`0x02621`) can no longer find a month past 12. The hook
  declines otherwise. The containing matched routine at `0x025D9` declines while
  Q18 is placed.
- **Check.** `build/check_q18 path/to/START.EXE` runs the original loop from its
  head in both engines with Q18 off and on, with the printing routine as a
  recording stub and 80 in the table's 13th place, over dates that stay inside
  the year, cross it, and run into February and March, plus a stop and resume at
  every instruction (170 staged runs, 0 failures).

#### Q19. The Enemy Troops overlay loses its place

- **What happens.** `0x01AB6` scans a 16 by 16 grid with the counters `[bp-6]`
  (column) and `[bp-4]` (row). After each troop cell it stores the sprite's pixel
  x and y into those same counters (`0x01AF7`, `0x01B09`), so the scan resumes
  from a screen coordinate and ends early: one to four markers of a theatre's 4-17
  troop cells (counted from the shipped worlds). Macintosh (`CODE08:027CE`) and
  Amiga (`0x43BEA6`) have the same stores.
- **Fix.** `--fix Q19` skips each of the two stores (one instruction each); the
  pixel position was already pushed. The containing matched routine declines
  while Q19 is placed.
- **Check.** `build/check_q19 path/to/START.EXE` runs the overlay in both
  engines with Q19 off and on over six grids, with the sprite call and the
  caption as recording stubs, and compares every marker position and the caption
  kind with a model of the loop (the original draws the model's few markers, the
  fixed overlay one per troop cell), then stops and resumes (5,810 staged runs,
  0 failures).

#### Q20. A click can leave the briefing popup on the map

- **What happens.** A click on a map site in the briefing key loop redraws the
  page and draws the site's popup itself (`0x011D1`, CALL `0x1C2F`). The hover
  hook (`0x011DB`) remembers the last item it drew in `[D096h]`. When the cursor
  moved onto the site in the same poll that took the click, the hook still holds
  the old item, draws and saves the popup again on its next pass, and the popup
  stays on the map until the next redraw (restore `0x03588`). Not located in the
  other versions.
- **Fix.** `--fix Q20` leaves the click's CALL out when the remembered item is not
  a site (`[D096h]` <= 8), since the hover hook will draw the popup; otherwise the
  original call runs. The pushed argument stays where the original's CALL leaves
  it. The containing matched routine at `0x00FA3` declines while Q20 is placed.
- **Check.** `build/check_q20 path/to/START.EXE` runs the click from `0x011C8` in
  both engines with Q20 off and on for every remembered item from 0 to 14, with
  the popup routine as a recording stub (120 staged runs, 0 failures). It proves
  the click's decision, not the hover hook's redraw on screen.

#### D101. Transfer tick erase reads an unwritten slot

- **What happens.** START's Transfer handler (`0x05BF0`) reserves a previous
  tick slot at `[bp-0Ah]` but first reads it at `0x05CAA` before any setting
  change writes it. The seven x/y pairs at `DS:0DECh` / `0DFAh` are then
  indexed with that stale word. A large y does not prove an off-screen draw
  (graphics entry 42 reads arbitrary words past its row table), so an
  off-screen-looking case cannot close the defect. Staging slot 11 before the
  handler prologue, then clicking the already-selected tension so it remains
  unwritten, gives x=167, y=29797 and changes 12 visible pixels in both page
  copies, in both engines. The natural control uses slots 2 and 6; this
  establishes the staged effect, not its frequency in ordinary play.
- **Fix.** `--fix D101` initializes the slot to FFFFh at `0x05BF7`, then
  executes the original MOV through the continuation at operand byte `0x05BF8`.
  The guard at `0x05CAA` skips both erase copies until the remembered slot
  is 0..6, resuming at `0x05CFC`. Later setting changes retain their original
  stores and erases. The containing matched handler declines while enabled.
- **Check.** `build/check_d101 path/to/START.EXE`: 118 staged runs covering
  both states and engines, all seven valid slots, invalid slots, the
  sentinel, and each stop/resume boundary. The real-driver staged unwritten-slot control changes
  12 visible pixels with the fix off and zero with it on in both engines;
  all 12 also change palette RGB, not just the stored index.
  Evidence: `D:/f117-gate/d101-q12-measure-20261025/`.

### Defects with a chosen correct behaviour

No version shows the intended behaviour, or the one a port shows is no better.
Owner, 25 October 2026: fix all three, each on its own switch, with the
behaviour chosen in each entry.

#### Q13a. A sensorless unit reports a stale range

- **What happens.** The detection routine (`0x05582`) returns strength 0 at
  `0x05594` for a unit whose sensor word is 0 or -1 without writing its bearing and
  range outputs, so the caller's locals hold stale stack (`0x06559`-`0x065FF`).
  While the player's visibility exceeds 100, usually the stale value fails every
  test (silent), but a small one can announce "Visual ID" or launch (the Reimp
  caught a spurious "Visual ID"). Macintosh has the same exit; the Amiga zeroes both,
  which makes such a unit announce "Visual ID" at any distance and never launch.
- **Chosen behaviour (owner, 25 October 2026).** A sensorless unit cannot detect:
  the range is far, which is the original's usual outcome, so no announcement or launch.
- **Fix.** `--fix Q13a` writes bearing 0 and range `7FFFh` through the routine's two
  output pointers at `0x05594`, then lets the original `sub ax, ax` return strength 0.
  The routine is already guarded in its matched body (`0x05583`-`0x056A8`).
- **Check.** `build/check_q13a path/to/VGAME.EXE` calls the routine in both engines
  with Q13a off and on for sensor words 0 and -1, comparing the outputs, strength,
  registers, memory and clock, then stops and resumes at every instruction
  (48 staged runs, 0 failures).

#### Q21. The steering bracket's width comes from stale stack

- **What happens.** For a weapon of type 1Eh the steering bracket's half-width
  `[DEBE]` is worked out at `0x0AE9F` from the corner `[bp-30h]`/`[bp-2Eh]`.
  The code that writes that corner (`0x0AD79`-`0x0ADDC`) is skipped when the
  aircraft is banked 45 degrees or more (`|[2DF2]| >= 2000h`, tested at `0x0AD81`),
  so the width is computed from whatever the stack held. Macintosh and Amiga have
  the same flaw, and no version shows the intended width.
- **First fix, replaced.** The owner chose on 25 October 2026 to keep the previous frame's width. The fix at `0x0AE9F` skipped the
  store, but `[DEBE]` is shared: `0x0AE8F` has just written the target's depth there. In `strike` that gave 80 pixels where 20 is right.
- **Fix (23 December 2026).** `--fix Q21` lets the original work the corner out at any bank. The impact calculation uses height, pitch and
  heading, never bank. At `0x0AD81` a steep bank goes on to `0x0AD89` instead of leaving, and at `0x0ADD8` it goes to `0x0AE43`, so
  the marker that is meant to be hidden stays hidden. Below 45 degrees both hooks decline.
- **Check.** `build/check_q21 path/to/VGAME.EXE`: nine banks and six attitudes, fix off and on, in both engines (216 staged runs, 0 failures).
  In `strike` the bracket is 20 pixels wide at 44 and at 51 degrees; without the fix it is 120 at 51. The division cannot fault at any height
  the game allows (about 155,000 combinations of pitch and height).

#### Q22. The armoury shortage counts a repeated draw

- **What happens.** START's armoury shortage (`0x00E23`) draws random entries r of
  the 16-byte table at `01C4h` until rnd(5) of them are marked. Refusing entry r is
  meant to need its substitute weapon (the table's byte) still available. It tests
  the substitute's flag (`0x00E6B`) but never r's own, so drawing an entry that is
  already refused counts again without refusing anything new: computed from the
  code, 13.8% of sessions grey out fewer weapons than were drawn. Macintosh and
  Amiga are identical.
- **Chosen behaviour (owner, 25 October 2026).** Add the missing self-check.
- **Fix.** `--fix Q22` at the store (`0x00E71`): an entry whose own flag is already
  set is drawn again without counting; otherwise the hook declines. This changes
  how many random numbers a session draws, and so the missions generated after it
  (the generator is clock-seeded, and replays record the fix set). The containing
  matched routine at `0x00E23` declines while Q22 is placed.
- **Check.** `build/check_q22 path/to/START.EXE` runs the routine in both engines
  with Q22 off and on with a scripted random-number routine (four draw scripts, 0
  to 8 weapons), comparing every flag and the number of draws with a model of the
  loop, requires that some scripts end differently with the fix, then stops and
  resumes (402 staged runs, 0 failures).

### Hardening

Defects the shipped game's data never reaches, which a corrupt or modified
file would. Owner, 25 October 2026: fix them as a group, each on its own
switch and tested by staging the bad data.

#### Q4. Joystick scaling divides by an unchecked span

- **What happens.** The axis scaling (`1058:0D09`, linear `0x11289`) divides by the
  calibrated span of the side the stick is on, `[si+2CBAh]` below the centre
  (`0x112BC`) and `[si+2CC2h]` above it (`0x112E7`), with no zero test. The
  calibration never stores a zero span, so only a corrupt settings block
  reaches it; the divide error then ends the game.
- **Fix.** `--fix Q4` takes the quotient as 0 when the span is zero (the code after
  the DIV turns that into the centre position of its side: 7Fh below, 80h above);
  a real span declines. The routine is not matched, so no guard is needed.
- **Check.** `build/check_q4 path/to/VGAME.EXE` stages the bad data: axes 0 and 3, on
  each side of the centre, in both engines. With real spans fix off and on give the
  same state; with a zero span the original's DIV does not return and Q4 ends at
  the side's centre byte; stop and resume at every instruction (76 staged runs, 0
  failures).

#### Q13b. The written orders test the wrong base's record

- **What happens.** The written orders choose the name printed for the landing
  base (`0x022E7`-`0x02326`): they test whether a base record's first word is zero,
  then read that word from the landing base's record (`[E074h]`), but the test
  (`0x022E7`) looks at the departure base's record (`[E062h]`). A world whose
  landing record has a zero first word prints name 0 where the byte at +0Eh was
  meant; one whose departure record is zero skips a name the landing record has.
  No shipped world reaches it. The Amiga tests the landing record.
- **Fix.** `--fix Q13b` loads the landing base at `0x022E7`. The containing matched
  routine (`0x020D6`) declines while Q13b is placed.
- **Check.** `build/check_q13b path/to/START.EXE` stages the four first-word
  combinations in both engines with the text routine as a recording stub: the two
  states differ exactly where the records disagree, and stop and resume at every
  instruction agree (90 staged runs, 0 failures).

#### D18. An unnamed airbase prints "(null)"

- **What happens.** The objective sentences (`0x02651` onward) take the target's
  name from the name table by the first word of its record; when the word is zero
  (an airbase with no name) they keep a NULL pointer in `[bp-4]` (`0x0267B`) and
  pass it to `sprintf %s` (`0x026B0`, `0x0279E`, `0x027CE`, `0x027E7`), which prints
  "(null)". Every class-21 record of the shipped worlds is named, so it is not
  reachable.
- **Fix.** `--fix D18` points the name at an empty string instead (the run time's
  eight zero bytes at the start of the data segment). The containing matched routine
  (`0x02651`) declines while D18 is placed.
- **Check.** `build/check_d18 path/to/START.EXE` runs the name lookup from `0x02657`
  in both engines with D18 off and on, for an unnamed and two named targets, one
  instruction at a time to the switch at `0x02840` (12 staged runs, 0 failures).

#### Q23. The roster fix-up masks one record ten times

- **What happens.** The roster fix-up (`0x06D07`) walks the ten 50h-byte records from
  `D892h` with the pointer `[bp-2]`, and each pass is meant to reduce that record's
  realism word (`+42h`) to one bit before testing it (`0x06D1C`). The AND names the
  first record's word (`D8D4h`) instead of `[bp-2]+42h`, so it masks record 0 ten
  times and the others never. Only a roster edited outside the game, with a realism
  value above 1 in a later record, shows it. Macintosh and Amiga are the same.
- **Fix.** `--fix Q23` masks the record the pass is on (record 0 declines: the original
  instruction is the same). The containing matched routine (`0x06D07`) declines while
  Q23 is placed.
- **Check.** `build/check_q23 path/to/START.EXE` runs the loop over ten records with
  realism words above 1 in both engines and compares every realism and status word
  with a model of the loop: seven of the ten records end differently with the fix
  (4 staged runs, 0 failures).

### Code quirks with no effect

Wrong code whose result is right, or that the game never reaches (owner,
25 October 2026: a bug with no effect is not a bug). Not fixed: a fix could
not be shown to do anything, and one inside a matched routine would make that
routine stand aside in normal play.

| ID | Program | What the code does | Why nothing changes | Where |
|---|---|---|---|---|
| Q2 | VGAME | Pitch-ladder label offsets: x is chosen by the label index (its sign), y by the vertex index | The two y tables (`DS:0x26CC`, `0x27CC`) are identical | `0x10E9F`, `0x10EBA` |
| Q3 | VGAME | The override lookup returns in AL with AH stale, so from 257 records "not found" reads as found in the scene walk | D34, on in normal play, holds the table at 30 records; Mac and Amiga clear the register | `0x0FBD`; caller `0x06F6`/`0x06FF` |
| Q5 | VGAME | The depth-sort tree treats a negative child[0] as a leaf and a negative child[1] as a node | None of the 189 trees in the shipped models has a negative child | `0x12F6A`, `0x12F7A` |
| Q8 | VGAME | The model visibility bound adds z twice (`2z + r`) | It only passes extra off-screen objects to later clipping; it never hides a visible one | `0x12352`-`0x12376` |
| Q9 | VGAME | The padlock cameras store per-kind zooms | The player's zoom, saved first, is restored at `0x033A9` before any read; Mac identical | `0x032CF`, `0x03304`, `0x03341` |
| Q10 | VGAME | The fixed (crash and ejection) camera never writes its heading | It keeps the previous view's heading, which reads as a held camera; Mac identical | `0x03522`-`0x0355E` |
| - | ASOUND.117 | Generator B's expiry arm branches the opposite way from A's | Only in the load-time state where both share channel 0, and the noise envelopes decay anyway | image `0x208C`, A `0x2051` |
| - | ASOUND.117 | A "level changed" local is read before it is written | One redundant write of the same level | `0x2EC0`, read `0x32B8` |
| - | END | The six-in-seven tick skip lacks VGAME's `xor ax,ax`, so END runs four interrupts a tick | Ticks, music tempo and screen timing are unchanged | `0x4D59`-`0x4D6C` |
| - | VGAME | The terrain lookup returns `level - 4` above level 4 | Every caller passes a level of 1 to 4 | `0x0969` |

### Not defects of the original

| Was | Program | The original's behaviour | Why it is not a defect |
|---|---|---|---|
| D63 | MGRAPHIC | A string at negative x is dropped whole by an unsigned right clip | The left clip is unsigned too; consistent and plausibly intended (the Reimp's defect was in its own per-pixel clip) |
| D97 | START | The name-typing loop draws a random number before testing for the end, n + 1 draws for n letters | Nothing visible changes; the generator is clock-seeded |
| D98 | START | Box 14, once disabled, is never re-enabled | The clearance that disables it cannot change within one run of START |
| D103 | START | The secondary objective's route word is never written | No program reads it; START clears it at every launch |

## The terrain masking option

Not a bug and not a repair: a new feature with its own setting (`terrain-masking`), carried by the same mechanism so that recordings store it
([terrain-masking.md](terrain-masking.md)). In VGAME a mountain between two points hides each from the other: radar signals (`0x05675`), pilots
without radar (`0x06507`), SA-14 troops (`0x057DE`), an enemy missile's own seeker (`0x07139`), the player's air-to-air missiles (`0x068F7`)
and laser (`0x069E5`), the locks on ground targets (`0x0A3F1`, `0x0A42A`) and aircraft (`0x0AB4D`), photographs (`0x0A6B3`), and the target
camera's picture (`0x0C0A5`, with the words "Target Hidden" at `0x0A77B`, `0x0A8BD`, `0x0ABE3`). `--fix TERRAIN`
switches it on in the headless runner; neither `--fix all` nor a fix choice in the menu touches it.

## The copy-protection quiz option

The START.EXE in the GOG and Steam releases has the aircraft-identification quiz (the copy protection)
disabled: the three bytes at `0x0001D` are NOPs where the retail copy has
a near call to `0x0703`. This recompilation translates whichever
START.EXE the user owns, so a retail copy asks the quiz and the GOG and Steam builds do not.
The option **`--fix QUIZ`** restores it on GOG's and Steam's copies (their START.EXE is byte-identical; an override at START
`0x001D` pushes `0x0020` and runs the quiz routine at `0x0703`, as the retail
`call` does). It is an option, not a repair (owner, 20 October 2026:
functional but off by default): **off unless named, and neither `--fix all`
nor normal play switches it on**; `--fix none` clears it. The routes
`quiz_right` and `quiz_wrong` run it, so the quiz code counts in the Phase 2
denominator ([progress.md](progress.md)), not in `docs/census-dead.tsv`.

## Closed historical reports

Three historical reports were reviewed (12-13 October 2026) and closed as
not reproduced or not established for DOS, and one fix (Q11, below) was retired. They are not counted as fixed
bugs, and closing them does not claim that every historical machine was
unaffected. Their reopening criteria are in their entries above (D10, D35, D36). No
speculative game patch was added.

| Report | Original source | Result and limit |
|---|---|---|
| D10, mountain collision | MicroProse Macintosh 2.3.0 release notes, 22 July 1994, in the 2.3.1 update archive | The notes establish a Mac defect; no DOS equivalent is established. The static stack walk flags only five known C-runtime paths among 490 VGAME census entries; it cannot exclude stray writes. |
| D35, fast-PC startup | [DOS Days troubleshooting](https://www.dosdays.co.uk/topics/Games/game_f117.php) | All 18 fresh probes reach START: three speeds, two engines, three sound choices. Intros are skipped with normal Enter inputs, so full movie playback on a real fast PC is not reproduced. |
| D36, missing Roland engine | [DOS Days troubleshooting](https://www.dosdays.co.uk/topics/Games/game_f117.php) | All available MT-32 control ROMs produce engine audio in Munt, and their 128 PCM-table entries agree. Physical units and MT-100/CM-32L PCM ROMs remain untested. |
| Q11, model range wrap | Code reading (25 Oct 2026), then GOG DOSBox on the owner's takeoff | **Retired as a fix** (1 Nov 2026): it hid aircraft the original draws (R7), in fact all of them (22 Dec). The one object the wrap misplaces is the parachute, D162. |

### Startup and stack checks

Run each startup case in a fresh process, after building the machine API:

```powershell
py tools/startup_probe.py --data GAME_DIR --ips 1000000000 --sound 2 --engine interp --skip-intro
py tools/stack_balance.py --gen GENERATED_DIR --census CENSUS_TSV
```

The startup matrix is 200,000,000, 1,000,000,000 and 5,000,000,000
instructions a second; `interp` and `recomp`; sound 1 (speaker), 2 (AdLib)
and 3 (Roland). Each case records the program transitions, clock and final
hash, and must arrive at START. It applies normal inputs only and leaves the
installed game files untouched.

The stack walk's five reports are VGAME `E6BE`, `E876`, `F338`, `F7AE` and
`F8F0`: start-up and exit paths, the stack probe, and a file-write error
path, all of which move SP by design. The walk stops tracking at a frame
restore and does not follow indirect jumps, so it is evidence against a
simple push/pop imbalance, not proof against all memory corruption.

### Roland check

A normal landing flight's MIDI capture shows the game uploading "Jet
Engine", selecting program 7 on channel 8 and starting note 23 once the jet
moves. The staged check keeps that captured initialisation and first engine
note, caps long idle gaps at one second, then holds the note for 20 seconds.
It uses the application's offline renderer with the same PCM ROM and seed
117 for every control ROM, and measures the last ten seconds:

| Control ROMs | RMS, signed 16-bit stereo | Peak | Silent |
|---|---:|---:|---|
| 1.04, 1.05, 1.06, 1.07 | 342.49 | 1,848 | No |
| 2.04, 2.06, 2.07 | 292.40 | 1,516 | No |

```powershell
build/audio_render.exe ENGINE_START_MIDI OUT_WAV 9000000 END_CLOCK --mt32 CONTROL_ROM PCM_ROM --seed 117
```

These fixed-note levels are not comparable with the 3.4 dB difference
measured on the moving landing flight (D36 above). All 128
four-byte PCM table entries match the 1.07 table in all seven ROMs (table at
3000h for 1.0x, 8100h for 2.0x, as Munt reads them). Munt synthesises from
the firmware's tables and does not run all of the original firmware, so a
physical-unit recording or an untested model's incompatible mapping can
reopen D36.

### Evidence retention

The private evidence bundle keeps the original archive and note hashes,
startup logs and results, the staged MIDI stream, ROM identities, the
wave-table comparison and the audio measurements. Original game files, ROMs,
recordings and raw logs stay outside git.

## R1. Open questions from this project

- **Alt+Q in flight, answered Y, returns to DOS.** VGAME's quit prompt
  (`0x01F5F` -> `0x02071`, `flight_end(7)` at `0x020CD`) records outcome 7
  in the pilot record, but the program then exits with code 0, and F117.COM
  treats 0 as "leave the game": no debriefing. The interpreter does the same
  on the same inputs, so this is the original's behaviour and very likely
  intended ("quit") rather than a defect. Flying into the ground instead
  exits with 129 and runs END. Not yet confirmed on GOG DOSBox.
- **Overlapping objects drawn in the wrong order.** Taking off, one hangar's
  corner can be painted over another that is nearer; facing them, the order
  is right. The game sorts whole objects back to front, which large
  overlapping objects at an angle can defeat. The owner places this with the
  Remastered presentation's depth-correct drawing
  ([roadmap.md](roadmap.md); built in the app since, owner issues R17, R21 and R22); the sort key itself has not been examined.

## What a fix needs (rule, 1 Nov 2026)

Q11 was "Confirmed" by reading the code and by staged unit cases, and it stayed on in every flight for a week while it hid two
aircraft the original draws. Neither the gate (which compares the machine with itself and runs its routes with fixes off) nor the
fidelity checks (also with fixes off) could see it. So:

1. A fix is **Confirmed** only with a symptom shown in the original: a picture, a trace or a state difference from a running original
   (GOG's DOSBox through `tools/dosbox_flight.py`, 86Box, or a report from a flight). A defect found only by reading code is
   **Suspected**: it stays out of the default set and is an option (`--fix ID`, like QUIZ) until a symptom is shown.
2. A fix that changes a recorded flight is held against the original before it is added: add the flight to
   `docs/flight-reference.json` (the fixes whose removal changes it, and any state the original shows).
3. `tools/verify_flights.py` runs that file's flights with the default fix set and with each fix removed. It fails when the state
   differs from the original's, or when the set of fixes that change a flight differs from the reviewed list. Run it whenever the fix
   code or tables change and before a release (about 25 minutes at four jobs; it is not in the default gate, so it does not slow the
   matched-routine batches). The sessions hold game data and are read from a local folder, never the repository.

## Fix audit (1 Nov 2026)

`tools/fix_audit.py` replays a recorded session once with the full fix set and once per fix with just that fix removed from the log's
header, and compares the final machine state hash. Results for the owner's two takeoff sessions (Sigonella training, to 5.1 G clocks
and 3.7 G clocks; `D:/f117-gate/fix-audit-20261101/`, `-20261101b/`):

| Fix | Changes the flight | Judgement |
|---|---|---|
| Q11 | both | **Removed original content** (every other aircraft and missile; the two parked jets by the tower were noticed): retired, no longer a fix (R7) |
| D4 | both | Data patch that enables the secret-airstrip missions (new content by design) |
| D1REAL | both | Timing option (the real-time simulation clock) |
| D101 | the first | START's transfer tick erase (visible pixels in START, not the flight) |
| Q16 | the second | MT-32 driver data bytes (sound only) |
| the other 27 | neither | No effect on these flights; they matter only on routes these flights do not take (their own checks in this file) |

### The scripted routes (1 Nov 2026, `tools/audit_routes.py`)

Every non-error route was run twice, with fixes off and with the repairs on (not the two timing options D1REAL and D1PROX, which move the
clock of every run, nor the quiz). The final hash differs on 51 of the 53 comparable routes, so the hash alone says little; seven routes
were then split per fix (the repairs minus one, against the full repair set). Results (`D:/f117-gate/audit-routes-bisect-20261101/`):

| Route | Repairs that change it |
|---|---|
| quit_dialogs (front end) | D4 |
| boot_to_flight | D2, D4 |
| cargo | D2, D101 |
| recon | D2, D4, D101 |
| airair_type5 | D2, D101, D1SLOT, D1ACCEL, Q7 |
| landing | D2, D4, D1SLOT, D1ACCEL, Q12b |
| strike | D2, D4, D1SLOT, D1ACCEL, Q12b, Q17 |

D4 is a data patch (the secret-airstrip missions), D2 the sampled-speech wait in the sound drivers, D101 START's transfer tick, D1SLOT and
D1ACCEL the missile and launcher timing of the frame-rate family, Q7 and Q17 the zoomed-view range and the pitch ladder, Q12b the map
marker. With the two takeoffs (D101, D4 and Q16) nine of the 31 repairs change anything we can run. **The other 22 change no route or
flight we have**: Q23 D18 Q13b Q4 Q22 Q21 Q13a Q20 Q19 Q18 Q15 Q14 Q12 D1 D1TTL D11 D5 D12 D34 D8 D3 D6. By the rule above they are Suspected, not Confirmed: each has its staged check and no flight in which it matters, so they
stay on (the owner's policy, confirmed on 1 Nov 2026 at 22:45 when asked whether to make them opt-in: keep them on) until a flight shows what they do or they are retired as Q11 was. D6 was subsequently retired. The next step is a flight that reaches each
one, found by what it repairs (the cannon, the destroyed-object table, END's tally, the debrief), held against GOG's DOSBox
(`tools/dosbox_flight.py`).

A fix with no effect here is not thereby proved useless: it needs its own route (for example the cannon, a destroyed-object table
or END's tally). The audit's use is the other direction: a fix that does change a flight is the one to hold against the original
(GOG's DOSBox through `tools/dosbox_flight.py`), which is how Q11 was caught and retired.

## How a fix attaches

The recompilation keeps the original's behaviour as the reference, and every
fix is optional, so a player can always choose 1:1. All three mechanisms are
implemented in `src/fixes/fixes.c`; the run-time side is in
[architecture.md](architecture.md#the-run-time).

A replay runs the fixes its log header records (`# f117r-fixes ...`), so that it reproduces the session; `--fix` and
`--fixes` on the command line only add to them, and the app says so when they would have differed. To replay with the
command line's set instead (for example `--fix none` to see the original), add `--replay-fixes cli`. To compare one fix, edit it out
of a copy of the log's header line.

1. **Data patches** (D4's world half, D108, D109 and SEA): bytes corrected as the file is read,
   through the machine's `file_data` hook, each pinned by file name, size
   and the byte it replaces. The code is untouched.
2. **Host-side fixes** (D11 in the emulated PC's file layer, D107 in the sound
   mix, D199 in the Macintosh graphics): invisible to the program.
3. **Code overrides** (every other fix, including D4's table half): a
   hand-written C function registered for a module address replaces that
   address's code under either engine (mechanism in `src/recomp/recomp.c`).
   Each is pinned by hash to the shipped file it was written for and
   switched at run time. The recompiler reads the override table
   (`recompiler/recomp.py`) and gives each overridden address a region of
   its own, so nothing else is interpreted because of it. A matched routine
   with an enabled fix's site inside it declines (`fix_inside` in
   `src/matched/matched.c`), so the translated original runs around the fix.
   Without that line the matched body runs straight past the fix in the app
   while any test that starts at the fix passes. `tests/test_fix_guards.py`
   finds such fixes. On 23 December it found D122's release half and D175,
   D176, D177 and D177R among the new ones, and `QUIZ` (START `001D`) among
   the old; all are guarded now. How `QUIZ` behaved in the app before was
   not tested.

With a fix off, its override declines and the original code runs.
