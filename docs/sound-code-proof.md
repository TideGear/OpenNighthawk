# What the sound code proves

Claims about the DOS sound drivers and the host's hybrid sound that were checked against the code, not by ear. What is not proved is said at the end of each section. Tools: `tools/sound_id_proof.py`, `tools/sound_dos_calls.py`, `tools/sound_call_returns.py`.

## Every sound id has a handler in every driver

The game asks a sound driver by a far call to its entry 1 with the id on the stack. In `ASOUND.117` (AdLib), `RSOUND.117` (Roland) and `ISOUND.117` (PC speaker) entry 1 is the same routine: ignore ids above 2Dh, otherwise `call cs:[bx + table]` into a 46-entry table of handlers. `py tools/sound_id_proof.py --data DIR --md docs/sound-id-table.md` reads the table from each file and lists the handler of each id 0 to 45 (`docs/sound-id-table.md`). Proved: every id has its own handler in all three drivers; the PC speaker's id 39 is a bare return. Not proved: that the three drivers' handlers sound alike.

## Every sound, platform by platform (audit of 16 December 2026)

Each DOS request was paired with the Mac request made at the same moment in the two programs: the same condition, the same state change and the same neighbouring work. DOS addresses are image offsets; Mac addresses are `CODEnn:offset` in the 2.3.2 program. Sound Blaster has no driver of its own: it is a branch in `ASOUND.117` (`09F2`, taken when SETUP's answer makes `[17F2]` 1 or 2) that sends the speech to the card; its music and effects are the AdLib ones. The three DOS drivers share one id numbering, so one request is the same event on all of them.

On the Mac every request goes to `CODE03:361A` with the id and a second value; flight requests pass a gate (`CODE13:1184`) with the rule of the DOS one (VGAME `D3F9`). The id is used directly as the `snd ` resource number, so an id with no resource is silent. A second value of 2 repeats the sound until it is stopped (`CODE03:370A`).

| DOS id | moment | DOS call sites | Mac | Mac call sites |
|---|---|---|---|---|
| 3 | intro after the logo | PLAYER | none | the Mac has no such request |
| 4 to 20 | flight effects | VGAME, through the gate | 304 to 320 (300 + id) | e.g. 10: `2B14` = `CODE12:34FE`; 14: `2992` = `CODE12:32EE`; 17: `203D` = `CODE12:2616`; 18: `A741` = `CODE10:172C`; 19: `C988` = `CODE13:0376`; 20 with 5 (ejection): `CD04` = `CODE13:08D0` |
| 4 from `765C` | the player's aircraft is hit | VGAME `761A`, with the flag `[991E]` | 325 | the same flag is set at `CODE13:52EC`; its red flash plays the sound (`CODE11:3B64`, `CODE12:651E`) |
| 23 | engine note from the airspeed | VGAME `2805` | none | |
| 24, 25 | engine on, off | VGAME `D41F` | 311 then loop 500; 312 | `CODE13:11BE`; loop started at `CODE03:39A8` |
| 26, 33, 34, 35 | front-end waits, typing, refusal, cancel | START, END | none | |
| 27, 28 | option highlight, map marks | START, END | asked for as 27 and 28, which have no resource: silent | |
| 29 | weapons page, a box is chosen | START | 323 | `CODE05:10B0` |
| 30 | weapons page, a weapon is placed | START | 325 | `CODE05:0F76` |
| 31 in START | launch animation | START `0448` | no request of its own: the title music 200, started with the launch screen, plays over the launch movie | `CODE08:10C2`, `CODE05:1D60`; movie `1F18`, stop `1F3A` |
| 31 in VGAME | bay doors | `C9AE` | 323 | `CODE13:03B2`; same refusal flag (DOS `[3664]` bit 4) |
| 32 | weapon release refused | `76A5` to `76E2` | 307 | `CODE13:5398` to `53F6` |
| 36 | awards music | END | 322, repeated | `CODE07:2CBE` |
| 37 | killed: the cemetery picture | END `0010` | 321 | `CODE07:1A7E` |
| 38 | rescued, or captured (TASS page) | END `0010` | 322 | `CODE07:1A7E` |
| 39 | landed | END `0010` | none | the Mac's landed arm asks for nothing |
| 41 to 45 | radio calls | VGAME `3DEA`, `3DFF`, `40B5`, `4250`, `4377` | the same words, 1000 to 1008 | `CODE05:60FA` and its five callers |

**What this corrected in the host** (`src/host/macsound.c`): the awards music now repeats until the game stops it; 32 had no recording and now plays 307. Checked with `tests/test_macsound.c`, and in replayed flights with `F117_SOUND_LOG`, where each request taken names its recording (37 was requested and taken in a replayed debrief; 32, 36 and 38 have been checked only by the unit test). 

**Where the owner's ear decides (16 December, after hearing every clip on the sound board).** The table gives the Mac's recording of the same moment. The host plays the Mac's recording of the same sound or tune, which differs in three places: 38 plays 200, the same tune (the Mac plays 322 there); the player's aircraft being hit keeps 304, an explosion like the DOS sound (the Mac plays 325); START's 31, the launch animation, plays 323, the recording of the same DOS sound (the Mac has only its title music there).

**Recordings with no DOS moment.** 200 is the Mac's title music, played over its opening (where the DOS intro plays 3, another tune), its credits, and the launch screen and movie. 324 (hangar door) plays once, with a wipe that opens the first picture of a flight (`CODE12:53CE` to `4D96`). The Mac also plays 307 when the countermeasures are empty (`CODE13:6874`), where DOS is silent, and 325 when its pause window opens and closes (`CODE02:6FBC`, `70D8`) and for the Approved stamp (`CODE05:3124`). Since 16 Dec the host can play them where effects come from the Mac, with Mac-only sounds on (off by default: the owner, that evening, "I'm increasingly thinking we shouldn't play the mac only sounds at all, or at least have them off by default"): 324 when VGAME enters its frame loop (`1BCE`, once a flight; its first picture follows), 307 when release_hold (`462E`) finds a countermeasure count at `3668` already zero (DOS shows its message, Mac `CODE13:6874`), and 325 when the pause (`3A4E`, Alt+P) opens and again when it closes (its last call, the engine's restart through `D41F`). The entries are watched and never taken, so the game runs exactly as before. `1BCE` is also the top of the loop, so the door plays only the first time in each flight. Mac engine (off by default) takes requests 24 and 25 from the DOS driver: 24 starts 311 and then the loop 500, 25 stops it and plays 312, and the airspeed note (23) is not mirrored to the AdLib sidecar. DOS asks for 24 again after effects that cut its engine note (each flare), so a 24 while the loop plays is ignored. Checked on the guards' flight of 8 Nov with keys added (Alt+P at 4.2 G, the 1 key forty times from 5.0 G; `F117_SOUND_LOG`): the door once at 1.04 G, the pause at 4.201 and 4.244 G, 307 from the thirteenth flare key on (the twelve flares gone); with Mac engine, 311 at 1.805 G, 312 and 311 round the pause, thirteen later 24s ignored, and with the Mac recordings at volume 0 the DOS mix silent from the engine's start (it had the engine note at 2,000 to 4,400 RMS without the option). The final machine hash at 8.0 G is the same with Mac-only sounds on, off and with Mac engine (`611f3ac8e3c42eaa`). The Approved stamp is on the Mac's Transfer Request form (FORM AF635-ED), when Request Transfer is ticked (the owner found it in a video and heard 325 there); DOS has the same form (START `5BF0`, picture `REQUESTR`), and its accepting event (11h) starts cel animation 7 through `28CE` from `5E19`, the "Transfer Approved By:" signature, which the 62-step wipe then draws. 325 plays when that cel starts (the call's return address `5E1C` tells it from the message panel's cel 9).

