# Manual errata

Where the printed 1991 manual for *F-117A Nighthawk Stealth Fighter 2.0* (GOG and Steam `Manual.pdf`, 184 PDF pages)
differs from the DOS game (`473.01` to `473.04`).

OpenNighthawk leaves `Manual.pdf` untouched. In the in-game [Manual tab](settings.md#the-manual), pages with a
gameplay-relevant discrepancy show **`F1: note`** in the footer (`R3` on a gamepad, or click the label) so you can
read the correction without leaving the page.

Page numbers below give the **PDF page** first and the **printed page** in parentheses where one is printed (printed
pages usually run two lower than the PDF page). Minor typographical slips and real-world historical or aircraft
background notes that do not affect play are omitted.

---

## Wrong keys and buttons

| PDF (printed) | What the manual says | What the game actually uses |
|---|---|---|
| 19, 45, 48 (17, 43, 46) | Tracking camera: Cam Left `<`, Cam Right `M` | **`M` aims the camera left** (`LEFT`) and **`<` (comma) aims it right** (`RIGHT`), matching the appendix on PDF 176 (p. 174) and the boxed Key Control Card |
| 38 (36) | Cockpit views: View Right `Shift <`, View Left `Shift M` | **`Shift <` looks out the left window** and **`Shift M` looks out the right**, matching PDF 21 (p. 19) and PDF 176 (p. 174). *(In the DOS game the unshifted camera keys and shifted window-view keys really do run opposite ways.)* |
| 24 (22) | Landing gear: `8` | **`6`** raises and lowers the landing gear (`8` opens and closes the weapon bay, as on PDF 20, 50 and 175) |
| 25 (23) | Maps: `F2` | **`F3`** cycles the left MFD maps (`F2` changes the HUD mode, as on PDF 22, 47 and 176) |
| 54 (52) | Fire Cannon: `Backspace` or joystick button `2` | **`Backspace` or joystick button `1`** fires the cannon; button `2` launches the selected weapon, matching PDF 175 (p. 173) |
| 83 (81) | Drop Chaff: `1` | **`2`** drops chaff (`1` drops a flare, matching PDF 27, 52 and 175) |
| 177 (175) | Training teleport: `Alt` + cursor keys | **`Alt+I`, `Alt+K`, `Alt+J` and `Alt+L`** jump north, south, west and east in training (half as far when the satellite map is zoomed in). MicroProse's own `READ.ME` with `473.03` corrects the keys too, but has east and west the wrong way round |
| 177 (175) | `Alt+T`: a mission turned into training "cannot be converted back" | Pressing **`Alt+T` again** switches training's effects (harmless weapons, `Alt+R`, teleport) off |

**Undocumented keys in the original DOS flight program:**

- Listed in MicroProse's `READ.ME` with `473.03` and confirmed in flight: `]` and `[` (zoom the tracking camera in and
  out), `Alt+W` (tracking camera shows the 3D world or a flat picture), `Alt+H` (HUD side posts on or off) and `Alt+C`
  (the view behind the cockpit's top corners, or plain black).
- Not listed there either: `Alt+A` (scene detail master switch), `Alt+F` (frame-rate readout), `Alt+M` (external-view
  readouts), `Alt+S` (recentre joystick), and `Home`/`End` on the navigation display (stepped the mission clock in the
  original; disabled by default under `--fix D119`). `Ins` (stick sensitivity) is only in the appendix on PDF 175.

---

## Tutorial, instruments and flight rules

- **Libya Strike Training starts at Suda Bay, Crete, not on *USS America* — PDF 17, 20–23, 25, 32 (pp. 15, 18–21, 23, 30).**
  Across all DOS releases (`473.01`–`473.04`), Libya Strike Training takes off from the runway at Suda Bay (`22h`),
  strikes Tripoli, visits the missile boat, and lands at Sigonella (`21h`). There is no carrier deck or catapult, and
  because the route uses about 8,360 lb of the 10,000 lb internal fuel load, no extra fuel tank is loaded into the
  weapon bay. *(The carrier tutorial comes from MicroProse's 1988 [F-19 manual](#where-some-of-these-came-from); starting at Suda
  Bay allows new pilots flying the non-carrier Lockheed F-117A mode to fly Strike Training.)* When the secondary objective is to
  photograph the missile boat, bay 2 holds a camera rather than a weapon.
- **Day and night initial HUD colours are reversed — PDF 42 (p. 40).** Every DOS release starts night missions with a
  **white** HUD and daytime missions with a **green** HUD (matching the `"White rectangle"` target-box summary on
  PDF 178). `F4` toggles between white and green at any time.
- **EMV gauge bar directions are swapped on PDF 50–51 (pp. 48–49).** Your own visibility bar extends from the **right**
  and enemy radar signals extend from the **left**, as described earlier on PDF 26 (p. 24).
- **What raises your EMV — PDF 26, 50, 79, 82, 90 (pp. 24, 48, 77, 80, 88).** Speed, bank, open bay doors and the ECM
  jammer count in both versions of the aircraft. **Altitude counts only in the MicroProse version** and **the landing
  gear only in the Lockheed version**. The IR jammer, launching a weapon and firing the cannon never add anything.
- **A pink bar has no effect — PDF 26, 51 (pp. 24, 49).** Pink means that a ground radar is about halfway to seeing
  you. Nothing in the game reacts to it: you are detected when the bar turns yellow (ground) or white (aircraft).
- **Creeping in at 30% throttle — PDF 80 (p. 78).** With flaps out, 30% to 45% power does not keep the aircraft up: in
  test flights below 700 feet it slowed until it stalled at about 110 knots. **50%** holds about 195 knots with an EMV
  just as low.
- **What cancels accelerated time — PDF 22, 40 (pp. 20, 38).** Opening the weapon bay or lowering the landing gear does
  not return the simulation to normal time; `Shift+X`, enemy detection or releasing a weapon does.
- **`Alt+Q` asks before quitting — PDF 40 (p. 38).** Pressing `Alt+Q` prompts `Exit to DOS? (Y/N)` rather than ending
  the flight immediately.
- **`Alt+N` does not stop the mission clock — PDF 177 (p. 175).** Toggling day/night in training locks the daylight
  state, while the mission clock and target deadlines continue to run normally.
- **Vertical velocity ticks — PDF 44, 68 (pp. 42, 66).** One tick (2 pixels) on the vertical velocity scale represents
  about **1,900 feet per minute** (32 ft/s), not 100 ft/min; four ticks are about 7,700 ft/min. Follow the coloured
  landing arrow beside the scale for safe touchdown sink rates.
- **ILS range, glide-slope intercept and neutral bases — PDF 56, 67–68 (pp. 54, 65–66).** ILS guides you to the nearest
  friendly **or neutral** airbase (PDF 56 omits neutral fields, PDF 67 includes them). The ILS bars appear within
  **40 km** north or south of the runway, and from 500–1,000 feet you meet the glide slope **5–9 km** out (at 40 km the
  slope lies near 5,000 feet). On PDF 68 step `4` is skipped in the numbered landing diagram, and `1,000'-1,5000'`
  there should read `1,000'-1,500'`.
- **AIR target box size and cannon sight lookback — PDF 45, 70, 90 (pp. 43, 68, 88).** Weapon effectiveness scales the
  tracking box only in `GND` mode; in `AIR` mode the box size is constant. Without a locked target within 12 frames,
  the cannon sight shows where rounds fired about **1 second** ago would pass, not 6 seconds ago. Cannon shells fly
  for 4 seconds, about 7 km, as on a 1991 PC; in the original game a faster PC cuts that short, to half at 15 pictures
  a second (corrected by fix `D211`).
- **Too low for a safe bomb release — PDF 72, 74 (pp. 70, 72).** Only the ranging bar flashes; the flightpath guide does not.
- **What flashes on the maps — PDF 178 (p. 176).** Your objectives flash on the **satellite map**, not on the tactical
  display. Your own aircraft is a small steady white arrow, not a flashing dot.
- **HUD diagram details — PDF 43, 46 (pp. 41, 44).** Flights start with `GUN 650` rounds (`Alt+R` resupply in training
  sets `GUN 1000`), and the sample HUD drawing on PDF 43 pairs climbing VVI ticks with `-70` to `-90` degree dive
  bars. On PDF 55 (p. 53) the sample Waypoints CRT prints leg times 26:45 apart as `28` minutes and draws two white
  fuel bands where the game draws one.
- **Wide-angle field of view — PDF 38 (p. 36).** `C` widens horizontal field of view from about 64 degrees to about
  **103 degrees** (halving focal distance), rather than 120 degrees.
- **Lockheed F-117A daytime sorties — PDF 31 (p. 29).** Selecting the Lockheed F-117A generates night missions **9
  times in 10** rather than exclusively at night (MicroProse mode generates night missions about 7 times in 10).
- **Awards — PDF 58 (p. 56).** The Overseas Ribbon (Long Tour) is awarded after **10** missions, not 15. Combat
  Readiness is a **ribbon** awarded for completing a training mission. Aircraft damage does not reduce mission score.

---

## Mechanics described in the manual that are not modelled

Several passages, some [carried over from *F-19 Stealth Fighter*](#where-some-of-these-came-from) and some perhaps
written as real-world flavour, describe penalties that the DOS simulation does not implement:

- **Gear and flaps cannot be torn off by airspeed — PDF 20, 50, 63 (pp. 18, 48, 61).** Extending either at high speed
  only adds drag (and flashes the gear light above 250 knots).
- **The IR jammer costs no airspeed — PDF 27, 52, 84 (pp. 25, 50, 82).** Switching on the IR jammer (`3`) does not
  slow the aircraft by 15%; its automatic shut-off after about 20 seconds works as printed.
- **No random system malfunctions — PDF 53, 54 (pp. 51, 52).** Systems are damaged only by enemy missiles, cannon fire
  or your own bomb blast (the blast danger zone scales by opponent skill from `0` on Green to `3,072` feet on Elite,
  PDF 72–73). The cannon itself can never be damaged.
- **Bailout survival does not test altitude — PDF 50 (p. 48).** Ejection survival (`Shift+F10`) depends only on low
  airspeed and near-level pitch and bank, whether at 400 feet or 25,000 feet.
- **No missile or weapon altitude ceilings — PDF 143, 150–151, 158–164 (pp. 141, 148–149, 156–162).** Neither enemy
  SAMs/AAMs nor player weapons enforce a maximum ceiling in flight (`Max Alt` and `Max Launch Altitude` columns are
  reference flavour only; laser-guided bomb minimum release height is 1,000 feet level or 500 feet in a toss, PDF 23 vs
  139/152).
- **No post-release attitude limit during toss bombing — PDF 71 (p. 69).** Weapon release is refused beyond 67.5
  degrees of bank, but once a laser-guided bomb is away, banking or pitching past 60 degrees does not break lock (only
  keeping the target ahead of the jet does, under `--fix D133`). Nor do you have to keep the underside of the aircraft
  towards the target (PDF 72).
- **Missiles do not fall before they fly — PDF 70, 89 (pp. 68, 87).** A missile leaves the bay about 15 feet below you
  and flies at once; it does not drop 300–400 feet, and it never tumbles after a launch in a turn or upside down.
- **Hits on aircraft do not depend on the angle — PDF 88, 89 (pp. 86, 87).** A Sidewinder or AMRAAM that reaches an
  aircraft always destroys it, from any side. The Mainstay has no better protection than others.
- **Enemy fighters need not be behind you to shoot — PDF 95 (p. 93).** They fire their cannon whenever their nose is
  within about 6 degrees of you and you are within 8 km, also **head-on**, and at every skill level.
- **Escaping a missile's 45-degree view — PDF 27, 82, 83, 86 (pp. 25, 80, 81, 84).** This works against most missiles, but
  not against those guided by command: `SA-10`, `SA-12`, `SA-N-6` and the radar `AA-10`.
- **No missile homes on the IR jammer — PDF 85 (p. 83).** Second-generation heat-seekers only ignore it at close range.
- **Supply drops need no aim from low altitude — PDF 75 (p. 73).** There is no lowest height and no loss of accuracy with
  height: a drop counts within **4 km** of the beacon, in time.
- **Lights on the ground — PDF 181 (p. 179).** They go on and off with the darkness only. Whose territory it is and
  whether the enemy is alarmed switch the navigation lights of other **aircraft** instead.
- **No radar minimum range or overhead blind cone — PDF 100 (p. 98).** Big SAM radars (`SA-2`, `SA-5`, `SA-10`, `SA-12`)
  still track and launch inside 4–5 km and overhead, though freshly launched missiles often miss at point-blank range
  because they cannot turn onto a fast target in time.
- **Valley and ridge radar masking — PDF 79–80 (pp. 77–78).** In the original DOS game, terrain only lowers radar
  exposure across coarse 32 km map squares and mountains never block lines of sight. OpenNighthawk's
  [Terrain masking](terrain-masking.md) setting adds true line-of-sight masking behind mountains and ridges.

---

## Original game bugs where the manual was right

Twenty-four places where the manual stated the intended rule and the shipped DOS binaries had a defect are repaired by
default in OpenNighthawk's Recommended fixes (and preserved when Fixes are set to *Original*). Full technical details
live in [bugs.md](bugs.md):

- **Cockpit and HUD:** fuel leak lighting `FIRE` instead of `FUEL` (`D195`; the eighth `FIRE` fire-control system on
  PDF 53 was left unfinished in the game), first-generation IR missiles lighting `RAD` (`D180`), G-meter eighths
  (`D182`), autopilot freezing outside the forward view (`D120`), flight-control damage shaking vanishing above 500
  feet (`D186`), Lockheed gear signature penalty vanishing when another switch is on (`D113`), and weapon name
  misprints `"AGM-650"` in the armoury and debriefing and `"Fireeye"` in flight (`D196`; the first is also in the
  armoury screenshot on PDF 36 and the HUD drawing on PDF 43).
- **Sensors, weapons and countermeasures:** signal-less detection (`D170`), ground-kill alarm on Veteran and Elite
  (`D187`), swapped first- and second-generation IR tail rules (`D112`, `D175`), radar missiles continuing after their
  launcher is destroyed (`D174`), self-guided missiles needing their launcher past 8 km (`D168`), expired flares/chaff
  still decoying missiles (`D110`), SA-14 troop ambushes never firing (`SA14`), enemy cannon shells vanishing after one
  frame and inverting pitch (`D117`, `D118`, `D178`), swapped Rockeye I/II ratings (`D163`), and SA-2/SA-12/SA-N-4/
  SA-N-7/Tu-95 table mismatches (`D176`, `D177`, `D177R`).
- **Missions and awards:** secret airstrips disabled outside the Persian Gulf (`D4`), supply drops awarding no credit
  (`D5`, `D146`), and Medal of Honor / Purple Heart award bugs (`D147`, `D148`, `D157`).
- **Pay for dangerous theatres:** they should pay more (PDF 32, p. 30), but the original multiplies the scores of the
  Middle East, Desert Storm, Cuba and Korea by numbers from the wrong table, and pays for Vietnam as for easy Libya
  ([`D198`](bugs.md#d198-four-theatres-are-paid-with-numbers-from-another-table)). The fix gives these five numbers that
  match the game's own risk ratings.

---

## Data, threat and theatre differences

### Sensors, countermeasures and weapons

- **Tracking camera range — PDF 47 (p. 45):** Ground targets are acquired out to **100 km by day** and **50 km at
  night**; aircraft out to **75 km by day** and **37.5 km at night** (halved at night, not *"slightly less"*).
- **Countermeasure durations — PDF 27, 52, 82, 84, 85 (pp. 25, 50, 80, 82, 83):** Flares and chaff last **9, 7, 5 or 3
  seconds** from Green to Elite (not 2–5 s). Decoys last **72, 56, 40 or 24 seconds** from Green to Elite (not 15–60 s
  or 20–60 s).
- **Visually guided missiles can be fooled — PDF 143, 158, 164 (pp. 141, 156, 162).** The game treats `Tigercat` and `Seacat`
  like the older radar missiles: chaff blinds them, and so does the ECM jammer at any distance.
- **135 mm recon camera range — PDF 139, 157 (pp. 137, 155):** A valid photograph requires being within **8, 6, 4 or 2
  km** from Green to Elite (PDF 139 prints `10 km`, PDF 157 prints `Nil`).
- **Tactical map missile lines — PDF 178 (p. 176):** Visually guided enemy missiles draw a **yellow** line like radar
  missiles (matching PDF 47); **white** lines mark your own missiles in flight.
- **Weapon speeds and designations — PDF 36, 72, 92, 139, 141, 142, 145, 151:**
  - `AGM-65D` Maverick speed is **800 knots** (PDF 139 prints `700`), and `AGM-88A` HARM speed is **1,200 knots** (PDF
    139 prints `1,400`).
  - `AIM-120` AMRAAM speed is **2,400 knots** (~Mach 3.6 at sea level; PDF 142/145 print `Mach 4`).
  - `AA-8` Aphid range is **12 km** (PDF 92 prints `8 km`; PDF 142 and 147 have `12 km`).
  - `AGM-84A` Harpoon is an **anti-ship** missile (misprinted `"anti-missile"` on PDF 151). The minelets are
    the **`ISCB-1`**, a [real area-denial cluster bomb](#where-some-of-these-came-from), as in the armoury, the
    debriefing and the picture on PDF 36. `ISC B-1` (PDF 139 and 154), `ISC BB-1`
    (PDF 72) and `ISC 5-1` (PDF 141) are wrong forms of that name.
- **Weapon effectiveness table — PDF 141, 152 (pp. 139, 150):**
  - Game ratings are **6** for Penguin-3 vs ships (printed `4`), **8** for Harpoon vs ships (`6`), **8** for HARM vs
    radars (`6`), and **8** for Durandal vs runways (`7`).
  - `CBU-72` Fuel-Air Explosive also rates **6** against depots and oil and **2** against missile sites and radars
    (blank on PDF 141).
  - `M61A1` 20 mm cannon rates **1 to 3** across target classes (`3` aircraft/SAMs/oil, `2` hangars/towers/depots/
    radars/plants, `1` nuclear plants/ships), lower than the `4`s printed on PDF 141.
- **Turning of Soviet missiles — PDF 142, 147–149 (pp. 140, 145–147):** `AA-6` (`fair`), the radar `AA-7` (`fair`), `AA-9`
  (`good`) and `AA-10` (`very good`) each turn one step better than printed.
- **SAM table vs detail pages — PDF 143, 161, 162, 164 (pp. 141, 159, 160, 162):** The game matches PDF 143 for `SA-11` (pulse
  radar), `MIM-23B Hawk` (Doppler radar), `SA-13` search range (`125 km`) and `SA-N-6` search range (`320 km`; PDF 162
  prints `300`), and matches PDF 164 for `SA-N-5` manoeuvrability (`very good`). `SA-4`, `SA-6`, `SA-7`, `SA-16`,
  `Redeye` and `Stinger` appear only as background descriptions and are not in the flight missile table; conversely,
  the flight table includes an infrared `AA-9` (`82 km`) not listed on PDF 142, and the manual has no aircraft pages for
  the `MiG-17`, `Mirage F-1` and `Mi-24`.

### Theatres, bases and carriers

| PDF (printed) | Manual claim | What the game's `.WLD` files and generator have |
|---|---|---|
| 105 (103) | Friendly UAE base at `"Khafi"` | **Dubai** (`PG.WLD` and the map on PDF 102) |
| 108, 109 (106, 107) | Polyarnyy east of Pechenga; Gallivare neutral | `NC.WLD` places Polyarnyy 32 km **west** of Pechenga (real geography is east) and marks Gallivare friendly |
| 111 (109) | Libya may field `SA-10` | Fixed sites in Libya use only **`SA-2`, `SA-5` and `SA-12`** |
| 116, 117 (114, 115) | Warships with `"SA-N-10"`; friendly airbase at Hanover | The game has no `SA-N-10`. The real one is a short-range missile, so the "powerful, long-ranged" one meant is probably `SA-N-6`; Hanover is a non-airfield town in `CE.WLD` |
| 120, 121 (118, 119) | Syria/Iraq `MiG-21`/`25`; Jordan neutral with `Hawk` | Middle East spawns **`MiG-23`, `MiG-29`, `MiG-31` and `F-5`**; Jordan's bases are enemy sites with **`SA-2` and `SA-5`** (sometimes `SA-12`) |
| 120, 125 (118, 123) | Mosul is Iraq's second-largest city; so is Basra | The two pages contradict each other; nothing in the game depends on it |
| 122, 124, 125 (120, 122, 123) | `CV Constellation`; `SA-6` in Iraq; two plants at Samarra | Desert Storm's carrier is **`CVN Theodore Roosevelt`**; `SA-6` is absent (fixed sites use `SA-2`, `SA-5`, `SA-12`); the chemical plant is at **Baiji** (biological at Samarra) |
| 127, 128 (125, 126) | Vietnam `SA-10`/`11` and `MiG-21`/`25`/`29`; `"CVNs"` Constellation & Kitty Hawk | Fixed sites use **`SA-2`, `SA-5`, `SA-12`**; patrols fly **`MiG-23` and `Yak-38`**, and a `MiG-29` can be the target of an interception; both carriers are conventional (**`CV`**) |
| 131, 132 (129, 130) | Cuba phased out `SA-2`/`5` for `SA-10`/`12`; SAM at Santiago; friendly Guantanamo | `CU.WLD` uses **`SA-2` and `SA-5`** (sometimes `SA-12`, never `SA-10`), no SAM at Santiago, and marks Guantanamo neutral (still landable) |
| 134, 136, 137 (132, 134, 135) | North Korean `SA-10` & `MiG-25`; Far East `IL-76`/`Tu-95D`/`MiG-25`/`31`/`Yak-38`; OTH radar at Poltavka; `"CVN Nimitz and Constellation"` | North Korean sites carry **`SA-2`, `SA-5`, `SA-8`** (sometimes the newer `SA-12` or `SA-13`; Soviet Far East sites have `SA-10`/`12`); theatre aircraft are **`MiG-17`, `21`, `23`, `29` and `Su-27`**; Poltavka has no OTH radar (those are at Kirovsk and Sovetsk); carriers are **`CVN Nimitz` and `CV America`** |

### Misspelled names on the maps

The manual and the original game share many of these; the game's are corrected by fix `D197` (on by default). Older
or different spellings of real names, such as Strassburg, Udorn, Tadmur or Ruweiss, are not errors and stay.

| Printed or shown | Should read | Manual, PDF (printed) | Original game |
|---|---|---|---|
| Stupsk | **Slupsk** | 114, 116 (112, 114) | Central Europe |
| Grossenhaim | **Grossenhain** | 114, 116 (112, 114) | Central Europe |
| Konmarno | **Komarno** | 114, 116 (112, 114) | Central Europe |
| Neuberg | **Neuburg** | 114, 117 (112, 115) | Central Europe |
| Poznam | **Poznan** | 114 (112) | Central Europe |
| Kaiserlautern | **Kaiserslautern** | right on 114 (112) | Central Europe |
| Bruno | **Brno** | right on 114 (112) | Central Europe |
| Kildenstroy | **Kildinstroy** | 108 (106) | North Cape |
| Sodanklya | **Sodankyla** | 106 (104) | North Cape |
| Alakurtii | **Alakurtti** | not in the manual | North Cape |
| Bandar Khomenyi | **Bandar Khomeini** | 102, 103 (100, 101) | Persian Gulf |
| Oaysumah | **Qaysumah** | not in the manual | Persian Gulf |
| Pnom Penh | **Phnom Penh** | 126 (124); right on 128 (126) | Vietnam |
| Cunapua | **Cunagua** | right on 130 (128) | Cuba |
| Al Badya | **Al Bayda** | 112 (110) | right |
| Ras Shaffaniyah | **Ras Saffaniyah** | 102 (100) | right |
| Kaulokenio | **Kautokeino** | 106 (104); right on 109 (107) | right |
| Wista (river) | **Wisla** | 114 (112) | not in the game |
| Habbabiyah | **Habbaniyah** | 121 (119) | right |
| Ciego de Avilla | **Ciego de Avila** | 131 (129); right on 130 (128) | right |
| Sinuiji | **Sinuiju** | 135 (133); right on 133 (131) | right |
| Ch'ongin | **Ch'ongjin** | 135 (133); Chongjin on 133 (131) | right |
| Nachodka | **Nakhodka** | 137 (135); Nahodka on 133 (131) | Nahodka |
| Tan Sanh Nhut | **Tan Son Nhut** | 126 (124) | not in the game |

### Page references and layout slips

- **Table of contents — PDF 5–6 (pp. 3–4):** *Surface-to-Air Missiles* begins on printed page **79** (PDF 81), not
  76. *Korea* is **1997**, not 1996.
- **Cross-references — PDF 27, 37 (pp. 25, 35):** On PDF 27, IR jammer details are on printed page **82** (PDF 84)
  while ECM is on 80. On PDF 37, individual weapon entries run across printed pages **146–155** (PDF 148–157); printed
  pages 137–139 hold the tables.
- **Misplaced headings and paragraphs — PDF 77, 98, 105, 112, 119, 169, 172:**
  - PDF 77 (p. 75): `"he plane is 'visible'"` near the bottom means `"the plane is 'invisible'"`.
  - PDF 98 (p. 96): the opening paragraph under *Conventional War* (restricting attacks to specified military targets)
    belongs to *Limited War* on the preceding page; the Falklands war was in **1982**, not 1984.
  - PDF 105 (p. 103) and PDF 112 (p. 110): the *Level of Conflict* and *Neutral Bases* margin headings sit one
    paragraph early.
  - PDF 119 (p. 117): Iraq's 1980s war was with **Iran**, not Iraq.
  - PDF 169, 172 (pp. 167, 170): B-1B total thrust is **120,000+ lb** (printed `120 lbs`), and the MiG-31 is a
    **two-seat** aircraft (printed `single-seat`).

---

## Where some of these came from

Parts of the text were adapted from MicroProse's manual for
[*F-19 Stealth Fighter* (1988)](https://archive.org/details/microprose-f-19-stealth-fighter-manual). These passages are
already there, and were kept although the new game differs:

- The first training mission from the carrier *America* to Tripoli and Sigonella, with an extra fuel tank.
- Gear and flaps torn off by speed, random malfunctions, and an IR jammer that slows the aircraft by about 15%.
- Vertical velocity ticks of 100 feet per minute, decoys lasting 15 to 60 seconds, and 15 missions for the Long Tour
  ribbon.
- "Directly above" as the safest place near a SAM site, `SA-N-10` on Baltic warships, and "Al Khafi at Dubai", which
  explains the "Khafi" on PDF 105.
- The spellings Stupsk, Grossenhaim, Neuberg, Kildenstroy and Bandar Khomenyi. Its text has `ISC B-1` minelets, and its
  armoury picture appears to have `ISCB-1`, so that disagreement is as old.

The weapon names corrected by fix `D196` are real designations:
[AGM-65D Maverick](https://designation-systems.net/dusrm/m-65.html),
[AGM-84A Harpoon](https://designation-systems.net/dusrm/m-84.html) (AGM-86A was
[a different missile](https://designation-systems.net/dusrm/m-86.html)) and the
[Mk 122 Fireye](https://designation-systems.net/usmilav/misc/mk-bomb.html).

The `ISCB-1` is real too. The weapon database of *Command: Modern Operations* lists it as
[ISCB-1 ADCW](https://cmo-db.com/en/cmo/weapon/2913), a cluster bomb with 160 programmable bomblets and 65 dummies. `ISC` is
its maker, ISC Technologies, whose [patent of 1984](https://patents.google.com/patent/US4724766A/en) describes such a bomb: its
bomblets go off one after another over a long time, to keep the enemy out of an area.

The `SA-N-10` is real as well, but it is [the ship version of the shoulder-launched `Igla`](https://www.globalsecurity.org/military/world/russia/sa-18.htm),
not a long-range missile.

**No other printing that we found corrects any of this.** Two more scans of the English manual
([one](https://archive.org/details/f117Astealthfightermanual),
[two](https://archive.org/details/stx_Microprose_Nighthawk_F-117A_Stealth_Fighter_2.0_manual)) have the same text, and
MicroProse Japan's [manual of 1994 for the PC-98](https://archive.org/details/F117A_Nighthawk_Manual) still has the carrier
*America* as the start of strike training, a green HUD at night and the `SA-N-10`.
