# Progress tracking

Every commit title starts with the current progress (it ended with it until
7 Oct 2026; older commits keep the suffix). `py tools/progress.py --title`
prints the current figures; do not copy a title from an older commit.
Enable the local commit-message guard with `py tools/check_commit_title.py --install`.
It rejects missing or stale prefixes and empty descriptions; it does not change
published history. The hook scores the worktree making the commit, including
when that worktree uses the shared installed checker. Existing custom hooks
are left intact for manual integration. Regression checks:
`py tests/test_commit_title.py`.
`py tools/progress.py` alone prints every item
with its completion, weight and kind, then the gameplay score with its
unmatched bytes by module, the accounted-for checklist, the census line (with
the fixes count) and the previous all-code measure. This page says what the
numbers mean and holds the owner's scoring decisions, so that they can be
checked and argued with. What each item covers is in [roadmap.md](roadmap.md);
the current figures are quoted in [../handoff.md](../handoff.md).

## Where each area stands (25 December 2026)

| Area | Where it stands |
|---|---|
| **The game loop** | All of it runs: SETUP, the MicroProse logo, the intro, the front end (roster, pilot form, briefing, arming, hangar), takeoff, flight, the debriefing (END) and back. All three sound drivers work: AdLib (music and digitised speech through an OPL emulator), the PC speaker, and Roland (Munt synthesis with your MT-32 ROMs, or Windows MIDI; exact rendered Roland parity is still open). |
| **Translated** | All 17 code files and the LZEXE decompressor: 89,443 instruction starts, 96% of the bytes of the code areas (the rest is strings, tables and variables). On the scripted sessions no game instruction is interpreted under the default timing profile; only the emulated BIOS's own stubs are. |
| **Named and matched** | 2,600 registered routines have named, explained C equivalents proved against the original's instructions (five seeds x 4,000 random states each, 0 mismatches). They run 160,819 of the 163,906 instruction bytes the scripted routes execute; with 3,087 bytes of reviewed code that stays original by design, that is the **gameplay score, 100.00%**. Across the whole program, 215,289 of 218,951 code bytes are matched and 3,662 stay original by design; 54,470 of the matched bytes lie outside the routes and are proved by fixtures only; every one of them has a reviewed reference entry (`py tools/progress.py` prints the current figures). |
| **Parity, measured** | 63 scripted routes, run as 62 sessions, end in identical state under the reference interpreter and the recompiled code (all of memory, the registers and every byte sent to the sound card, the palette, MIDI and the disk), checked every 50 million clocks. They cover boot to flight, full sorties through the debriefing, all three sound drivers, all nine theatres, every primary objective type, the pilot roster and the career to retirement ([every route](../tools/routes/README.md)). Every translated instruction, reached or not, is also compared from random machine states (0 differences), the translator is checked against 8088 and 80286 silicon test vectors, and planted defects in the generated code are caught. |
| **Other machines** | The emulated PC is held to GOG's DOSBox (the machine the game is sold on: the machine probe, the intro's pictures and music), DOSBox-X, and 86Box running a 386DX/33 with MS-DOS 5.00. The 386DX/33 timing profile plays at a period PC's pace. |
| **Releases** | Steam's game files are byte-identical to GOG's (`tools/verify_install.py`), and the app finds its install. |
| **Visuals** | Optional sharper and smoother visuals (finer polygon geometry and HUD strokes up to 4K, original bitmap text and artwork kept) are **experimental**; the original picture is the verified one. See [Presentation](pictures.md). |
| **What is left** | The code side (Phase 2) is complete: every code byte is matched and proved, original by design, or certified as not needed, and every matched routine passes the lockstep against the original at every gate seed (`P2v4`, [docs/progress.md](progress.md)). The Remastered picture has been checked against the original's own drawing code ([audit](renderer-audit.md)). Next: the rest of [Phase 3](roadmap.md#phase-3---fixes-and-enhancements-switchable). Not scored: play by a person at the keyboard, rendered Roland output against an independent reference and listening checks, refresh rates above 60 Hz and other hardware ([Phase 4](roadmap.md#phase-4---checked-by-people-and-independent-references)). |
| **Re-release features** | Partly built: see the [README](../README.md#what-you-get) and the [roadmap](roadmap.md#phase-3---fixes-and-enhancements-switchable). The game's logic is the same under every presentation. |

## The method

`docs/progress.json` lists each phase's work as items. Each item has:

- **weight**: its share of that phase's effort, done and remaining, as a
  judgement of work (not of importance).
- **done**: its completion from 0 to 1, or the name of a measure.
- **kind**: `measured` when `tools/progress.py` computes `done` from the
  repository, `estimate` when it is a judgement. Every estimate carries its
  evidence beside it, and an estimate is only raised with new evidence.

A phase's percentage is the weighted completion of its items over the sum of
their weights. Phase 1's and Phase 2's weights sum to 100; Phase 3's sum to
137 (the original 100, 31 for the re-release features, below, and 6 for Part B, 4K at 60
frames a second, added 17 Nov 2026). **All** is
the scored phases weighted by their share of the effort: Phase 1 42, Phase 2
29, Phase 3 24 (normalised over their sum). Phase 1 is the largest because
building an exact recompilation, its machine and its proof was the bulk of the
work; Phases 2 and 3 are large too (thousands of routines to name and match; a
new presentation path for 60+ fps and 4K).

Items closed by scope keep only the weight of the work done (8 Oct 2026: the
roadmap's "Settled" list), so dropping work never reads as finishing it. Work
the owner removes from scoring altogether is not scored and stays listed as
possible later work: Phase 4 (what only a person or an independent reference
can settle, such as a person playing the game or Roland output against a
reference with a listening check; owner, 15 Oct 2026: its estimates had stopped
meaning anything) and the roadmap's "Possible future work" (17 Oct 2026).

## What is measured

Phase 2 has four items: tooling (weight 4.5, an estimate, done), routines named
and explained (31.5, the previous all-code measure below), matched functions
replacing translations (54, the gameplay score) and the accounted-for
checklist (10). The first three were scaled together from 100 to 90 on
24 October 2026, keeping their proportions, when the checklist was added.
Phase 3 has two measured items, the fixes (below) and Part B.

### Phase 3: Part B, 4K at 60 frames a second (owner goal, 15 to 17 November 2026)

The item "Remastered at 4K, 60 frames a second locked, exact pictures" (weight 6) is **measured**, from the `partb`
block of `progress.json`: each stretch of the replays (the runway; the late flight's early and middle; the late flight's
end) records the share of frames over the 16.7 ms budget in steady state, the date and the evidence. The item's
completion is the mean over the stretches of the share within budget; **a stretch that has not been measured counts as 0**, so
nothing is credited that has not been shown. It reaches 100% only when every stretch is measured with 0 frames over
budget (the milestone). Whoever measures a stretch again updates its row in the same commit as the work, so the title's
figures move with the renderer's progress. 4K at 120 frames a second is not part of it: the exact compute raster's GPU
span is 11.6 ms at the end of the late flight, so 120 is an owner decision, not scored work.

**Keeping the estimates honest.** An estimate is only raised with new evidence, and it goes stale when work lands
that nothing re-argues. `py tools/progress.py --stale [DAYS]` lists the estimates whose newest evidence date is older than DAYS
(default 7); look at it before committing renderer or presentation work, and re-argue the items the work touched (new
evidence text with its date, then the figure). The figures drop when an item is added for work that was not scored
(17 Nov 2026: P3 94.03% to 93.40%), which is the intended reading.

### Phase 2 in commit titles: P2v4 (owner, 8 December 2026)

P2v4 is P2v3 with one more obligation: a matched routine must pass the original-routine lockstep (`func_lockstep`) at every gate seed, not only the default one. The gate runs the default seed, `0xC0FFEE` and a seed taken from the HEAD hash, so a routine whose body only fails on unusual inputs can show up at any gate. On 8 Dec the first four found were fixture inputs the game cannot produce; with the harness fixed the whole table passed at all three seeds and P2v4 is 100.00%. The routines known to fail are listed in `docs/p2v4-failures.tsv` with their own-code bytes (`progress.own_walk`); those bytes are not credited, and the list empties as the routines are fixed (or their fixtures corrected, when the input is one the game can never reach). Everything below about P2v3 still holds.

### P2v3 (owner, 2 December 2026)

P2v3 counts every code byte, including code no route runs (`tools/p2v2.py`). A byte counts when it is matched and proved or stays original by design; it leaves the total only with a
certificate. A matched byte that only a fixture runs also needs a reviewed reason in `docs/reference-reviewed.tsv`. What remains is listed in `docs/p2v3-remaining.tsv`. The measures below are earlier ones that feed it.

### Phase 2: the gameplay score (owner, 21 October 2026)

P2's "Matched functions replacing translations" item is scored by the
**gameplay score**, computed by `census_classify.gameplay()` during the usual
`progress.py --census ...` refresh and recorded as `census.gameplay` in progress.json:

- **Denominator:** every distinct instruction byte that any route executes, across all 17 game code files, from
  the validated interpreter captures of all routes (the `--route-cover` directory). Rejected records (changed
  code, wrong file, undecodable) add nothing. The ten `err_*` damaged-install routes count like the others.
- **Numerator:** (a) bytes inside matched routine bodies (named cover) that a route executes; coverage only a
  fixture state reaches does not count; plus (b) executed bytes of routines that stay original **by design
  rule only** (`DESIGN_RULES` in `tools/census_classify.py`): STI-first interrupt handlers, the C start-up and
  its copies, palette loaders with an STI in their loop, the program launcher (F117.COM `0100`..`03CA`, owner
  23 Oct 2026: it only runs the other programs and tests their exit codes), hardware wait loops (owner 23 Oct
  2026: only a wait or calibration loop that no fixture can complete; none qualifies so far), the packer
  stub (recognized but granting nothing yet, below), DSWAP's floppy path (owner, 29 Oct 2026: no emulated floppy
  drive) and presentation-observer graphics slots (owner, 29 Oct 2026: preserve the observer's entry point at
  watched slots). Inside the census these are the
  `docs/census-original.tsv` rows; outside it an entry must start its reason with its rule. Declined routines
  (VGAME main, MPS_LOGO `1ADC`/`1C82`, START `8427`, END `4393`, and the rest) are remaining work,
  not original code. (b) counts only where a **reviewed reference entry** exists in
  `docs/reference-reviewed.tsv`: an entry counts only when a second reader has checked its name and purpose
  against the disassembly. Each range has exactly one status (`stays-original`, `machine-option-only`,
  `dead-certified`, `probable-dead`, `needs-route`, `data`, `unreached-held`). A `stays-original` entry over a
  census row outside `census-original.tsv`, or one that names no design rule, stops the refresh.
- **Published beside it:** the denominator in bytes; fixture-only matched bytes; executed but unmatched bytes
  by module (remaining work, which includes design-rule original code still waiting for its reviewed entry);
  and the **accounted-for checklist**: every distinct byte of the previous all-code scope that is not in the
  denominator, split by whether a reviewed entry (any status) covers it. The target is 100%.
- **Cross-checks on every refresh:** (a) and (b) are disjoint; a + b + remaining = denominator; denominator
  bytes inside the previous scope + checklist bytes = the previous scope's distinct bytes.

Introducing it (commit `03822ce`) moved P2 from 81.73% to 84.67%: 85.68% against the previous measure's
80.77%. That measurement is retained privately in `D:/f117-gate/gameplay-score-20261021/`.

**The previous measure is kept.** The all-code measure below (credited over creditable census bytes plus the
supplement) is still computed and printed, labelled "previous measure", and scores the "Routines named and
explained" item. Naming and explaining is owed for the whole code inventory, including reviewed static code
and error paths that no route runs, which the gameplay score leaves out; moving that item too would score the
same numerator twice. Second-read `stays-original` reference entries outside the census (the program launcher
and the SETUP timer handler, 790 bytes) leave its denominator as census-original rows do (owner, 24 Oct 2026);
other statuses stay in it, and a byte a matched body covers stays counted.

Per-batch credit is in the [roadmap's batch table](roadmap.md#batch-table).

### Capture validation and reference ranges

- **The launcher's reference range** uses guest addresses `0100..03CA` (the COM origin; COM reference entries
  below `0100` fail validation). The loader at `03CB` stays outside that range.
- **Runtime-patched far jumps:** nine reviewed singleton jumps need runtime target operands (five timer chains,
  the keyboard chain and three logo sound-overlay thunks). `docs/census-runtime-jumps.tsv` pins each exact CS:IP
  and immutable file identity, records its original writer, and requires an original `EA 0000:0000` template plus
  captured EA opcode; only the target operand may change. This validates 17 capture records without any matched
  credit. Other changed code, wrong identities and unreviewed singleton jumps stay rejected.
- **Rejected records** earn nothing merely by being rejected. 300 are rejected (64,529 accepted): 112
  packed-bootstrap records, 187 unbacked zero captures from the damaged-driver route and one wrong-program
  VGAME/START record.
- **Handlers:** the original timer and keyboard reference entries cover their final five-byte chain
  instructions. SETUP's static timer handler at `104D..10B3` (102 bytes / 51 instructions) starts with STI and
  has a second-read entry under that rule; its `10B3` retrace helper, PLAYER's handler (it starts with PUSH AX)
  and the three logo thunks are matching work.
- **The launcher loader's six error blocks** have second-read entries. Allocation/resize failures are
  machine-option-only; overlay-load/header failures and the common exit need routes; the successful
  FFFF-paragraph allocation arm stays held until its allocator and possible indirect entries are closed. None
  of this grants matching credit or a dead-code exclusion.

### Phase 2 completion requirements (owner, 23-24 and 27 October 2026)

The accounted-for checklist is the fourth measured item: reviewed bytes divided by all previous-scope bytes
outside the gameplay denominator. Adding it lowered P2 from 90.04% to 81.09% (commit `9478498`); no matching
credit was lost. Every entry needs a supported status, purpose, evidence and a second reader. An entry marked
`probable-dead`, `needs-route` or `unreached-held` records a review but does not close that code's work.

**PLAYER palette-arm boundary (owner, 30 October 2026):** the grayscale arm `PLAYER 00D5F-00DAF` remains matching
work as `needs-route`. The palette-loader-with-STI rule does not extend to this exact fragment. Do not split it into
`docs/census-original.tsv`; its reviewed-reference row accounts for checklist bytes only, until a route reaches it.

P2 is done only when all of the following hold:

- Every validated route-executed byte is matched or covered by a second-read original-by-design
  entry; all declined routines remain work until proved. No difficulty-based exclusions.
- The entire all-code inventory is named and matched, except code covered by an existing design
  rule or a strict dead/data certificate.
- **Machine-option-only error paths** (out-of-memory, DOS file failures, the `_C_FILE_INFO`
  environment arm) are matched and proved with test inputs in the matched-routine lockstep. No
  test-only machine option (less memory, injected DOS failures, an extra environment variable) is
  built to reach them (owner, 20 Oct 2026, confirmed 27 Oct 2026). They are not dead code and stay
  in the denominators.
- **Probable-dead code** (12 rows / 831 bytes at the 21 Oct dead-code review; recount against the current named cover, since some have been matched since) is proved with lockstep inputs, not declared dead on weak
  evidence (owner, 27 Oct 2026). It cannot close on probability alone.
- Every byte outside routes has a second-read reference entry, and each unresolved classification
  has been resolved by a proof, a route or a strict certificate.
- Static discoveries are fully reviewed and adopted with strict validation. Encoded code needs
  pinned file/region/decoded hashes, transform bounds and exact instruction counts before
  adoption; no decoded binary is published (the two encoded SETUP ranges: `tools/encoded_code.py`,
  `docs/census-encoded-code.json`, 585 bytes of workload with no matching credit;
  [static-code-review.md](static-code-review.md)).
- The packer stub is measured and independently reviewed under an explicit design rule before
  receiving any credit; the design-rule name is recognized but grants nothing yet. Its records belong
  to the packed representation, so their addresses must never be credited as original code in the
  unpacked image.
- A final closure review covers indirect calls, jump/dispatch tables, callbacks, interrupt vectors,
  overlay entry tables and self-modifying code, with evidence and unresolved findings recorded.
  This is a required closing step, not a percentage of undiscovered code.
- All required proof, mutation, full parity, event-limit and presentation gates pass for the final
  code, and the documentation and published revision agree with the accepted evidence.

A rounded display of 100.00% is insufficient if any bytes or closing requirements remain.

### The previous all-code measure

- **Phase 2, matching and naming:** the census (the Reimp's walk of seven
  programs: 1,535 functions, 179,213 bytes, recorded in progress.json) against
  the matched routines in `src/matched/matched.c`, by code bytes, so a
  three-instruction helper does not count like the flight model. A routine
  counts as named only when it has a named, explained matched equivalent in
  the repository; name leads from `tools/reimp_names.py` do not count until
  they are checked and used. **Credit is by byte** (owner, 16 October 2026):
  a census byte counts once it lies inside an original instruction that a
  matched body runs at its own level, as measured by the lockstep. So a body
  that names only a census entry's RET earns that RET, a body that runs a
  shared tail or another entry's code inline earns those bytes once, and a
  row holding library code the game never runs (printf's `%n`, `%p` and
  floating-point arms) is credited only for the arm it uses. Fixture states
  count alongside routes, as for the proofs themselves. Census rows keep their
  recorded boundaries, so a byte in two rows earns two row-byte credits (batch
  af: 697 credits from 692 distinct bytes, `p2-batch-af-accept/credit-reconciliation.json`).
  Refresh after every batch: run `func_lockstep` with `F117_NAMED_COVER=FILE`
  (one file per shard in a directory; it appends one line per matched routine),
  then `py tools/progress.py --census <reimp_names.py output> --named-cover DIR
  --route-cover <interpreter captures of all routes> --data <game directory>`.
  The refresh stops if any matched routine has no coverage line.
  **The denominator is split** (owner, 17 October 2026): the score is credited bytes over the *creditable*
  census, which leaves out the bytes that can never earn credit. `tools/census_classify.py` puts every census
  byte in one class: `credited`; `ran` (a route ran it, no matched body covers it yet); `never_run` (decodes
  as code reachable from a census entry, but no route runs it); `unreached` (no walk reaches it and nothing
  marks it as data); `slots` (unfilled entry-point jump vectors, `EA 00 00 00 00`, that the program's segment
  binder fills at start-up: live code, so they stay in the denominator); `data`; `original`; and `dead`. Only
  `data`, `original` and `dead` leave the denominator, and only the bytes of those classes that are not
  credited. `data` needs strong evidence: a zero fill of eight bytes or more, a text run of eight or more that
  is at least 80% letters and spaces and that no walk decodes as code (opcodes are printable too: `cmp al,'s'`
  reads as text), or a range a person has read and listed in `docs/census-data.tsv`. `original` is the table
  `docs/census-original.tsv`: the STI-first timer and keyboard interrupts (the VGAME 1132:006C keyboard
  handler is STI-first and never returns), the never-returning C start-up and its copies, the palette loaders
  with an STI inside their loop, and VGAME's line-clipper divide-error handler that no route reaches. When in
  doubt a byte stays in the denominator; a byte that a route ran or a matched body covers is credited whatever
  it was judged to be. A routine that is only hard, blocked by tooling or not yet proved belongs in the
  denominator.
  **`dead` (owner rule, 19 October: only code we are certain we do not need):** `docs/census-dead.tsv` lists 73 rows
  (2,927 never-run bytes) certified unreachable in the shipped game, each with a certificate; `docs/census-dead-ranges.tsv`
  adds byte ranges that are not census rows (range-keyed): 868 bytes of jump slots in SETUP and PLAYER that no program
  binds or names, and 367 bytes of code no walk decodes (alternate entries of the exit and file-open routines,
  unreferenced library functions, printf arms no format string uses)
  (`D:/f117-gate/phase2-final/dead-cert/certificates.tsv`, criteria c1-c7: no direct reference in any program image,
  no pointer or computed reference, not an installed vector, every caller dead or a guarded arm whose guard cannot
  hold, no satisfiable path from route-executed code). The rows by group: unreferenced library and picture functions
  1,805 bytes, `printf` arms for conversions no format string uses (every format in the shipped programs is `%s` or
  `%d`) 900, constant-argument arms 91, text-mode write arms (every `fopen` mode is binary) 61, guarded signature
  hooks 31, alternate library entries 12, exit epilogues after a call that never returns 11, padding 8, empty
  `_initterm` tables 8. **The copy-protection quiz in START (633 bytes) is not listed** (owner, 20 October:
  functional but off by default): `--fix QUIZ` restores the call the GOG and Steam builds patched out, so the quiz code is reachable and
  stays in the denominator; the routes `quiz_right` and `quiz_wrong` run it. Error paths (missing files, memory,
  usage, assert and fatal messages) are never listed: they stay in the denominator and are run on damaged-install
  routes or proved with test inputs. Only the never-run bytes leave: a byte a route ran or a body covers stays credited.
  **Executed code outside the census is included** (17 October 2026). A separate `census.supplemental` count
  adds each byte outside the census rows once when an interpreter route or a matched body's proof executes its
  instruction, across all 17 game code files (launcher, programs, resident graphics library and sound drivers;
  owner, 21 Oct 2026, for the launcher, MGRAPHIC, MISC and the six sound drivers). The score uses
  `(matched_bytes + supplemental.credited) / (creditable_bytes + supplemental.bytes)`. The route
  captures store four-byte windows, **not instruction lengths**, so the tool decodes each instruction, checks the
  module's file hash and its captured opcode/operand bytes against the image, allows relocated words, the known
  bound jump vectors and the reviewed runtime-patched jumps above, and rejects changed or undecodable code
  (rejected records add no bytes). Fixture-only named bytes count by the same proof rule as inside the census.
  NSOUND.117 contributes zero because no route runs it and it has no reviewed static range.
  **Reviewed static code** (`docs/census-code.tsv`) adds code no route runs to the workload with no matching
  credit (text and DOS helpers, printf arms, arithmetic, pixel/span drawing, object spawning, picture wrappers,
  runtime handler shims, the complete VGAME `09EFA` body, the logo mouse helpers). Each row records segment/IP,
  length, instruction count, SHA256 and review evidence; every refresh verifies the hash, complete instruction
  boundaries, count and absence of overlapping reviews, and the private review also checks each instruction's
  length with Capstone. The reviews identify code to match; they do not claim a named equivalent. **Owner, 29 October 2026:** a matched body
  for such code (no captured route reaches any of its instructions) is accepted on lockstep evidence alone: the five seeds,
  every mutant caught, the batch audit, the full gate, and the route replay showing the registered body changes nothing
  on the real routes (`kit.py checkpoints --static`, refused if any capture reaches the code). Its credit is the lockstep's
  named cover, counted as fixture-only named bytes, and does not enter the gameplay score. Lessons that
  shaped the rules: decoder agreement alone is insufficient (the logo mouse helpers' discovery lists overlapped
  at linear `1307`/`1308` until seven bounded walks resolved them); a range must not end inside an instruction
  (PLAYER `1AD4` stops at `1B9B`, before one that the census boundary bisects); canonical segment spellings
  avoid operand aliases (VGAME `0FB2:02B4`). Evidence: `D:/f117-gate/census-gap-20261017/`,
  `census-gap-20261018*/`. The strictly validated encoded SETUP code is included by physical byte union;
  static discoveries not yet reviewed and the shared floating LZEXE decompressor stay outside the measure.
  `census_classify.py` prints the supplement, module counts and rejected-record counts.
- **Phase 3, fixes:** fixes available in `src/fixes/fixes.c` over the
  actionable reports catalogued as `### Dn.` in `docs/bugs.md`, or `#### Dn.`
  inside a Q-series group (D18, D101); a D and digits only: the D1 sub-reports
  such as D1REAL and the Q-series are not counted here. An explicit `Disposition. Closed:`
  excludes an unestablished historical report; `Fixed by:` credits a report
  addressed by another available fix. Closed reports (D7, D8, D10, D35,
  D36; [closed historical reports](bugs.md#closed-historical-reports)) are printed separately and
  never counted as fixes; closing them (13 Oct 2026) cut this item's weight
  in proportion before Phase 3's weights were renormalised.

## What is estimated, and how to be honest about it

- Phase 1's completed work (translation, lockstep, routes, machine fidelity)
  is one item at 100%, backed by the parity evidence; Phase 1's other items
  and Phase 3's are estimates, each with its evidence in progress.json.
- An estimate is not raised for effort spent, only for something now shown
  (a gate that passes, a capture that matches, a defect found and fixed).
- When something thought done turns out not to be, its estimate goes down in
  the same commit that records the finding.
- Weights are revisited when the remaining work is understood better; a
  weight change is its own commit, so the percentages' jump is visible.

Owner weight decisions for Phase 3:

- **15 Oct 2026:** "interpolation to 60+ fps" was split into Stage 4
  infrastructure and Stage 3, smooth in-between frames, because the owner
  judged the motion not acceptable (P3 95.79% -> 82.75%). Stage 3 was raised
  after the owner played `--present rerun` fullscreen at 4K ("good at least
  for now").
- **17 Oct 2026:** the work he had decided against left the score (the
  roadmap's "Possible future work" and the coastline item), and refresh
  rates above 60 Hz moved to Phase 4.
- **18 Oct 2026:** Stage 2's two open parts (line widths by drawing role, the
  physical-panel review) moved to Phase 4 as a "maybe".
- **24 Oct 2026:** the re-release features (roadmap, Phase 3) were added as
  unstarted items weighing 28 beside the existing 100, then hybrid sound
  (weight 3): P3 100% -> 76.34%.
- **31 Oct 2026:** at the owner's direction the Remastered item (weight 10) and the hybrid sound item (weight 3) were split into
  sub-items, credited only for what is built, run in the app on a recorded flight and, for hybrid sound, gated (Remastered 5.5 of
  10, hybrid sound 2.11 of 3; the owner's own look and listen, longer draw distance, road and coastline jitter and interpolation
  stay at 0): P3 85.42% -> 91.23%.
- **3 Nov 2026:** R6 receives partial credit (0.25 of 1.0) for a default three-cell terrain pass in the Remastered wide render copy.
  One fresh airborne land/coast capture shows 177 added edge pixels; distant buildings, route/turn coverage, coastline interaction
  and representative performance are still open. See [scenery-distance.md](scenery-distance.md).
