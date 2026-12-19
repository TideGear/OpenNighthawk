# Emulated CPU speed and VGAME's frame-rate controller: measurements

How the emulated machine's speed changes the original game's frame rate,
world clock and combat, and how the normal-play cadence was chosen. The
defects and fixes these measurements support are in [bugs.md](bugs.md) (D1
and its family). Each section gives the setup, the key figures, the
conclusion and where the evidence is. Private evidence lives under
`D:/f117-gate/` as cited.

## Current conclusions

- **Normal play (owner, 18 October 2026).** The app (`f117a`) runs at 60
  million instructions a second with D1REAL at S 15, 15 normal / 30
  compressed updates/s
  ([production candidate](#production-fifteen-step-candidate-accepted-18-october),
  [broader validation](#fifteen-step-play-mode-validation)). Normal play enables every
  fix, D1REAL and D1PROX included (owner, 17 October; thirty-three now: Q11 was retired on 1 November). With
  D1REAL the world clock runs at real time while the emulated CPU keeps up:
  60 MIPS does in every validated scene; 40 falls behind in North Cape's
  compressed flight.
  The reference runner `f117run` defaults to GOG DOSBox's 9 million and
  routes keep their recorded settings.
- **Measurements of the original's controller** below were taken with fixes
  off, the default of `f117run`, the machine API and these tools; in the app
  use `--fix none`.
- **No CPU speed keeps the world clock at real time** under the original's
  adaptive controller: about 1.29 times real time at GOG's 9 MIPS on the
  parked jet, about 1.11 from 16 MIPS up, and 1.17 to 1.31 for the original
  on 86Box's 386 and 486 profiles ([86Box](#original-game-clock-on-86box-17-october-2026)).
  D1REAL gives 1.000
  ([real-time cadence](#optional-real-time-cadence-10-oct-controlled-airborne-checks-complete)).
- **D1's reported 15-to-3 swing is not reproduced** in 199 flights (3-40
  MIPS and the 386 profile): the model that predicted it left out the
  original's frame wait.
- **Combat.** Without fixes, higher speeds give fewer proximity bursts and
  less damage on matched missions. With all five D1-family options at the
  eight-step cadence and a step-aligned pilot, 12 matched pairs at 9 and 20
  MIPS show no high-speed enemy weakness; this is not a proof of equivalence
  in every battle, and the matched cross-speed cohort has not been repeated
  at fifteen steps.
- **The S self-calibration audit candidate is closed**: S never exceeds 15
  in direct measurement ([audit](#ss-self-calibration-audit-10-oct-closed)).

Reproduce the basic sweep with
`py tools/speed_sweep.py --data D:/GOG/F-117A --out DIR --speeds 3 5 7 9 14 16 20 40 386 --seconds 300`
(each route's 9 MIPS run first, then the others; `--table-only` reprints the
tables).

## The controller (read from the VGAME listing)

- **Frame loop** `0x1BCE`: `[0x262A]=1` at `0x1BFA`, player flight `0x1EB0`,
  mission `0x3ADA`. The frame counter `[0x3D8E]` steps once a frame
  (`0x4359`); the mission clock `[0x9912]` steps once every S frames
  (`0x436C`). `[0x3DA6]` (`0x4423`) counts the same frames, reset each
  window.
- **Game tick** `0x1E79` (from the IRQ0 handler `0x1C9B`): `[0x2646]`,
  `[0x264A]`, `[0x2648]` +1. The timer is calibrated against vertical
  retrace at install (`0x1D88`: reload `[0x2632]` = 17024, 70.09 Hz,
  accepted by the 4..6 check at `0x1DE4`). Every 20th tick `0x1D01` polls
  until retrace and restarts the PIT there; if it had to wait (CX non-zero,
  `0x1D7A`) it increments the divider `[0x2640]` (`0x1D82`), so the next
  interrupt is not a game tick. Measured game ticks a second: 70.08 at 7-8.5
  MIPS, 67.9-68.2 at 9-10, 66.75-66.8 at 11 MIPS and up (20 ticks per 21
  frames), 69.2 on the 386 profile.
- **Controller** `0x441D` (every 4S frames): `ticks = [0x2646] + 2S(1 -
  2[0x43E8])`, floor 4; `rate = 960S / ticks`; S becomes `(rate+2)>>2` when
  `|4S - rate| > 3`; `0x0D441` clamps S to `[4 - [0x3DA8], 15]` and sets
  `[0x43E8]` = `clamp((9 - 120/S)>>1, 1, 4)` only when the raw S was above
  15, else 0.
- **Frame wait** `0x0409`: `push [0x43E8]; call 0x04C7`, which spins until
  the tick byte `[0x264A]` has advanced by `[0x43E8]`. Traced in this build
  at 40 MIPS (`boot_to_flight`, no fixes): `0x441D`, then `0x0409`, then
  `0x04C7` spinning while `[0x264A]` goes 133, 134, 135 (`[0x43E8]` = 2),
  about 1.0 M of the frame's 2.4 M instructions. A second wait, `0x0D866`
  on `[0x262A]`, holds each frame's sky draw to the next game tick.

**Why S lags the frames drawn.** At equilibrium S is about `60F / (R + F/2)`
for F frames a second and R game ticks a second: the controller assumes 60
ticks a second (240 per 4S frames) while the retrace-locked tick is
66.75-70.1, and the `+2S` term adds half a tick a frame. With S below F,
every per-second quantity divided by S (and the mission clock) runs F/S
times real time: 1.29 at GOG's 9 MIPS on `boot_to_flight` (S 9 at 11.6 fps).
When the raw S passes 15, `[0x43E8]` both adds that many ticks of wait to
each frame and removes them again from the measurement, so S stays clamped
at 15 and the frame rate settles near 16.7; the world then runs 16.7/15 =
1.11 times real time. On the parked jet that happens from 16 MIPS up; most
airborne scenes are already there at 9 MIPS. At 66.75-70.09 Hz a four-tick
wait alone is about 16.69-17.52 fps, not 15.

**D1's oscillation is not reproduced.** No run at 3 to 40 MIPS or on the
386 profile showed S fall from 13 or more to 5 or below (`swings` 0 in all
199 flights). The `[0x43E8]` wait keeps the window's ticks above the
correction, so the unsigned underflow the old D1 entry described cannot
occur in the original's own loop; the Reimp's sweep that predicted it ran
the controller without the `0x0409` wait (Reimp `src/core/compose.h:166`).

## Results (300 s flights, no fixes, recomp engine)

Two routes (S and `[0x43E8]` as % of samples where mixed; clock is mission
seconds per emulated second; ticks are game ticks a second):

| route | speed | fps | S | [0x43E8] | clock/s | fps/S | ticks/s |
|---|---|---|---|---|---|---|---|
| boot_to_flight | 386 | 6.91 | 5 | 0 | 1.383 | 1.382 | 69.20 |
| boot_to_flight | 3 | 4.23 | 4 | 0 | 1.058 | 1.058 | 69.58 |
| boot_to_flight | 5 | 6.88 | 5 | 0 | 1.373 | 1.375 | 69.88 |
| boot_to_flight | 7 | 9.87 | 8 (89%), 7 | 0 | 1.254 | 1.250 | 70.09 |
| boot_to_flight | 9 | 11.60 | 9 | 0 | 1.288 | 1.289 | 67.89 |
| boot_to_flight | 14 | 16.68 | 13 | 0 | 1.281 | 1.284 | 66.75 |
| boot_to_flight | 16 | 16.68 | 15 | 1 | 1.112 | 1.112 | 66.75 |
| boot_to_flight | 20 | 16.72 | 15 | 2 | 1.115 | 1.115 | 66.75 |
| boot_to_flight | 40 | 16.69 | 15 | 3 | 1.115 | 1.113 | 66.75 |
| middle_east_strike | 386 | 6.35 | 5 | 0 | 1.271 | 1.270 | 67.42 |
| middle_east_strike | 9 | 16.91 | 15 (95%), 8 | 2 (80%), 1, 0 | 1.159 | 1.145 | 68.06 |
| middle_east_strike | 14 | 16.82 | 15 (95%), 13 | 3 (95%) | 1.132 | 1.129 | 66.78 |
| middle_east_strike | 16 | 16.86 | 15 (95%), 13 | 3 (94%) | 1.136 | 1.131 | 66.78 |
| middle_east_strike | 20 | 16.73 | 15 | 2 | 1.115 | 1.115 | 66.78 |
| middle_east_strike | 40 | 16.71 | 15 | 4 (95%), 3 | 1.112 | 1.114 | 66.78 |

Means over the nine typed flight routes (`boot_to_flight` and the eight
theatre routes):

| speed | fps | S (frame-weighted) | clock/s | fps/S |
|---|---|---|---|---|
| 386 profile | 8.60 | 6.79 | 1.284 | 1.276 |
| 3 | 8.80 | 7.18 | 1.246 | 1.218 |
| 5 | 11.28 | 8.83 | 1.318 | 1.290 |
| 7 | 13.11 | 10.83 | 1.238 | 1.225 |
| 8 | 15.98 | 13.28 | 1.235 | 1.216 |
| 9 (GOG) | 16.27 | 14.10 | 1.172 | 1.160 |
| 10 | 16.52 | 14.27 | 1.173 | 1.163 |
| 12 | 16.35 | 14.24 | 1.155 | 1.152 |
| 14 | 16.77 | 14.49 | 1.162 | 1.162 |
| 16 | 16.79 | 14.96 | 1.123 | 1.123 |
| 20 | 16.75 | 14.99 | 1.118 | 1.118 |
| 40 | 16.64 | 15.00 | 1.108 | 1.109 |

Above 8 MIPS the frame rate depends on the scene far more than on the speed:
in the air most routes already draw about 16.7 frames a second at 8-9 MIPS
(S 15), while the parked jet draws 11.6 at 9 MIPS. No speed gives a clock
ratio of 1.00; on the 386 profile the original runs its world about
1.28-1.38 times real time.

**Caveats.**

- **Missions differ by speed** below 9 MIPS, on the 386 profile and on some
  routes above 9 (the table flags DIFFERENT MISSION): the front end's timing
  seeds the generator. The timing figures are not affected; the engagement
  figures are.
- **All AI, launches and guidance run per drawn frame scaled by S**, not on
  the tick (VGAME `0x5046`, `0x5852`, `0x683E`). This sweep's launch counts
  are too sparse to compare speeds; combat is measured by the threat-profile
  sections below.
- **Not run:** a GOG DOSBox measurement of the game tick rate in flight
  (this machine loses one tick in 21 frames at 11 MIPS and up; whether
  DOSBox does depends on its interrupt latency at the retrace poll).

## D1 follow-up (9 October 2026)

**Setup.** 90 flights: all nine typed routes, 300 guest seconds, at 9, 12,
16, 20 and 40 MIPS, with and without D1:

```
py tools/speed_sweep.py --data D:/GOG/F-117A --out D:/f117-gate/speedsweep/d1 --speeds 9 12 16 20 40 --fix none D1 --seconds 300 --jobs 16
```

**Result.** No errors and no 15-to-3 swing. All nine D1 flights at 9 MIPS
have exactly the same final hashes as their unfixed baselines: the fix is
inactive there. Means over complete flights (first five seconds left out):

| MIPS | complete pairs | no fix: fps / S mean / clock per second | D1: fps / S mean / clock per second |
|---|---|---|---|
| 9 | 9 | 16.273 / 14.100 / 1.1718 | 16.273 / 14.100 / 1.1718 |
| 12 | 9 | 16.347 / 14.241 / 1.1552 | 11.601 / 9.000 / 1.2882 |
| 16 | 9 | 16.793 / 14.957 / 1.1232 | 11.600 / 9.000 / 1.2882 |
| 20 | 9 | 16.753 / 14.989 / 1.1179 | 11.600 / 9.000 / 1.2882 |
| 40 | 8 | 16.716 / 15.000 / 1.1144 | 11.600 / 9.000 / 1.2882 |

Korea at 40 MIPS leaves VGAME for END after about 40-45 sampled flight
seconds with and without D1; those two short flights stay in the raw data
and are left out of the means. Mission identifiers differ across speeds, so
these figures establish pacing, not combat.

**Conclusion.** D1 reproduces the parked jet's GOG pacing on fast machines,
not every scene's GOG pacing. In complete flights it reduces frames drawn
but speeds the world clock up relative to the same fast CPU without the fix.
It does not make the world run at real time.

## Control-response measurements

**Setup.** `tools/stick_response.py` (`--ips`, `--fix`, `--time-us`, a typed
`--front-route`) records raw pitch and roll after 200 ms stick taps, with
mission identifiers and early exits. To fly one mission at every speed, the
boot clock is offset by 0, 110, 110, 220 and 330 ms at 9, 12, 16, 20 and 40
MIPS: START seeds its generator from the BIOS tick (`0x7379` calls `0x8607`,
then srand `0x96BC`), and these offsets give the same mission in all ten
flights without writing guest memory. Example (40 MIPS with D1):

```
py tools/stick_response.py --machine machine --data D:/GOG/F-117A --out OUT --ips 40000000 --fix D1 --front-route tools/routes/middle_east_strike.args --time-us 700000000330000
```

**Result** (original angle units, 65536 a turn):

| MIPS / fix | taps measured / planned | S during taps | pitch deltas | roll deltas |
|---|---|---|---|---|
| 9 / none or D1 | 29 / 30 | 14, 15 | -505, -255, -116 | -1787, -1794, -905 |
| 12 / none | 27 / 30 | 15 | -378, -272, -193 | -1789, -1801 |
| 12 / D1 | 24 / 30 | 9 | -421, -224 | -1989, -1992 |
| 16 / none | 24 / 30 | 15 | -379, -259 | -1789, -2400 |
| 16 / D1 | 24 / 30 | 9 | -427, -269 | -1990, -1992 |
| 20 / none | 24 / 30 | 15 | -382, -357 | -1790, -2397 |
| 20 / D1 | 29 / 30 | 9 | -420, -191, 240 | -2983, -2986, -2991 |
| 40 / none | 23 / 30 | 15 | -382, -305 | -1788, -1795 |
| 40 / D1 | 24 / 30 | 9 | -419, -221 | -1988, -1992 |

**Conclusion.** Unfixed pitch and roll responses fall within the same spread
at 9, 16, 20 and 40 MIPS. These are responses of progressively diverging
flights, not identical starts, so they do not establish a safe speed. A
typed 386 run selected another mission and never left the ground, so there
is no airborne 386 comparison. Artifacts:
`D:/f117-gate/speedsweep/controls-typed`, `controls-aligned`.

## Actual 15 FPS limiter experiment (9 October 2026)

**Setup.** An isolated build changed only D1's frame cap (`D1_FPS_X10` in
`src/fixes/fixes.c`) from 11.6 to 15 fps, inactive at 9 MIPS and below; this
is not the shipped D1. 45 fixed flights (nine routes at 9, 12, 16, 20, 40
MIPS, 300 s) against the D1 follow-up's unfixed rows. Source delta, command
and DLL hash: `D:/f117-gate/speed15/experiment.json`.

**Result.** No errors or swings. Means over complete flights:

| MIPS | complete flights | drawn FPS | S mean | mission seconds per emulated second |
|---|---|---|---|---|
| 9 (cap inactive) | 9 | 16.273 | 14.100 | 1.1718 |
| 12 | 9 | 14.794 | 11.868 | 1.2464 |
| 16 | 9 | 15.000 | 12.000 | 1.2501 |
| 20 | 9 | 14.999 | 12.000 | 1.2509 |
| 40 | 8 | 15.000 | 12.000 | 1.2500 |

All nine 9 MIPS hashes equal the baselines, and interpreter and recompiled
runs of two routes at 40 MIPS agree on all 30,000 observation rows and the
final hashes (`D:/f117-gate/speed15/pair-interp/`).

**Conclusion: rejected.** A 15 fps cap does not make the clock real: S
settles at 12 (the controller's `60F / (R + F/2)` is about 12.1 at F = 15,
R = 66.75) and the mission clock runs about 1.25 times real time, worse
than the uncapped 1.12 at 20 MIPS. A cap also cannot raise slower scenes to
15 fps.

## Fast-machine default (9 October 2026)

**Why the app ran at 20 million instructions a second from 9 to 18
October,** with fixes off and no limiter (`MACHINE_APP_IPS` in
`src/machine/machine.h`, now 60 million; `--ips` and `ips =` override it;
`f117run` and every recorded route kept 9 million, so no route hash
changed): on every measured route from 16 MIPS up the game's own clamp holds
S at 15 and the drawn rate near 16.7 frames a second, a clock of about 1.12
at 20 MIPS. A recompiled flight at 9 MIPS then ran at about 68.7 million
instructions a second on the development machine, 3.4 times the 20 million
setting. CPU speed and simulation cadence are separate settings.

**Matrix.** Nine typed routes, eight boot-clock offsets (0, 3, 7, 11, 15, 19,
23 and 27 s, each a different mission seed), 9, 16 and 20 MIPS: 214 flights
of 300 guest seconds, no fixes. A change of speed also changes the seed, so
each speed is compared as a distribution.

```
py tools/speed_sweep.py --data D:/GOG/F-117A --out D:/f117-gate/fastdefault/matrix --speeds 9 16 20 --offsets-ms 0 3000 7000 11000 15000 19000 23000 27000 --seconds 300 --jobs 24
py tools/speed_compare.py D:/f117-gate/fastdefault/matrix/runs.jsonl
```

| MIPS | complete flights | drawn FPS | S mean | swings | mission clock per second |
|---|---|---|---|---|---|
| 9 (GOG pace) | 70 | 15.27 | 12.95 | 0 | 1.202 |
| 16 | 68 | 16.77 | 14.88 | 0 | 1.129 |
| 20 | 70 | 16.77 | 14.98 | 0 | 1.120 |

Combat in this matrix (about a quarter of a launch per flight, player hit in
1-2 flights of 70 at each speed) showed no difference between speeds, but
its observer was later found faulty (next section).

**What this does not establish.** The power is very low: these routes rarely
launch at the player, so a halving or doubling of combat would not show.
The matrix supports "no large change in combat rate or in hits", not
"combat is unchanged"; the controlled threat profile below measures that.
Errors and early exits are all on Korea's route, at seeds where the scripted
front end does not reach VGAME or the mission ends near 40 seconds; both
occur at 9 MIPS too, so they are not speed effects.

## Controlled threat-profile combat measurement (9-10 Oct 2026)

`tools/threat_profile.py` drives VGAME with live telemetry: it approaches
and strikes the primary target as `strike_pilot.py` does, then orbits the
target at a fixed radius and altitude (no enemy site's position is read).
Its first run (144 flights, four theatres, 9/16/20 MIPS) suggested a large
launch deficit at high speed, but its observer hid fresh SA-5 launches at
S >= 14 (lifetimes above 32767), missed burst resets and dropped damage
counters on early exits, and the pilot's timing and orbit steering were
wrong. The corrected cohort below did not confirm the launch deficit, so
that run's figures are void (raw data: `D:/f117-gate/threatmatrix/`). The
tools now use the game's launch counter and valid unsigned lifetimes, and
`tests/test_threat_profile.py` checks the orbit geometry.

## Independent combat investigation (10 October 2026)

**The Reimp's design** (commit `9e0716dc`) separates simulation from
rendering, paces simulation from S and starts S at 5. Its clock tests check
tick counts, not combat; its `frame_weapons.c` keeps the signed lifetime
guard, which its low starting S avoids.

**Mechanisms found** (listing plus staged machines; each is now a fix in
[bugs.md](bugs.md)):

- **Signed lifetime guard (D1TTL).** SA-5 life `150*S*16` is 33,600/36,000
  at S 14/15, but `0x6F19` uses a signed JLE. A natural 600 s Middle East
  flight at 20 MIPS gains an SA-5 burst at 293 s with the fix.
- **Proximity reach shrinks with S (D1PROX).** Reach `(speed<<3)/S` at
  `0x6EF5` is both a tunnelling allowance and the near-miss radius: a staged
  SA-12 at equal geometry damages at S 8 and misses at S 15.
- **Lifetime underflow (D1SLOT).** Seeker-abandoned slots sit at FFFF
  (about 1,100-1,300 slot-seconds over a flight), and launches at `0x54B4`
  and `0x65C3` need their slot at zero life, so one abandoned slot can block
  a launcher. Confirmed in both engines at S 8 and 15.

**Cohort.** Corrected pilot and observer; four theatres; six seed families
(0-12,500 ms in 2,500 ms steps); START clock shifts of +110/+220 ms at 16/20
MIPS make all 24 mission identities match across arms. No guest memory is
staged; early exits stay in. "Damage selections" count damage events, not
impacts (one impact can add difficulty+1).

| Arm | Flights | Early exits | Launches/flight | Bursts/flight | Damage selections/flight | Orbit seconds |
|---|---|---|---|---|---|---|
| 9 | 24 | 9 | 8.5417 | 4.1250 | 8.2500 | 4734.8 |
| 16 | 24 | 5 | 8.4583 | 3.5000 | 7.0000 | 5023.6 |
| 20 | 24 | 6 | 7.7500 | 2.7500 | 5.5000 | 5305.2 |
| 20 + D1TTL | 24 | 6 | 7.7083 | 2.8333 | 5.6667 | 5296.4 |

**Result.** Paired bootstrap (5,000 resamples, 95%), 20 minus 9 MIPS:
launches -0.7917 (-2.0417 to +0.4583), bursts -1.3750 (-2.1667 to -0.6250),
damage -2.7500 (-4.3333 to -1.2500). The earlier launch deficit is not
established; a burst and damage deficit remains, and D1TTL alone does not
close it (bursts -1.2917). Adding the first D1PROX version at 20 MIPS
narrowed it (bursts -0.7500, -1.4167 to -0.1667). A held-out check (seed
families 15000-20000, 12 pairs, 9 MIPS unfixed against 20 MIPS with
TTL+PROX) gave bursts -0.5000 (-1.7500 to +0.6667); pooling all 36 pairs,
-0.6667 (-1.2500 to -0.0833). The first D1PROX version is withdrawn; its
successor is below.

**Reproduce.** `threat_profile.py` into one OUT directory: 9 MIPS offsets
0-12,500; 16 MIPS 110-12,610; 20 MIPS 220-12,720 (and again with `--fix
D1TTL`); all four default routes, `--seconds 600`. Then
`py tools/threat_compare.py OUT/runs.jsonl --shift-ms 16=110 20=220`, which
pairs only identical mission fields and keeps early exits. Artifacts:
`D:/f117-gate/threat-aligned-v5/`, `threat-proximity/`, `threat-heldout/`.

## Cancelled-slot repair and remaining distance defect (10 Oct)

**SLOT cohort.** Four routes x six seed families, TTL+PROX (first version)
with and without D1SLOT at 9 and 20 MIPS; all 24 mission identities match.
SLOT adds +2.1667 bursts a flight at 20 MIPS (95% +1.1667 to +3.2083) and
+2.3750 at 9 (+1.2917 to +3.5000), and fixed traces show no abandoned slots.
With identical options, 20 minus 9 MIPS: launches -0.8333 (-3.0833 to
+1.4167), bursts -0.9583 (-2.2083 to +0.2500), damage -1.9167 (-4.4167 to
+0.5000). Artifacts: `D:/f117-gate/threat-slot/`, `ghost-slot/`.

**Distance probe.** A staged straight pass (SA-12 speed frozen at 28, no
turning, TTL+PROX+SLOT) damages at S 8 and misses at S 15: the original reach
is 28 at S 8 and the first PROX floor only 24, so the first version was
still a speed-dependent band. This led to PROX v2.

**Acceleration probe.** An SA-5 at its normal ground-launch speed 1
(`0x54ED`), terminal speed 28, steering disabled: after two simulated
seconds (16 steps at S 8, 30 at S 15) its speed is 9 against 16. Odd-frame
acceleration at `0x7209`-`0x722B` is not constant per simulated second; it
favours high S, so it cannot alone explain weaker high-speed combat. This
led to D1ACCEL. Artifacts: `proximity-pass-*.json`,
`acceleration-{interp,recomp}.json` under `D:/f117-gate/`.

## Swept proximity and simulated-time acceleration (10 Oct)

**Setup.** D1PROX v2 and D1ACCEL as described in
[bugs.md](bugs.md#d1prox-incoming-proximity-distance-shrinks-with-s). After
two simulated seconds a speed-1, terminal-28 missile reaches 5/9/10/16 at S
4/8/9/15 originally and 10 throughout with the fix, including an S 8-to-15
change in flight. Frozen SA-12 passes at lateral 20 hit at all four S and at
lateral 22/28 miss at all four; the original's outcomes vary, including a
point-sampling miss at S 9.

**Cohort.** 9 and 20 MIPS with TTL+PROX+SLOT+ACCEL, 32 matching mission
pairs:

| Physics v2 arm | Flights | Early exits | Launches/flight | Bursts/flight | Damage selections/flight | Orbit seconds |
|---|---|---|---|---|---|---|
| 9 + TTL + PROX + SLOT + ACCEL | 36 | 22 | 12.1389 | 7.0000 | 14.0000 | 5437.2 |
| 20 + TTL + PROX + SLOT + ACCEL | 36 | 17 | 10.5000 | 5.5556 | 11.1111 | 5441.8 |

**Result.** 20 minus 9 MIPS over 32 pairs: launches -1.4688 (95% -3.1562
to +0.0625), bursts -1.5312 (-2.6250 to -0.5312), damage -3.0625 (-5.2500 to
-1.0625). Physics consistency alone does not close CPU-dependent combat;
the rest came from the simulation cadence and the pilot's input phase (next
section). Artifacts: `D:/f117-gate/threat-physics-v2/`. Staged checks:
`py tools/d1physics_check.py --data DIR --engine ENGINE`, then again with
`--fix D1PROX --fix D1ACCEL`.

## Optional real-time cadence (10 Oct; controlled airborne checks complete)

**Setup.** D1REAL as first built pins S at 8 (4 under the original's 2x
compression) and admits eight simulation frames per machine second; the
pacer keeps elapsed time through overruns, and the original pause and quit
dialog reset its deadline. Its staged clock and dialog checks are in
[bugs.md](bugs.md#d1real-real-time-simulation-cadence) (artifacts
`D:/f117-gate/realtime-checks/`). Fifteen steps replaced eight as the
default on 18 October
([below](#production-fifteen-step-candidate-accepted-18-october)).

**First cohort (five options: TTL+PROX v2+SLOT+ACCEL+REAL).** 24 flights, 12
matching mission pairs, no guest memory staged. S is 8 in every sampled row,
and with the frozen death or exit sequences left out the in-flight clock
runs 1.0001-1.0003 times real time at 8.00 fps: pacing is lossless. Natural
Middle East flights match between interpreter and recompiled code at both
speeds. The burst gap narrowed (20 minus 9: -1.2500, 95% -2.6667 to
+0.1667) but two confounds remained:

- **VGAME's own seed.** VGAME `0xC880` reads the INT 1Ah BIOS tick, stores
  it at DS:9540 and seeds its 32-bit RNG at `0xEE1A`; initialisation
  `0x497D`-`0x4987` draws the initial frame counter from it. Aligning
  START's mission does not align this seed (all 12 pairs differed by 25-33
  BIOS ticks). Delaying only the final hangar confirmation aligns it without
  staging memory.
- **Input phase.** The 200 ms observer sampled different parts of a 125 ms
  simulation step. The step-aligned pilot (`--align-steps`) samples once per
  step and schedules whole-step holds while the guest waits. It is a
  different pilot, so its means are not a before/after comparison.

**Step-aligned cohort.** All 12 pairs have identical START mission
identities and VGAME combat seeds:

| Step-aligned arm | Flights | Early exits | Launches/flight | Bursts/flight | Damage selections/flight | Orbit seconds |
|---|---|---|---|---|---|---|
| 9 + five options | 12 | 6 | 11.0000 | 6.3333 | 12.6667 | 1711.3 |
| 20 + five options | 12 | 7 | 11.0000 | 6.5000 | 13.0000 | 1657.2 |

All 12 pairs have identical launch counts; 11 also have identical bursts,
damage and orbit time. The twelfth (Korea, family 22500) matches through
2,136 samples, then a partial-frame sample changes the feedback pilot's
commands. Paired 20 minus 9: launches exactly zero, bursts +0.1667 (0 to
+0.5000), damage +0.3333 (0 to +1.0000).

**Conclusion.** With the five options at eight steps this cohort shows no
high-speed enemy weakness. It is not a proof that every battle is the same:
CPU execution time still decides which frame reads a key, so whole-flight
cross-CPU determinism is limited by the original's input polling. The
options were opt-in when this ran; normal play has enabled them since 17
October, at fifteen steps since 18 October.

**Reproduce.** The five options, `--align-steps`, seed families 2500, 22500
and 25000 at 9 MIPS and +220 ms boot offsets at 20 MIPS, with these delays
on the final START action at 20 MIPS:

| Route | 20 MIPS launch delays (ms), families 2500 / 22500 / 25000 |
|---|---|
| Middle East | 1813 / 1483 / 1483 |
| Korea | 1813 / 1813 / 1813 |
| Kuwait | 1345 / 1345 / 1345 |
| North Cape | 1758 / 1813 / 1758 |

```
py tools/threat_profile.py --data DIR --out OUT9 --routes middle_east_strike --speeds 9 --offsets-ms 2500 --seconds 600 --align-steps --fix D1TTL --fix D1SLOT --fix D1PROX --fix D1ACCEL --fix D1REAL
py tools/threat_profile.py --data DIR --out OUT20 --routes middle_east_strike --speeds 20 --offsets-ms 2720 --launch-delay-ms 1813 --seconds 600 --align-steps --fix D1TTL --fix D1SLOT --fix D1PROX --fix D1ACCEL --fix D1REAL
py tools/threat_compare.py OUT9/runs.jsonl OUT20/runs.jsonl --shift-ms 20=220 --match-flight-seed
```

`--match-flight-seed` rejects absent or unequal VGAME seeds, and the
comparator keeps step-aligned and earlier pilots in separate arms.
Artifacts: `D:/f117-gate/threat-realtime/` and
`D:/f117-gate/threat-phase-corrected.jsonl` (not `threat-phase.jsonl`, whose
Kuwait seeds differ).

### Comparing fixed cadences (17 October 2026)

**Setup.** An owner-authorised hidden comparison of 8 and 15 updates/s, with
14 as a control because 15 cannot halve exactly under the original's 2x
compression. A private build changed only D1REAL's integer divisor and
fractional pacer. All fixes then in normal play were on except D1, whose
independent 11.6 Hz limiter would otherwise cap both candidates (at eight,
excluding D1 leaves the guest results unchanged). The experimental
eight-step build reproduces the production build's seven clock/dialog cases
and scripted flight hashes exactly in both engines, and every higher-rate
clock, flight, input and isolated weapon result agrees between the
interpreter and recompiled engines.

**At 20 MIPS** the seven-case clock check passes at 8 and 14 Hz. At 15 Hz
only compression fails: S becomes 7 and 70 seconds advance 150 mission
seconds instead of 140 (15/7 = 2.142857x); normal time gives exactly 30
mission seconds and 450 updates in 30 seconds.

| Cadence | Normal updates in 30 s | Mission seconds in 70 s at 2x | Throttle response median / maximum |
|---|---|---|---|
| 8 Hz | 240 | 140 | 64.5 / 112 ms |
| 14 Hz | 420 | 140 | 31.5 / 68 ms |
| 15 Hz | 450 | 150 (fails) | 35.0 / 67 ms |

Response uses 24 normal-input throttle pulses at varied phases, read at 1 ms
resolution; every pulse is observed. It measures guest control state, not
input-to-photon delay or handling, and the sample does not rank 14 against
15; both reduce the wait relative to eight.

**At 9 MIPS** eight still passes, but both higher targets fall behind in the
parked scene: 348 updates in 30 seconds (11.6/s), giving 25 mission seconds
at S=14 and 23 at S=15; both compression cases give 116 mission seconds in
70 seconds. This is an emulated CPU budget limit, distinct from host
rendering.

**Gameplay.** The same normal-input takeoff script reaches a different speed
and climb at about 55 seconds: the cadence changes play, but which cadence
is authentic is not established. In staged boundary fixtures all three rates
hit at offset 20 and miss at 22 and 28 with D1PROX, and the tested missile
accelerates from speed 1 to 10 in two seconds with D1ACCEL; these are not a
recovered warhead radius or proof of identical guidance. Six exploratory
normal-input flights (two missions with their original combat seeds, 20
MIPS, the 5 Hz feedback pilot): all three Middle East flights end early and
all three Korea flights stay active through 600 seconds. Outcomes differ,
and the early endings stay in; they are no lethality or equivalence
verdict.

**Not established.** Cannon behaviour and guidance equivalence: the cannon
probes were unsuccessful and a staged guidance probe did not acquire or
steer. The initial all-fixes cap results and unfinished confounded combat
runs are retained and are not successful tests. Evidence:
`D:/f117-gate/cadence-20261017/` (the comparison excluding D1 under
`without-d1/`); its verdict checks engine agreement and control integrity,
not acceptance of a candidate.

**Outcome.** Of the two higher rates only fourteen's divisor supports exact
2x compression; the follow-up below made fifteen's compression exact.

### Fifteen-step compression follow-up (17 October 2026)

The owner's target is the best stable responsiveness the original could
provide, at a consistent intended world speed across systems; legitimate
bug repairs do not count as unfair advantages, and eight is a tested
compatibility baseline, not a recovered developer target. Two private
prototypes therefore keep normal play at 15 Hz/S15 and work on compression.

**Normal play** gives 450 updates and 30 mission seconds in 30 elapsed
seconds at 20 and 40 MIPS, with interpreter and recompiled hashes identical.
The first prototype's normal-only missile and throttle probes keep the prior
fifteen-step hashes (24 throttle pulses, median 35 ms, maximum 67 ms), and
both normal-input flight scenarios keep their hashes and agree between
engines (Middle East `1936ec547dcedc78`, Korea `8e612cbc086ebd5f`).

- **15 Hz/S15 normal, 14 Hz/S7 compressed: rejected.** All seven settled
  clock/dialog cases pass at 20 and 40 MIPS, as do six compression round
  trips measured after settling, but a 120-transition normal-input stress
  run advances 82 mission seconds in 48 elapsed seconds against 72.469
  obtained by integrating the observed mode (the eight-step control: 72
  against 72.000). The changing global-counter divisor and pacing phase
  would need further correction.
- **15 Hz/S15 normal, 30 Hz/S15 compressed (constant step, keeping the next
  deadline): fails the stress test.** At 20 MIPS the parked scene cannot
  supply 30 updates/s: the 70-second compressed window produces 1,636
  updates / 109 mission seconds, then the restored normal window catches up
  (234 updates / 15 mission seconds in ten elapsed seconds). At 40 MIPS the
  seven steady cases pass (2,100 updates and 140 mission seconds in 70
  compressed seconds) and so do six settled round trips, but rapid toggling
  loses 1.957 mission seconds (68 counted against 69.957 integrated): an
  old-rate deadline does not keep the remaining fraction of a step.
- **Corrected constant step: passes.** At the existing rate-change hook,
  the deadline's remaining time (or overdue work) is scaled by old/new
  cadence. At 40 MIPS all seven clock/dialog cases, all twelve settled
  windows in six round trips and all 120 rapid transitions pass, with every
  case and final hash equal between engines; the rapid test counts 68
  mission seconds against 68.012 integrated (mode sampled every millisecond),
  within the integer counter's resolution. Normal-flight clock hashes are
  unchanged, and twelve final consistency/acceptance checks pass
  (`constant-step/phase-corrected/verdict.json`).

So fifteen-step normal timing is viable with constant-S compression and
enough execution capacity; 40 MIPS was the tested configuration, and
deadline arithmetic does not repair the 20 MIPS capacity failure. Both
private pacers pass 32 simulated hour-long fractional-clock schedules,
event waits, state-copy, overrun and reset checks. Fixes-off boot/quit runs
keep all 54 checkpoints and the final hash between pre-experiment and
candidate libraries and both engines (reference captures compare actual
stops; see [repeated-processes.md](repeated-processes.md#practical-traps)).
D1 is excluded (its 11.6 Hz limiter conflicts); the other fourteen fixes
then in normal play are on. These tests establish consistency, not
developer intent. Evidence: `D:/f117-gate/cadence15-followup-20261017/` (the
constant-step variant under `constant-step/`).

### Production fifteen-step candidate (accepted 18 October)

**Outcome:** after the [broader validation](#fifteen-step-play-mode-validation) the owner
approved 15 Hz / 60 MIPS as the application default. `--sim-hz 15` selects an
explicit per-machine cadence state: S15 at 15 normal / 30 compressed actual
updates/s, phase rescaled on compression changes, D1's independent cap
bypassed while D1REAL runs at fifteen. Eight keeps its old limiter behaviour
and legacy log format. Input recordings carry the cadence; replay headers
take precedence over CLI/config, absent headers mean eight, and unsupported
or duplicate headers fail.

What the evidence shows (private evidence under
`D:/f117-gate/cadence15-production-20261017/` and `...-20261018/`, notably
`flight60-review.json`, `clock60-verdict.json`,
`candidate60-presentation-verdict.json`, `gate-final/presentation-verdict.json`,
`live-airair60-baseline-verdict.json`, `display60-airair-live/`):

- **Clock.** All-fixes checks at eight (20 MIPS) and fifteen (40 and 60 MIPS)
  agree between the interpreter and the recompiled code: seven
  normal/compressed/dialog cases, twelve settled transitions and 120 rapid
  changes. Fifteen gives 450 updates / 30 mission seconds in 30 seconds
  normally and 2,100 / 140 over 70 compressed seconds; its rapid test records
  69 mission seconds against 68.083 integrated seconds (within counter
  resolution). Eight's case hashes equal the earlier default-fixes results.
- **40 MIPS is not enough.** Twelve flights (Korea, Kuwait, North Cape;
  normal and compression-requested; both engines) agree exactly, but North
  Cape has an undamaged airborne compressed window with 272/300 updates and
  18/20 mission seconds. The 40-MIPS ten-minute compression, 991-frame
  scan/interp/rerun and hidden app checks pass; they do not erase that failure.
- **60 MIPS passes.** Both engines pass ten compressed minutes (18,000 updates,
  1,200 mission seconds), seven clock/dialog cases, twelve settled transitions
  and 120 rapid changes; four-region mixed flights (1,906.8 observed seconds,
  73 enemy launches) agree in states, inputs, CSVs and windows, all 176
  airborne windows passing, four fully compressed. Compression is usually
  cancelled by the original's enemy-awareness and weapon code, so this is not
  sustained 30-Hz combat coverage. Full North Cape scan/interp/rerun keeps
  6,681 logic frames exact (29,729 extra isolated draws). More instruction
  reserve is not a literal period-hardware equivalence.
- **Display.** The first native 4K60 capture at this default (a six-minute
  type-5 pursuit) kept every logic frame exact but failed pacing; the
  presentation repairs fixed it with the limits unchanged (figures in
  [presentation.md](presentation.md#fullscreen-4k60-timing-and-the-threaded-presentation)).
  Sky screenshots timed out, so no visual-motion judgement is claimed; the
  type-5 engagement is not the older type-6 trace, and the results do not
  show that cadence caused the earlier failure.
- **Retained failures and limits.** One Middle East compression-requested
  window failed (142/150 updates; impact and full damage) while the 66 fully
  airborne windows passed. The derived old fixed-control fixture ends in END
  after about 161 flight seconds and is invalid for the objective-memory
  assertion.

## Fifteen-step play-mode validation

Measured 18 October 2026.

Normal play runs at **15 updates/s at normal speed, 30 during 2x
compression, S=15 and a 60-MIPS virtual instruction budget** (owner, 18
October 2026). These hidden checks are the evidence for that default. They
test capacity, determinism and presentation; they do not recover an
undocumented historical fixed target or equate virtual MIPS with a period
CPU. They ran before the default changed, with no runtime change, and with
the fifteen fixes normal play had then (D1, D1TTL, D1SLOT, D1PROX, D1REAL,
D1ACCEL, D2, D3, D4, D5, D6, D8, D11, D12, D34); the nineteen added on 25
October, which brought normal play to thirty-four ([bugs.md](bugs.md); thirty-three since Q11 was retired on 1 November), were
not part of them. The previous eight/20 mode stays available
(`--sim-hz 8 --ips 20000000`); reference runners and legacy recordings keep
their own defaults. 15/40 is not used: its undamaged compressed North Cape
capacity failure stands
([above](#production-fifteen-step-candidate-accepted-18-october)).

Evidence: `D:/f117-gate/cadence15-broad-20261018/` (B below);
`B/acceptance.json` records the technical acceptance, the recommendation and
the limits. The API and runners were frozen at `2245c14` and stayed
unchanged. Only ordinary controls are recorded, observations are read-only
and both engines run every case: no invulnerability, memory staging, change
to compression cancellation or relaxed acceptance threshold.

### Timing windows

All twelve interpreter/recompiled pairs agree on final state, timing windows,
recorded inputs and sampled telemetry. The rule: S must stay 15; each settled
ten-second window allows at most 1.1 updates or mission seconds from the rate
implied by its actual duration and observed mode; every selected sample must
be at least 100 feet above terrain, with positive signed height; a request
for compression is never counted as mode 2.

The result: **960 airborne windows, 9,600 unique checked seconds (160
minutes), zero cadence failures**, including **2,140 seconds of actual
compressed airborne flight** (paired engines counted once). Every normal
window has exactly 150 updates / 10 mission seconds and every compressed
window exactly 300 / 20: **176,100 checked updates**, with no lost update or
mission-second deficit.

| Case | Checked airborne seconds | Compressed seconds | Outcome |
| --- | ---: | ---: | --- |
| Middle East, new seed | 350 | 0 | 22 enemy launches; natural early ending |
| Korea, new seed | 470 | 0 | 18 launches; natural early ending |
| Kuwait, new seed | 440 | 0 | 23 launches; natural early ending |
| North Cape, new seed | 420 | 0 | 14 launches; natural early ending |
| Home-orbit attempt, seed 0 | 1,160 | 0 | 74 launches; full 20-minute limit |
| Home-orbit attempt, seed 3000 | 1,160 | 0 | 32 launches; full 20-minute limit |
| Clean cruise, Central America | 1,150 | 1,070 | Full 20-minute limit; no enemy launches |
| Clean cruise, North Cape | 1,150 | 1,070 | Full 20-minute limit; no enemy launches |
| Strike and attempted return | 1,760 | 0 | Two releases, one primary hit/credit; return incomplete |
| Landing | 1,020 | 0 | Successful home landing and normal debrief handoff |
| Air-to-air type 5 | 430 | 0 | Shot down; no player release or objective credit |
| Air-to-air type 7 | 90 | 0 | Early ending; no player release or objective credit |

- **Exposure.** The exposure cases contain **183 official enemy launches**;
  the mission pilots' enemy launches were not counted separately. Damage and
  terminal outcomes are in the raw results.
- **Home-orbit attempts** failed as compression fixtures (the original game
  kept normal speed); they count as sustained normal combat, not as a
  compression pass.
- **Clean cruises** fly away from the objective at a requested 12,000 feet
  with ordinary gear, throttle and stick inputs; each exceeds 600 compressed
  seconds.
- **Landing** ends at `79698609194 / a0f5585e5728c15f`, mission result 0,
  pilot status 3 and the normal VGAME exit. The first attempt is retained but
  excluded: its harness scaled the takeoff strings twice and left it on the
  ground; the corrected harness scales executable numeric deadlines
  separately from route strings. Discrete pilot commands hold for 100 ms;
  authored stick/takeoff holds are unchanged.
- **Air-to-air type 7.** An additional pilot released at 4,000 rather than
  2,500 map units with the normal release key; no weapon-rule change or
  successful release is claimed.
- **Compression soak.** Both engines pass 1,800 compressed seconds: exactly
  54,000 updates, 3,600 mission seconds and S15. All twenty
  clock/dialog/transition case hashes agree, including normal/restored rates,
  pause/resume, quit/cancel, twelve settled transitions and 120 rapid changes.

### Presentation

Native 4K60 captures use D3D11 3840x2160 at 59.990002 Hz, vsync on and scale
9, judged by the unchanged checker
([presentation.md](presentation.md#fullscreen-4k60-timing-and-the-threaded-presentation),
which also tabulates their pacing).

- **The repaired six-minute combat capture** passes: all 5,396 logic frames
  and the final state exact, p99 16.9439 ms, no intervals over 25 ms. The
  owner watched part of a later flight and found it fine apart from the
  map-edge specks repaired since; that was a partial visual review.
- **A six-minute Central America excerpt** with 230 checked compressed
  airborne seconds. Before the display test, both scan engines and copied
  rerun match the interpreter's checkpoints and final state: 8,992 exact
  logic frames, 8,990 exact pairs and 25,189 isolated extra draws. The first
  native attempt (`B/display-4k60-compression/`) is invalid and retained: its
  renderer briefly changed to 1920x1080 at 50 Hz during setup, when the owner
  had connected through remote desktop, and the checker rejects ambiguous
  display metadata. The retry (`B/display-4k60-compression-retry1/`) passes:
  21,565 flight pictures, median 16.6678 ms, p99 **16.9220 ms**, maximum
  17.8535 ms, zero intervals over 25 ms, 21.84 ms guest drift and no
  interpolation reversals; all 8,992 logic frames and the final state
  `39987947854 / 9c0d852db7e04a66` match the interpreter reference. It took
  700.30 host seconds including setup.

### Limits

The checks support the cadence's timing and capacity. They do not establish
a successful automated air-to-air mission or a complete strike-and-return
mission; those controller failures are retained. The separate landing
succeeds. Logged submission pacing does not establish perceived motion or
physical panel behaviour.

## Original game clock on 86Box (17 October 2026)

An independent run of the original DOS game, outside the recompilation,
used 86Box's OPTi 495SX / 386DX33 profile with 1 MB RAM, MS-DOS 5.00 and
VGA. The VM ran offscreen on a private disk copy. The harness staged
START's mission RNG seed for a repeatable front end; it applied no game fix
or flight input. After 30 seconds settling, 601 samples covered 119.994917
seconds of 86Box emulated time, measured by its TSC-based hook. The mission
clock advanced 152 seconds: **1.26672 mission seconds per emulated second**.
S stayed 5, the frame counter advanced 764 (6.36694 fps), and the
time-compression multiplier stayed 1 (normal; 2 is accelerated).

This independently confirms a clock mismatch on this hardware profile; it is
not a host stopwatch test or proof of how every period PC behaved. The
sweep's `386` entries above are this project's timing model, not 86Box
measurements. The original's per-second normalization and its
normal/accelerated time controls suggest a real-time goal, but intent
remains an inference, and neither this run nor the GOG S=9 parked baseline
establishes a canonical update rate or warhead radius: D1REAL's cadence
(fifteen steps since 18 October, eight before) and D1PROX's S=9 calibration
are project choices, enabled for normal play at the owner's request.

Evidence: `D:/f117-gate/default-fixes-20261017/clock86/` (`loop.state`,
`samples.json`, `verdict.json`, private profile and trace), with
`analyze_clock86.py` beside it. The verdict was computed offline from the
retained samples, without rerunning the game: the capture's guard wrongly
expected compression 0 (normal is 1).

### Same-scene CPU comparison

A controlled follow-up held the OPTi 495SX chipset, VGA, DOS installation,
game files, mission and parked aircraft state constant, changing only the
processor. Each run uses a private disk copy, settles for 30 seconds, then
supplies 901 samples over three consecutive 60-second windows (180.007
emulated seconds). All eleven recorded scene fields agree throughout every
run, compression stays at 1 and no gameplay fix is applied.

| Processor | S | Actual updates/s | Mission seconds in 180.007 emulated seconds | Clock ratio |
|---|---|---|---|---|
| 386DX-25 | 4 | 5.2276 | 235 | 1.30551 |
| 386DX-33.333 | 5 | 6.3720 | 229 | 1.27218 |
| 386DX-40 | 6 | 7.0053 | 210 | 1.16662 |
| 486DX-25 | 6 | 7.7830 | 234 | 1.29995 |
| 486DX-33 | 7 | 8.7608 | 226 | 1.25551 |
| 486DX-50 | 9 | 11.6718 | 233 | 1.29440 |
| 486DX2-50 | 9 | 11.6718 | 233 | 1.29440 |
| 486DX2-66 | 9 | 11.6829 | 233 | 1.29440 |

There is no exact common multiplier, and the ratios do not approach 1.000
monotonically with speed. The differences are much larger than the
approximately 0.0056 ratio uncertainty from a one-second mission-clock count
over 180 seconds. This is one scene on one hardware family and cannot
establish intent. The 486 processors are Socket 1
parts the motherboard's 86Box definition supports. The basic VGA card was
kept for control, so graphics throughput can limit these results; they do
not show the fastest possible 486 experience. The project's instruction
budgets (60 MIPS in normal play) are not measured equivalents of any of
these processors. Retaining the original clock remains a preservation
choice. Evidence:
`D:/f117-gate/clock-matrix-20261017/{matrix.py,matrix.json,verdict.json}`,
`D:/f117-gate/clock486-20261017/` and `D:/f117-gate/clock486dx2-20261017/`.

**Faster video.** Replacing only the basic VGA with an ET4000AX (1 MB, BIOS
8.01) yields 16.4720 actual updates/s on the DX2-50 and 16.5720 on the
DX2-66, in the same parked scene and windows. S is mostly 13 on the former
(45 of 901 samples at 12), always 13 on the latter; the clock ratios remain
1.27221 and 1.27776. Basic VGA therefore constrained the earlier throughput,
and about fifteen actual updates/s is achievable on these emulated period
configurations. This does not establish S15 as a recovered target, a
hardware ceiling, demanding-scene capacity or equivalence with the
project's instruction budgets. Evidence:
`D:/f117-gate/clock486-et4000-20261017/`; its video BIOS came from the
official 86Box ROM collection, and game data and BIOS images stay private.

## Historical intent and faster-than-real-time simulation (17 October 2026)

The closest contemporary written evidence is the predecessor's designers'
notes. MicroProse's *F-19 Stealth Fighter* manual (1988), in its discussion of
automatic CPU-speed adjustment, says **“the simulation moves at the same
real-time speed”** across a 4.77 MHz 8088 and a 25 MHz 80386; graphics
smoothness and detail are what change. This explicitly states
hardware-independent real-time intent for F-19. Applying that intent to
F-117A is an inference, not a recovered statement about its precise clock or
update frequency. Source:
[original manual, Designers' Notes](https://www.scribd.com/doc/39413077/F-19-Stealth-Fighter).

Deliberately accelerated flight simulations did exist, for different purposes:

- **Travel compression in games:** F-19 and F-117A describe a selectable
  doubling of time, with normal time restored for combat/landing. That explains
  their explicit acceleration control, not an undocumented CPU-dependent
  multiplier at normal speed. [F-117A manual, Accelerate Time](https://steamcdn-a.akamaihd.net/steam/apps/328920/manuals/Manual.pdf).
- **Training at a deliberately higher pace:** a 1994 F-16 simulator study
  used 1.0x, 1.5x, 2.0x and mixed acceleration with 24 mission-capable pilots,
  followed by real-time tests. A later NASA report traces this research to
  Kolf (1973) and Hoey (1976). This establishes intentional faster-than-real-time
  simulation before and around this game's era, but supplies no connection
  to MicroProse's design. [1994 paper](https://ntrs.nasa.gov/citations/19940027968),
  [2000 report](https://ntrs.nasa.gov/search.jsp?R=20000017960).
- **Later games:** *JetFighter III*'s 1996 handbook explicitly defines its
  default as 1:1 real time, with selectable 2x and 3x compression. Modern
  Microsoft Flight Simulator documentation likewise defines simulation rate
  1 as one simulated second per real second, independently of visual frame
  rate. [JetFighter III handbook, Time Compression](https://www.scribd.com/document/505351766/Jetfighter-III-R-D-F-Handbook),
  [Microsoft SDK](https://docs.flightsimulator.com/msfs2024/html/6_Programming_APIs/Environment_Variables.htm).

This search found no primary evidence that F-117A's measured variable
normal-speed acceleration was deliberate. F-19's explicit statement strengthens
the case for real-time intent in this family; it does not prove D1REAL's
chosen cadence, establish a canonical proximity radius, or show that every
original timing discrepancy is an unintended defect.

## S's self-calibration audit (10 Oct): closed

**Setup.** A static sweep of every VGAME place that multiplies S
(`[0x368E]`), using the recompiler's decoder (`recompiler/x86dec.py`) from
all 523 census-known VGAME entries; script
`D:/f117-gate/audit-s-calibration/audit_s_scaling.py`. Most hits are safe
(seconds-to-frames conversions; 32-bit products through the shift helper
`0xEF68`; `0x446C`'s x960 is protected by `sub dx,dx`).

**Candidate.** In the controller (`0x443C`-`0x4488`), a value derived from
`[0x43E8]` goes negative once S > 15 and feeds an unsigned `MUL [0x368E]` at
`0x4447`; an isolated arithmetic trace drives S to 0 for every starting S
from 16 to 40, which would reach the unguarded divide at `0x4435`.

**Result.** `py tools/d1_check.py --data DIR --ips 40000000 --engine interp
--no-fix` measured S over a full 161.66 s flight at 40 MIPS with every fix
off: S = 15 in all 71,852 samples, never above, and the 90-flight D1 sweep's
unfixed 40 MIPS flights showed no fault.

**Conclusion.** Closed, no fix warranted: a raw S above 15 never reaches this
branch in real play. The audit's other candidate, `0x2BFE` inside
`game_input` (a terrain-distance value truncated after a signed IMUL), was
never pursued and remains an open, unweighted lead.

## Era PC clocks (18 December 2026)

Superseded 19 December: the clocks now match 86Box in a low flight ([below](#a-busier-scene-19-december-2026)).
For the era PC speeds (owner issue R115), first: a clock of the DOSBox-style model for each 86Box processor
of the [same-scene comparison](#same-scene-cpu-comparison), chosen to give 86Box's S and frames a
second on the parked jet (`boot_to_flight`, fixes off, 300 seconds, `tools/speed_sweep.py`; results in
`D:/F117A-Scratch-Files/period-sweep`).

| Era PC | 86Box fps / S / clock ratio | Clock | This model fps / S / clock ratio |
|---|---|---|---|
| 386DX-25 | 5.23 / 4 / 1.306 | 3.8 M | 5.24 / 4 / 1.310 |
| 386DX-33 | 6.37 / 5 / 1.272 | 4.5 M | 6.31 / 5 / 1.264 |
| 386DX-40 | 7.01 / 6 / 1.167 | 5.35 M | 7.26 / 6 / 1.210 |
| 486DX-25 (as a 486SX-25) | 7.78 / 6 / 1.300 | 5.75 M | 7.77 / 6 / 1.295 |
| 486DX-33 | 8.76 / 7 / 1.256 | 6.5 M | 8.76 / 7 / 1.254 |

No clock gives both 86Box's S 6 and its 7.0 frames a second for the 386DX-40: S moves from 5 to 6
between 5.25 M (7.01 fps, S 5) and 5.35 M. The 386 cycle profile (`--timing 386`) runs 6 to 10% fast
against these 86Box figures with cached memory (25 MHz 5.55 fps, 33 MHz 6.91, 40 MHz 7.72;
`F117R_TIMING=386dx25` and `386dx40` use 86Box's bus divider for the VGA), and with the board's
uncached memory it is too slow at 25 MHz (4.36 fps) and the sweep's front end does not reach VGAME at
33 and 40. Only the parked jet was compared at first; the busier scene below follows. Some clocks (3.85, 5.3 M) did not reach VGAME in the sweep: its scaled
front-end inputs, not the game.

### A busier scene (19 December 2026)

The closed-loop supply drop (`cargo_pilot`: take-off, a low flight over the Persian Gulf, the drop) flown on
86Box (`tools/b86_cargo_pilot.py`, MS-DOS 5.00 profile, processor changed only) and on this model
(`tools/cargo_pilot.py` at the era clock, the front recording's clocks scaled by clock / 9 M and the take-off
keys at the same emulated seconds). START seeds the mission from the BIOS tick, which a slower front end
reaches later: the boot time was moved back 824 ms (3.8 M) and 275 ms (6.5 M), found by trying whole
ticks, so every flight draws the 9 M mission (objective 3, target 24 at 10496, 3840; 86Box stages the
same seed). Fixes off. Frames a second = mission-clock steps x S, from the 200 ms samples after 5 s.

| Era PC | 86Box fps / S / clock ratio | Clock | This model fps / S / clock ratio | fps |
|---|---|---|---|---|
| 386DX-25 | 4.31 / 3 / 1.224 | 3.8 M | 3.84 / 3 / 1.229 | -11% |
| 486DX-33 | 7.93 / 6 / 1.217 | 6.5 M | 6.56 / 5 / 1.245 | -17% |

Below 600 above ground only: 386DX-25 4.13 against 3.76 (-9%), 486DX-33 7.88 against 6.52 (-17%). The mission
clock ratios agree within 2.3%: S follows the frame rate. In flight the model is slower than 86Box, more
so on the 486, while on the parked jet it matches within 1%: one rate for every instruction cannot fit both.

**Retuned to the flight (owner, 19 December: match the flight, where the game is played).** All five 86Box
processors flown in this scene, and this model at clocks found by interpolation and checked by flying each (the
boot shift found again for each clock, 3 to 13 ticks). The flights are closed-loop, so a clock's figure carries about
1% of noise (7.8 M gave 8.01, 7.85 M 7.98).

| Era PC | 86Box fps / S | Clock | This model fps / S | fps | Parked jet: 86Box / this model |
|---|---|---|---|---|---|
| 386DX-25 | 4.31 / 3 | 4.15 M | 4.25 / 3 | -1.3% | 5.23 / 5.73 (+9.5%) |
| 386DX-33 | 5.49 / 5 | 5.4 M | 5.52 / 4 | +0.5% | 6.37 / 7.30 (+14.6%) |
| 386DX-40 | 5.99 / 5 | 5.8 M | 5.95 / 5 | -0.7% | 7.01 / 7.77 (+10.8%) |
| 486DX-25 (as a 486SX-25) | 6.65 / 5 | 6.55 M | 6.65 / 5 | 0.0% | 7.78 / 8.76 (+12.6%) |
| 486DX-33 | 7.93 / 6 | 7.85 M | 7.98 / 6 | +0.6% | 8.76 / 10.56 (+20.6%) |

The 86Box 386DX-33 flight left VGAME after its 338 s of samples, with the pilot's check "expected one impact"
failing; the rate is taken from the flight before that. At 5.3 M the scaled front end never reaches VGAME at any boot shift
(as in the parked-jet sweep), so that clock is untested. Parked-jet figures: `tools/speed_sweep.py`,
`boot_to_flight`, 300 s, fixes off. Evidence: `D:/F117A-Scratch-Files/era86-1219` (flights, `analyse.py`,
`era_run.py` for one clock: scaled front, seed search, flight; `parked/`).