**The engine is the one sound where the two designs differ.** DOS re-tunes the engine note to the airspeed every frame; the Mac plays a spool-up, a fixed loop and a spool-down. The host keeps the DOS engine. The Mac's player sends only wait and callback commands, with no rate, pitch or volume command anywhere, so its loop (one plain sample) never changes with speed.

**The engine in every mode** (the driver's own speed word against the airspeed VGAME sent, in a flight read at five clocks):

| mode | the engine note |
|---|---|
| AdLib, Sound Blaster | follows the airspeed (0 to 293 knots seen) |
| Roland alone | follows the airspeed (0 to 292 seen) |
| Roland with AdLib effects (the default with Roland) | the request and its speed go to the AdLib driver; by code, not measured |
| PC speaker | the original stays at 23; with D104 fixed it follows (0 to 289 seen) |
| any of these with Mac recordings | unchanged: 23 to 25 have no recording, so the DOS driver plays them |

**Nothing else makes sound (completeness, 16 December).** PC: of all the programs only START, END, PLAYER and VGAME ask for sounds, and only the sound drivers touch the speaker, AdLib or MIDI ports; a whole run (boot, mission, debrief, front end) with the silent driver made no speaker, AdLib or MIDI output. The logo has its own drivers (`.LOG`) and no Mac counterpart. Ids 1, 21 and 22 have handlers and no caller. Mac: all 33 `snd ` resources of the application are accounted for in the table and the paragraph above; its six movies hold only picture chunks (FLC palette, postage stamp, full and delta frames), though music may play over them; the Sound Manager is called from one segment only.

**The same tunes.** The note streams of the DOS drivers' music were compared: AdLib and Roland play the same tune in the same key for 3, 36, 37, 38 and 39 (each id's best match is itself), and the PC speaker the same for 3, 36 and 37. For 38 the PC speaker's score is low; its opening notes and timing are the same. The PC speaker has no 39. Against the Mac, 322 matches 36 (0.64 AdLib, 0.68 Roland) and 321 matches 37 (0.79, 0.83). 322 is therefore the Mac's awards tune used again for 38, not DOS 38's own tune.

**Defect of the original found here:** the PC speaker's engine note ignores the airspeed ([bugs.md](bugs.md) D104).

## The driver's answer is read only by the busy-poll

Every DOS call site of the sound thunks (60 of them, `tools/sound_dos_calls.py`) was followed to see whether the caller uses AX after the call (`tools/sound_call_returns.py`). Only the three id 2 polls read it (START `30BF`, END `161A`, PLAYER `01D4`: `or ax, ax; jne` until the driver says 0). So a request the host takes itself (a Mac recording, a sound played by the AdLib driver beside Roland) answers AX = 0 and the game cannot tell; the host never takes id 2, which once froze START.

## The radio calls, ids 41 to 45

In `ISOUND.117` the handlers for ids 41 to 45 (`cs:0757`, `0760`, `0735`, `077B`, `0784`; code segment 019Ch in the file image) each load AX = 1F40h (8,000 a second) and a pointer BX to a list in the code segment, then jump to the player at `cs:0AE6`. The player stores BX, and its timer interrupt (`cs:08E7`) steps through the list in records of three words: the end of a stretch of `SPEECH.117`, its start, and a paragraph offset (0 here); a record whose first word is 0 ends the list. Read from the file:

| id | list at | stretches of SPEECH.117 (samples) | the call |
|---|---|---|---|
| 41 | `78D` | 0 to 9250 | primary target hit |
| 42 | `795` | 4216 to 9250 | target hit |
| 43 | `79D` | 9251 to 10571, 12829 to 15653 | good landing |
| 43 | `7AB` | 10572 to 15653 | nice landing |
| 44 | `7B3` | 15654 to 18342, 18343 to 22118 | cleared for take off |
| 45 | `7C1` | 15654 to 18342, 22119 to 26407 | cleared to land |

The handler for 43 takes the first list when bit 0 of `cs:[2]` is set and the second when it is clear; `cs:[2]` is a counter the driver increments in its timer interrupt (`cs:026C`), so the choice is a coin flip made by timing. The cuts are the edges of the nine words of the Mac release (resources 1000 to 1008, 4048, 6787, 9018, 10440, 12738, 15500, 18110 and 21902 samples in at the Mac's 7,418 a second against the DOS file's 8,000: the two sets of edges differ by 0.5 to 1.5 per cent and the file is 26,408 samples against the Mac's 26,169 in all). The words, in file order: primary, target, hit, good, nice, landing, cleared, for take off, to land. The file has no cut between target and hit, so ids 41 and 42 each cover that pair.

`macsound_speech_words` (`src/host/macsound.c`) carries this table, and with `--mac-sounds` a radio call plays the Mac's words one after another (`tests/test_macsound.c`). For 43 the host uses bit 0 of the DOS clock tick (BDA 0040:006C) in place of the driver's own counter. The Roland (`RSOUND.117`, handlers `0577` `0580` `0589` `05A1` `05AA`, lists at `5B3` `5BB` `5C3`/`5D1` `5D9` `5E7`) and AdLib (`ASOUND.117`, handlers `096D` `0976` `097F` `0998` `09A1`, lists at `9AA` `9B2` `9BA`/`9C8` `9D6` `9E4`) drivers were read the same way: the lists for 41, 42, 44 and 45 are identical to the PC speaker's; for 43 both have the same two calls, "good landing" (9251 to 10571, then 12829 to 15653) and "nice landing" (the AdLib driver writes it as two records, 10572 to 12828 then 12829 to 15653: the same two words), and each chooses by bit 0 of its own tick counter (`cs:[0A69]` in the Roland driver, `cs:[000E]` in the AdLib driver; the AdLib driver's odd and even are the other way round from the PC speaker's). So the three drivers say the same five calls with the same words. Not proved: how the speech sounds through each driver (the PC speaker's pulse widths, the others' sampled playback).

**Speech rates.** Measured from the drivers' own writes: AdLib sends one sample every 150 PIT counts (7,955 a second), the PC speaker driver two pulses a sample with a timer count of 79 (7,552 a second); Roland's driver uses the PC speaker in the same way. The Mac recordings run at 7,418. So AdLib speech is about 5 per cent higher in pitch than the PC speaker's, as the owner heard; it is the original's, not the host's. Fix D107 (19 Dec, on with the other fixes) plays the AdLib DAC speech at 7,552 a second: the driver keeps its own timing and the mix plays the samples from a queue, so a word ends about 5 per cent later (0.856 s against 0.812 s for "cleared for take off").

## Stop

Id 0 is the stop request; every driver's handler for it silences its voices. The host now stops the Mac recordings on id 0 too (before, a Mac recording of a skipped cutscene's music kept playing).

## PC-speaker and Roland flight recordings, 4 December

On `651c46d`, recorded two complete training loops using the inputs in
`tools/routes/full_cycle.args`, with SETUP answer 1 for PC speaker or 3 for
Roland. Each recording enters `VGAME.EXE`, crashes the training aircraft,
visits debrief and returns to `START.EXE`. Replaying each recorded input through
the interpreter produces byte-identical speaker, MIDI and OPL logs and the
same final machine hash as the recorded recompilation run at clock 4,000,000,000.
Captures were rendered to 44.1 kHz stereo WAV with the app's `audio_render`
path, including Munt with MT-32 control ROM 1.07 and seed 1 for Roland.

| Driver | `VGAME.EXE` start and exit clocks | In-flight device records | Nonzero in-flight PCM samples | Final hash |
| --- | --- | --- | ---: | --- |
| PC speaker | 2,334,926,175 to 2,557,465,831 | 17,644 speaker | 1,343,590 / 2,180,886 | `98e780fca0494ca0` |
| Roland | 2,331,336,859 to 2,556,695,198 | 2,045 MIDI and 13,049 speaker | 1,429,141 / 2,208,510 | `a93d117723a6c733` |

Verification used the files and numerical PCM checks with no playback.
Physical speaker and MT-32 comparison remain open.
