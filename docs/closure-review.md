# Phase 2 closure review: entry mechanisms

The question (docs/progress.md, "Phase 2 completion requirements"): can any code be entered that the P2 inventory
does not contain? Inventory here means census rows, validated route-executed instructions, `census-code.tsv`,
`census-encoded-code.json`, every non-data `reference-reviewed.tsv` entry, with `census-data.tsv` and data-status
reference entries subtracted unless a route executed them. **Status (1 December 2026, second closure pass after Batch 4): partially closed; open driver/overlay/handler findings documented.** 913 sites were enumerated; 435 close (`+33` in pass 2: all 24 `cs-write` and all 9 `retf-dispatch` sites), 188 are not code, 290 remain unresolved, and the discovery walk found 4,047 distinct bytes of known code outside every inventory source (`6 closed`, `13 not-code`, `4,028 unresolved`; down `4,066 -> 4,047` after Batch 4 matched/dead-ranged 19 bytes). The walk includes declared entries and resolved
targets as well as inventoried code, so that total is not limited to flow from inventoried code. None of this
changes a score.

## Method

`py -I tools/closure_review.py --data D:/GOG/F-117A --census D:/f117-gate/census.tsv --route-cover
D:/f117-gate/route-cover-20261020b --out DIR` (set `F117R_CPU_DLL` to a copy of `f117cpu_api.dll` when `build/`
has none). Read-only; about 6 s. Known code is `recompiler/discover.py` with heuristics off, seeded from declared
entries, accepted capture instructions and the inventory sources (zero-byte census rows are listed, not seeded),
then re-seeded with every resolved target until nothing new appears. Each site carries its mechanical evidence:

- **Pointer cells** (`[disp16]`, near and far): the static image value (relocated segment words noted) and every
  writer of each word in all known code, matched by offset whatever the segment override, with the value written
  (immediate, `MOV r,imm` before it, `MOV [x],CS`, or the ES:BX of an INT 21h AH=35h); plus instructions that take
  the cell's address as an immediate. A null word counts only when nothing writes it and a zero test precedes the
  site.
- **Tables**: `jmp/call word [CS:][bx+disp]` with a `CMP reg,N` bound in the straight-line code before it.
- **Vectors**: INT 21h AH=25h with DX an immediate and DS from CS or a relocated immediate; `LDS DX,[cell]`
  restoring a value only AH=35h wrote is external; direct stores through a segment register loaded with 0.
- **Code-segment writes**: stores through CS:, or ES/DS loaded from CS. A direct operand that is no instruction
  byte of known code is data in the code segment.
- **Captures**: every route record whose bytes differ from the image (the rule of `census_classify.py`).

Verdicts: `closed` (every target is inventoried code at a known instruction start, an external DOS/BIOS vector,
or a guarded never-written null), `not-code`, `unresolved` (with its reason). Route observation alone closes
nothing: there is no `closed-by-route-only` verdict in this pass because no target set was closed from captures.

Original output: `D:/f117-gate/p2-closure-20261201/out/`; its `sites.tsv` (913 rows, SHA-256
`c777fb14...69e22147`) reproduced byte for byte on the `516f5c7` tree. The original `flow-gaps.tsv` counted
4,076 bytes, but included inventoried bytes when an instruction crossed an inventory boundary and could omit
uncovered instruction tails. A corrected byte-union recount gives 4,066; its fresh output is
`private/p2-closure-byte-exact/flow-gaps.tsv` (SHA-256 `29da61d9...d8152dc4`), and its sites file is unchanged.
Boundary and overlap tests are in `tests/test_closure_review.py`. Reproduction does not independently validate
the scanner's classifications or remove the limits below.

## Result by kind

| Kind | Sites | Closed | Not code | Unresolved |
|---|---:|---:|---:|---:|
| Pointer-cell calls/jumps (`ind-cell`) | 119 | 79 | - | 40 |
| Table/struct/stack calls/jumps (`ind-mem`) | 54 | 0 | - | 54 |
| Register calls/jumps (`ind-reg`) | 28 | 0 | - | 28 |
| PUSH then RET/RETF (`retf-dispatch`) | 9 | 9 | - | 0 |
| INT 21h AH=25h (`vector-set`) | 44 | 27 | - | 17 |
| INT 21h AH=35h (`vector-get`, read only) | 15 | 15 | - | - |
| Direct IVT stores (`ivt-write`) | 58 | 0 | - | 58 |
| INT 33h callbacks (`mouse-callback`) | 3 | 0 | - | 3 |
| Code-segment writes (`cs-write`) | 193 | 193 | - | 0 |
| EA 0000:0000 slot runs (`slot-table`) | 90 | 0 | - | 90 |
| Changed capture records | 300 | 112 | 188 | 0 |
| **Total** | **913** | **435** | **188** | **290** |

Closed cells are mostly the Microsoft C run-time hooks in the seven programs: `0D6D6h`-guarded floating-point hooks
that point at a `RET`, the `_amsg_exit`/termination cells, never-written far hooks behind `CMP [x],0`, and the
game's own near function-pointer cells (DSWAP `[2470]`, END `[3F80]`, START `[8D6A]`, four immediate writers each).
The 112 closed capture records are the LZEXE stub before its copy (see static-code-review.md); the 187 zero windows
are the damaged-driver route's unbacked captures and one record is START's window filed as VGAME. Pass 2 in
`tools/closure_review.py` (`REVIEWED` / `GAPS`) verified and closed all 9 `retf-dispatch` sites (7 CRT PSP:0000
`xor ax,ax; push es; push ax; retf` exits plus `MPS_LOGO` `_aFchkstk` and `stackavail` far-caller returns), all
24 `cs-write` sites (12 runtime-jump far-pointer operands pinned by `docs/census-runtime-jumps.tsv`, 2 `MPS_LOGO 00DA`
thunk displacements, 4 `ISOUND.117`/`RSOUND.117` ISR DS-save immediate operands, `F117.COM` command-tail buffer copy
into `05F5+`, and 5 `MGRAPHIC` selector-table/RAM-buffer writes), the 6 1-byte census-boundary holes already matched
in `src/matched/matched.c` and proved in `named-cover` (`END 0276/14CF/4182/4F92`, `PLAYER 15B1`, `VGAME E8F3`),
and 13 non-code bytes (`VGAME 0000:000C` null header zeros; relocated `DGROUP` words after non-returning calls in
`END 4EB9`, `PLAYER 117D`, `START 8FC3`).

## Unresolved findings

Each row of `sites.tsv` with verdict `unresolved` names its reason. The substantive groups:

| Finding | Evidence | Why open |
|---|---|---|
| Installed INT 23h handlers outside the inventory | PLAYER `0000:254E` installs `0000:25A2` (37 bytes); MPS_LOGO `0146:1D32` installs `0146:1D8D` (41 bytes); both registrations are reviewed `unreached-held` code | The handler bytes are in no inventory source |
| Sound-driver dispatch tables reach uninventoried code | `cmp bx,2Dh` bound, 46-word tables at ASOUND.117 `01B6:0911`, ISOUND.117 `019C:05CA`, RSOUND.117 `023E:119D`; three-word tables in the three `.LOG` drivers; 2,999 bytes of the three `.117` drivers in flow gaps | Entries no route ran; the function numbers callers can pass are not closed here, nor is the bound's doubling checked |
| Overlay entry tables | MGRAPHIC declared entries at `019C:01B3`, `046F`, `0480`, `0486`, `056D`, `07C2`, `07E0`, `07E8`, `1122`, `11DE`, `12C2`, `12DE` (205 bytes incl. fall-through); NSOUND.117 entry `0006:000E` (3 bytes) | Not executed or reviewed; reachability depends on which programs bind and name the matching slots |
| Entry slots outside the inventory but named by inventoried far calls | SETUP `024C:0AC2`; DSWAP `0225:09E0`, `09EA`, `0AA3`; START `0A95:6ABC`, `6AD0`, `6B89`; VGAME `1E42:021E`, `0228`, `02EB`; END `05FA:24FE`, `2508`, `25CB` | Slot bytes are code (a bound far jump) in no inventory source; targets need the binder's per-slot table |
| MPS_LOGO thunk dispatcher modifies its own instructions | `00DA:0015 pop cs:[001F]` and `00DA:0026 pop cs:[0038]` rewrite the displacement of `jmp far cs:[..]` at `001C` and `call far cs:[..]` at `0035`; the far pointer read is the thunk's own words, filled by binder `00DA:0491`; thunks `00DA:0088`, `00B9`, `0129` (56 bytes) are outside the inventory | Target set is the `.LOG` headers' eleven entries; not tied to inventory here |
| Inventory holes at row boundaries | END `0276`+3, `14CF`+2, `4182`+2, `4F92`+2; PLAYER `15B1`+2; START `85C9`+3; VGAME `E8DD`+7, `E8F3`+1; SETUP `1E3B`+14; MPS_LOGO `0146:0102`+15 | Instruction bytes fall-through-reachable from inventoried code but in no source |
| Bytes after calls that may not return | SETUP `15F0`+16, PLAYER `117D`+3 (relocated DGROUP word), START `8FC3`+3, END `4EB9`+4, VGAME `E79D`+14 | Likely data after `_amsg_exit`; the callees' non-return is not proved here |
| Stack-built and parameter pointers | `lcall [bp-0Eh]`/`[bp-10h]` (int86/intdos thunks) in DSWAP, PLAYER, START, VGAME, END; `call [bp+6]`, `call [bx]` in START/END; signal tables (`call/lcall [bx]`, `[bp-4]`) in PLAYER/MPS_LOGO | Callers and table writers not enumerated |
| Switch and formatter tables without a found bound | 14 `jmp cs:[bx+disp]` sites in START, END, VGAME, PLAYER, MPS_LOGO, DSWAP and the drivers; VGAME `1377:0047..0062` graphics table through a writable pointer (static-code-review.md group A) | Bounds come from earlier byte tables or a pointer cell |
| Run-time chain jumps and vector stores | Driver INT 8/INT 0Ah chains (`ljmp cs:[48]`, `[541]`) and 58 direct IVT stores (VGAME `0FB2` INT 0 swaps, `1132` INT 9, `120A`, drivers) | Values copied from the IVT or computed; the timer/keyboard `EA` operands themselves are pinned by `census-runtime-jumps.tsv` |
| Launcher far calls | F117.COM `021C`, `025A`, `03C2` through cells filled from the loaded driver header and the child's PSP | Target set is the drivers' header entries; launcher stays original |
| Mouse callbacks | SETUP `0237:0021`; MPS_LOGO `00DA:0500`, `0611` (callback `00DA:0677` per static-code-review.md) | ES:DX not traced by the tool |
| Slot runs | 90 runs (66 are MPS_LOGO's 7-byte thunks) | `D:/f117-gate/slots-review-20261021/` covers binding and naming of dead slots, not every live slot's target |

The encoded SETUP rows (`01E1:0050..030C`) were not decoded into known code by this tool; their bootstrap XOR pass
is itself a code-segment write and its unresolved entry paths stand as recorded in static-code-review.md.

### Sound command bound: signed values remain open

An additional direct disassembly check on 1 December confirmed that all three `.117` command dispatchers load
`BX` from `[BP+6]`, compare it with `002Dh`, use signed `JG` to reject larger values, and double `BX` before
the word-table call: ASOUND `01B6:0B9B..0BAD`, ISOUND `019C:0091..00A3`, RSOUND `023E:1228..123C`. Thus the
46 listed table entries describe inputs 0 through 45, but this upper-bound check alone does **not** exclude
negative signed inputs. For example, `FFFFh` passes `JG` and doubles to `FFFEh`, selecting a word immediately
before the table. The command producers and any external callers must establish the actual input domain, or
the extra targets must be analysed; the table cannot be closed solely by the scanner's reported bound.

A separate inventory membership check converted each of the 46 listed table targets to a module-linear address
and compared its first byte with the census, validated route captures and reviewed inventories used by this
scan. All 46 targets in each table are distinct; **6 ASOUND, 36 ISOUND and 41 RSOUND target starts** fall outside
those inventories. This is a start-address check, not a count of complete routines or proof that the remaining
targets are matched. It confirms that segment aliases alone do not explain away the missing work. Inputs were
`D:/f117-gate/census.tsv`, `D:/f117-gate/route-cover-20261020b`, and the installed images used for the scan.

## Limits

Writers are matched by direct `[disp16]` addressing and address-taken immediates; a store through a computed
pointer that aliases a cell is not excluded. Cross-module writes (an overlay writing a program's data) are not
modelled. A route capture is a set of instructions, not edges, so it cannot supply a target set.

Pass 2 binary check on the words immediately preceding the three `.117` command tables confirmed they hold non-table
code words (`0xfcc4` before `ASOUND.117 01B6:0911`, `0xc3ff` before `ISOUND.117 019C:05CA`, `0xc364` before
`RSOUND.117 023E:119D`), and comparing `src/matched/matched.c` against the 46 table entries confirmed `40/46`
matched in `ASOUND.117` (`6` unmatched: `1, 17, 21, 22, 34, 42`), `8/46` in `ISOUND.117`, and `5/46` in `RSOUND.117`.
Because route captures only executed AdLib gameplay extensively, the remaining `4,028` unresolved flow-gap bytes
(`2,999` B `.117`, `555` B `.LOG`, `196` B `MGRAPHIC`, `3` B `NSOUND.117`, `141` B bound slots / `MPS_LOGO` thunks,
`78` B `PLAYER`/`MPS_LOGO` `INT 23h` prologues, `14` B `SETUP 0000:1E3B`, `42` B CRT exit-255 / DGROUP gaps) stay
explicitly marked `unresolved` here rather than being hidden or force-closed.

## Wave C1 checkpoint (1 December 2026, late): four routines matched, caller domain audited

**Matched, proved and adopted** (`docs/census-code.tsv`, `src/matched/matched.c`, `tests/func_lockstep.c`): PLAYER `0000:25A2` (37 B) and
MPS_LOGO `0146:1D8D` (41 B), the two INT 23h handler heads (one table-driven helper); SETUP `0000:1E3B` (14 B); NSOUND.117 `0006:000E` (3 B).
Evidence: five seeds (`0x5EED0F117A`, 1, 2, 3, 4) at `--states 4000` with `--only`, **0 mismatching**; compared states per seed about
4,550 / 4,560 / 4,220 / 3,999 (1-3 random-state skips on the NSOUND stub per seed), full instruction coverage reported for every region (16/16, 18/18, 8/8, 2/2).
The INT 23h heads leave by three addresses, so `tests/func_lockstep.c` gained `COVERED_EXTRA_BOUNDARIES` (an exact-address credit for the
second and third exit; nothing is relaxed). Re-run `py -I tools/closure_review.py` after the adoption: unresolved sites **290 -> 288**
(`vector-set` unresolved 17 -> 15), unresolved flow-gap bytes **4,028 -> 3,933** (exactly the 95 B). `py tools/progress.py --title` still reads P2 100.00%.

**`.117` dispatcher input domain** (`tools/sound_caller_audit.py --data DIR`, read-only): every far call to the id-raising slot of VGAME, START, END, PLAYER,
SETUP and MPS_LOGO, plus VGAME's gated wrapper `D3F9` callers (27, one computed site read by hand: `0Dh`/`10h`), pushes an immediate or a zeroing
idiom. Ids seen: VGAME 0, 4-20, 23-25, 32, 40-45; START 0, 2, 26-31, 33, 34; END 0, 2, 26, 28, 36-39; PLAYER 0, 2, 3; SETUP 0, 1; MPS_LOGO 0, 2 -
all within 0..45 and none negative, so the signed `JG` never admits a table word before the table for the shipped callers. Limits: the slot-to-dispatcher
binding is taken from the existing sound map for VGAME and START and from the call shape (ids 0..45 pushed) for the others; DSWAP calls no id slot of this shape.

**Still open in Wave C1:** the mechanical closure of the remaining `REVIEWED`/`GAPS` classes (15 `vector-set`, 3 `mouse-callback`, 40 `ind-cell`, 28 `ind-reg`,
58 `ivt-write`, 90 `slot-table`, 54 `ind-mem`; 85 B bound `EA` slots, 56 B MPS_LOGO `00DA` thunks, 42 B CRT exit-255/DGROUP gaps) has not been done: each needs a read
against the original bytes. Waves C2-C5 not started.

## Wave C2 checkpoint 1 (1 December 2026, late): five LOG-driver routines matched and adopted

ISOUND.LOG `0141` (32 B), ASOUND.LOG `0559` (54 B), RSOUND.LOG `0458` (54 B), `07A6` (93 B, volume message) and `0804` (92 B, pitch-bend message; the
`07A6`/`0804` pair share one parameterised helper with the existing `0860` shape). Five seeds at `--states 4000`, 0 mismatching, 0 skipped, full instruction coverage.
`closure_review.py`: unresolved sites 288 -> 285, unresolved flow-gap bytes 3,933 -> 3,608 (exactly 325 B).

Reading of the rest of the LOG gaps (bytes read against the originals, 1 December): every `.LOG` overlay declares an entry at `0010`; that offset is the 16-byte
title field (`IBM Logo     7-1`, `AdLib Logo   7-1`, `RolandMT-32  3-2`), not code, so ISOUND `0010` (7 B), ASOUND `0010` (2 B) and RSOUND `0010` (6 B) are decoded text. ISOUND `068F` (8 B)
is the tail of the `Copyright (C) 1991 by MicroProse Software` string; ISOUND `06F5`, `0703`, `0713`, `071B` (2 B each) are small words in a table. These are **data, to be
excluded through `docs/census-data.tsv` after a full read, not code to match** (not yet done). Still real code: ASOUND.LOG `04AE` (timer install, 55 B, port wakes), `0754` (135 B),
`107C` (3 B, `jmp 109E`); RSOUND.LOG `0DAC` (3 B, `jmp`); ISOUND.LOG `072B` (3 B, unread); and the 12 MGRAPHIC ranges.

## Wave C2 checkpoint 2 (1 December 2026, late): AdLib timer installer, voice frequency writer, two switch defaults; data text excluded

Matched and adopted (five seeds, `--states 4000`, exit 0, 0 mismatching, 0-3 random-state skips): ASOUND.LOG `0754` (135 B, voice frequency writer through the register writer `02F6`),
`04AE`/`04D9`/`04E2`/`04E4` (55 B, the one-shot INT8 timer installer, split at the PIT-loading OUTs and the STI exactly like RSOUND.LOG `0251..028D`, with `LIVE_FRAMES`, `POPF_STOPS`
and `COVERED` boundaries), and the two three-byte switch defaults ASOUND.LOG `107C` (`jmp 109E`) and RSOUND.LOG `0DAC` (`jmp 0DD4`), which the existing channel-tick bodies
(`0D1A`, `08BE`) used to hand back at; they now execute the jump themselves and both bodies still pass at 4000 states. Unresolved flow-gap bytes 3,608 -> 3,412.

Title field and string text excluded as data (`docs/census-data.tsv`): ISOUND.LOG `0010` (7 B) and `068F` (8 B), ASOUND.LOG `0010` (2 B), RSOUND.LOG `0010` (6 B). `tools/closure_review.py`
`flow_gaps` now takes the unexecuted data bytes a person has read (`data_like` minus route-executed) and leaves no gap there (unit test added); bytes 3,412 -> 3,389.
Still open in the LOG drivers: ISOUND.LOG `06F5`, `0703`, `0713`, `071B` (2 B each) and `072B` (3 B), table words and note-record bytes that no direct operand references (not yet read to a proof).
Open in Wave C2: the 12 MGRAPHIC ranges (196 B).

## Wave C2 checkpoint 3 (1 December 2026, late): MGRAPHIC closed, Wave C2 complete except 11 B of ISOUND.LOG data

The 12 MGRAPHIC ranges (196 B, 22 entries) are matched and adopted: seven bare `RETF` table slots (`046F 0470 0471 056D 07C2 12D4 12DE`), six code-segment word getters
(`0480 0486 048B 0490 07E8`, and `07E0` reading its own immediate), the library-data setter `07ED` (the segment is the relocated word at `07F5`, not 0), the pixel plot head `056E`
(DS from the relocated word at `0571`, hands back at `057A`), `1122` (clear page: far call to `1118`), `11DE` (page copy head, hands back at `1214`), `12C2` (page-table setter with the arguments
of `0791` swapped) and the four far thunks `01B3 01C7 01DB 01EF`. Two immediates that the disassembly shows as `0` (`056E`, `07ED`) are relocated segment words and are read from the loaded code.
Five seeds at `--states 4000`, exit 0, 0 mismatching, 0 skipped. Continuations at `057A`/`1214` and the callees `0203 0224 020E 0219 1118` are stubbed in the fixture (they are proved on their own entries).
`closure_review.py`: MGRAPHIC flow gaps 0; unresolved flow-gap bytes 3,389 -> 3,193; unresolved sites unchanged at 285.

**Open from Wave C2:** ISOUND.LOG `06F5 0703 0713 071B` (2 B each, words 0001, 0007, 0200, 1200) and `072B` (3 B, `ff 68 2c`, the start of 8-byte note-record bytes `ff 68 2c 30 3a 7e 04 d1 | 01 62 04 00 00 7e 04 b9 ...`).
No direct operand references them and their consumer was not identified, so they were not classified as data without proof.

## Wave C3 checkpoint 1 (1 December 2026, late): first seven ASOUND.117 pieces, 172E certified dead

Matched and adopted (five seeds, `--states 4000`, exit 0, 0 mismatching; the 0976 floor needed its `POPF_STOPS` credit row like its siblings): ASOUND.117 `02E6` and `02F6`
(shadow-byte merge, then hand back at the register writer `036B`), `033E` (second entry of the slow register write, falls into the `0348` tail the `033A` body owns), `0320`
(register select with status read-back, 30 delay reads and the port clocks of its sibling `033A`), `063A` and `08C5` (data-offset commands handing back at the record thunks `05C0`/`05DC`),
`0976` (speech stub, `BX = 09B2`). 92 B.

ASOUND.117 `172E` (3 B, `jmp 1754`) is certified dead (`docs/census-dead-ranges.tsv`, proof in the row): the switch at `1726` is entered only from `13D2` after `13B4` (bit 7 set) and `13BF/13C2` (signed byte
above -14) so the byte is `F3h..FFh`, `AX - FFF3h` is `0..0Ch` and the `jbe` always jumps. `tools/closure_review.py` `flow_gaps` now also skips certified-dead bytes no route executed.
Unresolved flow-gap bytes 3,193 -> 3,098; sites unchanged at 285.

**Open in ASOUND.117 (603 B):** `0761` (three routines, 215 B: the seven-record field store, and the two voice-register save/restore walks that call `02E6`/`02F6`/`05A5`; they need register-logging near-callee stubs in
the fixture), `195D`/`1968` (Sound Blaster DSP write/read with status polling loops), `19B3` (DMA test with a 4000h-iteration flag loop and four callees), `1A48`/`1A73` (DMA controller setup, port writes),
`1AA5` (148 B), `1C3B`. **Open in ISOUND.117 (749 B) and RSOUND.117 (1,555 B):** not started. Waves C4 and C5 not started.

## Wave C3 checkpoint 2 (1 December 2026, late): ASOUND.117 voice-register helpers `0761`, `0782`, `07C7`

Three routines (215 B) matched and adopted, five seeds at `--states 4000`, exit 0, 0 mismatching: `0761` (CX = 0E9Ah into one field of seven voice records), `0782` (save and clear the
noise bytes, write seven operator-level registers through `02E6`) and `07C7` (the same seven through `02F6` from the voice records, restore the noise state, arm the effect flags through `05A5`,
hand back at the RET `0838`). The fixture stubs the callees with `plant_near_logging_stub`, a register-logging near stub (folds FLAGS, AX BX CX DX DI SI BP into a log word and counts itself), so every call's
registers are compared. The stub must not use POPF: a POPF makes the run loop look at events and ended the matched body inside the stub (found by tracing the matched side's final IP). Unresolved flow-gap bytes 3,098 -> 2,883, sites 285 -> 284.

**Open in ASOUND.117 (388 B):** `195D`/`1968` (Sound Blaster DSP write/read with status polling), `19B3`/`19E7` (DMA test with a 4000h-iteration flag loop and callees), `1A48`/`1A73` (DMA controller port setup),
`1AA5`/`1AF6` (IRQ vector install and restore: IVT writes and PIC mask writes, 148 B), `1C3B`. ISOUND.117 (749 B) and RSOUND.117 (1,555 B) not started; C4 and C5 not started.

## Wave C3 checkpoint 3 (1 December 2026, late): ISOUND.117 small command entries (290 B, 38 entries)

26 `LEA BX,record / JMP target` entries (`0635..0727`; targets `0443` and `04DD`), four flag-byte setters (`06C8 06CE 06E3 06E9`), the signed clamp `06D4`, six speech stubs (`0757..0784`, to `0AE6`) and the bit-0 selector `0735`
(hand-back at `0769` or `0772`; the second exit is a `COVERED_EXTRA_BOUNDARIES` row) matched and adopted with table-driven helpers. Five seeds at `--states 4000`, exit 0, 0 mismatching, 0 skipped. In the fixture the shared
targets are replaced by a RET; the `0769`/`0772` plants are made only under `0735` (they are entry points themselves: the first smoke run overwrote them and showed it as a mismatch). Unresolved flow-gap bytes 2,883 -> 2,593, sites 284 -> 283.

**Open in ISOUND.117 (459 B):** `09E9` (132 B), `0A6E` (19 B, the tail of a divide-by-3 routine), `0AE6` (214 B) and `0BC4` (94 B). ASOUND.117 388 B and RSOUND.117 1,555 B open; C4 and C5 not started.

## Wave C3 checkpoint 4 (1 December 2026, late): the sound-effect engine's INT 8 vector pair and rate tail, ISOUND.117 and RSOUND.117 (226 B)

`ISOUND.117` `0BC4`/`0BF3`/`0A6E` and `RSOUND.117` `09EA`/`0A19`/`0894` are one engine compiled into both drivers with different cells, so two parameterised helpers cover all six: the save and restore of the INT 8 vector
(state byte `66h`/`33h` guard, ES = 0, copy of `0000:0020/0022` to or from two CS words) and the rate tail (`BX + 1`, `AX / 3` low byte to a DS cell, `BL` to a CS cell, pop `BX` and `AX`). Five seeds at `--states 4000`, exit 0,
0 mismatching, 0 skipped. The tails pop two words the entry state supplies above the return word, so their RET runs at `entry_sp + 4`: `run_to_ret` got a per-entry rule for it (as its neighbours have) and the fixture plants the
return word in the second stacked slot. Unresolved flow-gap bytes 2,593 -> 2,367, sites 283.

The RSOUND.117 gaps `080F` (132 B), `090C` (214 B) and `09EA`... mirror ISOUND.117 `09E9` (BIOS clock read through INT 1Ah and DOS set-time through INT 21h, with a BCD helper) and `0AE6` (214 B): same sizes and shape.
**Open: ISOUND.117 `09E9` 132 B, `0AE6` 214 B; ASOUND.117 388 B; RSOUND.117 1,329 B.** C4 and C5 not started.

## Wave C3 checkpoint 5 (1 December 2026, late): RSOUND.117 speech stubs and pitch-bend sender (100 B)

(Correction to checkpoint 4: the RSOUND.117 gaps that mirror ISOUND.117 `09E9`/`0AE6` are `080F` and `090C`; `09EA` was the INT 8 vector save, already done.)
`RSOUND.117` `0577 0580 05A1 05AA` (speech stubs to `090C`), `0589` (bit-0 selector with its `059B` tail) and `04B9` (MIDI pitch bend, status E0h; the sibling of the `0490`/`04E1` controller senders, sharing their byte-writer-logging fixture) matched
and adopted. Five seeds at `--states 4000`, exit 0, 0 mismatching; the sibling entries `0444 0490 04E1` still pass after the fixture change. Unresolved flow-gap bytes 2,367 -> 2,267, sites 283.
**Open: ASOUND.117 388 B; ISOUND.117 `09E9` 132 B and `0AE6` 214 B; RSOUND.117 1,229 B** (`060F` volume-scaling loop 91 B, `080F`, `090C`, `0A9F` 47 B, `0D6C` 190 B, `0EA9` 9 B, `0F2C` 108 B, `0FBB` 112 B, `1033` 15 B, `104A` 133 B, `10D6` 14 B, `10F5` 36 B, `124C` 189 B, `1321` 35 B and the `05F5` 17 B wrapper). C4 and C5 not started.

## Wave C3 checkpoint 6 (2 December 2026): RSOUND.117 volume scaler, voice-start entries and scripts; DOS-time and BCD mirrors (753 B)

`RSOUND.117` `060F` (volume-table scaler), `05F5` (its far entry), `1322` (argument store), `1321` (bare RETF), `0A9F` (INT 0Ah vector restore with STI before RET), the voice-start entries `0EA9 1033 104A 10D6 10DD 10F5 110B 1112`, the LEA CX / CALL / JMP scripts `0F54 0F5B 0FBB 0FD7 0FEC 100F 1059 1060 1067 1075 107C 1083 108A 1091 10AC 10B3 10BA 10C1 10C8` (one table-driven routine, calls through the registry), `0F2C 0F40 0F62`, and the mirrors of the PC-speaker DOS-time routine and its BCD converter: `ISOUND.117` `09E9`/`0A09`, `RSOUND.117` `080F`/`082F` and `12D5`/`12F5` (one base-relative routine, table of entry and helper) matched and adopted.
Fixture notes: a jump into a stubbed callee entry needs the stubs in `g_end_lo/hi` (the original's RET runs outside the named span), and a hand-back target outside the entry's own bytes needs a `SPANS` row whose `from` covers it (the snapshot is taken only inside the span). Five seeds at `--states 4000`, exit 0, 0 mismatching. Unresolved flow-gap bytes 2,267 -> 1,514, sites 283.
**Open: ASOUND.117 388 B; ISOUND.117 `0A1D`, `0A4B`, `0AE6` and neighbours; RSOUND.117 `0D6C` group (190 B), `1098`/`124C` (189 B), `090C`, `0A3E`-`0A9E` area, `0FBB` neighbours and the remainder.** C4 and C5 not started.

## Wave C3 checkpoint 7 (2 December 2026): sound-effect engine timer set-up, rate, start, tail and shutdown in ISOUND.117 and RSOUND.117 (418 B)

`ISOUND.117` `0A1D 0A4B 0AE6 0B42 0B5C 0B71` and `RSOUND.117` `0843 0871 090C 0968 0732 0797` (one table-driven routine each for the timer set-up, the rate, and the start/tail/shutdown family; the code addresses of the two drivers differ by 01DAh, the cells by fixed offsets) matched and adopted. Five seeds at `--states 4000`, exit 0, 0 mismatching; `--check-module-rules`, `--check-io-rules` and `check_observer_collisions.py` pass.
Notes for the audit: the start is split at the PIC mask write (`out 21h`), which wakes the run loop (the documented wake stop, credited by `wake_stop_reached`); its last block (`0B42` / `0968`, ten instructions through STI) is a separate entry proved on its own with a fixed 10-clock hand-back at the wait loop. The wait loop itself (`CMP CL,0 / JE`, `0B57` and `097D`, 5 bytes each) stays original code: only the timer handler can end it (the documented hardware wait-loop exception). The start patches its own two immediates (`b+69h..b+6Dh`); the self-change guard exempts exactly those five bytes for that entry and the whole-memory comparison still checks them. A faulting divide in the rate routine is the original's (hand-back after the DIV with the address after it, as the original pushes).
Unresolved flow-gap bytes 1,354 -> 936, sites 283. **Open: ASOUND.117 388 B (195D 19B3 1A48 1AA5 1C3B); RSOUND.117 `0D6C` group 190 B, `1098`/`124C` 157 B and the remainder; ISOUND.LOG 11 B; plus the non-sound gaps listed in `flow-gaps.tsv`.** C4 and C5 not started.

## Wave C3 checkpoint 8 (2 December 2026): RSOUND.117 pitch/volume sender, channel-restore group and voice entry (348 B)

`RSOUND.117` `124C` (pitch/volume message pair through the byte writer `0C7C`, tail jump), `12A8`/`12AE` ([152Eh] flag), `12B4` (far shutdown entry), `1098` (voice entry), and `0D6C 0D9F 0DB0 0DC1` (all-notes-off sweep, channel messages with tail jumps, channel restore) matched and adopted. The tail JMPs hand back at `0C7C`; the original's RET through the fixture's writer stub is accepted by a `run_to_ret` rule (as for `0E4C`/`0E70`). The second entry `124Fh` (after the argument load) is not registered: the original code runs it when `1098` calls it, and its bytes are inside the `124C` row. Five seeds at `--states 4000`, exit 0, 0 mismatching; module, I/O and observer checks pass.
Unresolved flow-gap bytes 936 -> 589, sites 282. **Open: ASOUND.117 388 B (`195D 19B3 1A48 1AA5 1C3B`: Sound Blaster DSP polling, DMA set-up, IRQ vector install); the two 5-byte wait loops; ISOUND.LOG 11 B; non-sound gaps (DSWAP, END, MPS_LOGO, SETUP, START, VGAME thunks, about 180 B).** C4 and C5 not started.

## Wave C3 checkpoint 9 (2 December 2026): ASOUND.117 Sound Blaster DSP, DMA and IRQ routines (374 B)

`ASOUND.117` `195D` (DSP write with its ready poll), `1968` (DSP read), `1A48` (DMA channel 1 set-up), `1A73` (segment:offset to page and offset), `1AA5`/`1AEA` (hook the card IRQ; the PIC mask write wakes the run loop, so the last block is a separate entry proved on its own with a safe flags word), `1AF6`/`1B0D` (unhook), `1C3B` (DMA read program through `1A48` and `195D`), `19B3`/`19DC` (DMA test prefix and tail) and `19E7` (DSP version probe) matched and adopted. Five seeds at `--states 4000`, exit 0, 0 mismatching; module, I/O and observer checks pass.
Documented exceptions left as original code, all of them instructions only the hardware or the harness's own return word can drive: the three timer/IRQ wait loops (`ASOUND.117 19D3` CMP [190Dh] / JNE / LOOP, 9 bytes; `ISOUND.117 0B57` and `RSOUND.117 097D` CMP CL,0 / JE, 5 bytes each: only the IRQ or timer handler ends them) and the `POPF` / `RET` join at `ASOUND.117 1B37` (2 bytes, shared by the unhook's early exit and its tail: a fixture entered there pops the harness's return word as a flags word, TF included, so its lockstep would be meaningless; the unhook's last block is proved up to the join with the original run ended there as a wait prefix).
Unresolved flow-gap bytes 589 -> 215 (21 of them the exceptions above, 11 `ISOUND.LOG` table bytes, about 183 non-sound thunks), sites 282. C4 and C5 not started.

## Wave C1/C3 checkpoint 10 (2 December 2026): every flow-gap byte reviewed (0 unresolved)

The 215 flow-gap bytes left after checkpoint 9 are now all hand-checked entries in `GAPS` (`tools/closure_review.py`): `closed` 210 B, `not-code` 18 B, unresolved 0.
- 85 B `EA 0000:0000` template slots of the overlay tables (DSWAP, END, START, VGAME, SETUP): each slot index is computed from the program's binder base (`D:/f117-gate/slots-review-20261021` bases: DSWAP `0225:08DC`, END `05FA:23FA`, START `0A95:69B8`, VGAME `1E42:011A`, SETUP `024C:08A6`); indices 52, 53, 54, 55, 56, 91, 93 are written by the binder from the MGRAPHIC and MISC overlay headers, SETUP slot 108 is bound by no shipped overlay and named by no far call.
- 56 B `MPS_LOGO 00DA` thunk-table entries (dispatcher call, displacement words, template slot): the dispatcher's own `cs-write` sites are the closed entries above.
- 42 B C start-up exit(255) arms (`MPS_LOGO 0146:0101`, `SETUP 0000:15F0`, `VGAME 0000:E79B`): the stay-original "C start-up" design rule.
- 21 B the documented hardware wait loops and POPF/RET join of checkpoint 9; 11 B `ISOUND.LOG` data cells (`not-code`; they sit after the copyright string, zero fill with isolated values, and no known code reaches or addresses them).
**Open: the 282 unresolved closure *sites* (slot-table 90, ivt-write 58, ind-mem 48, ind-cell 40, ind-reg 28, vector-set 15, mouse-callback 3), and C4/C5.**

## Wave C4 and slot tables (2 December 2026)

**C4 (full-table floors).** `func_lockstep --states 4000` over the whole table (seed `0x5EED0F117A`, 24 shards through `tools/func_lockstep_par.py`) now exits 0: 2,330 matched routines, 0 mismatching, 0 floor failures. The 143 hand-back rows that had no `.boundary`/`.clocks` got them from a measured histogram of where their uncredited states ended (`FLHB=1` prints `HB ip clocks count` per routine: one boundary per row, a fixed clock when every state ended at the same clock, `0xFFFFFFFFu` when the clock varies, further hand-back addresses with at least 50 states in `COVERED_EXTRA_BOUNDARIES`); 132 rows were filled that way and 18 extra boundaries added. Eleven rows were not hand-backs but wrong counts: their `insns`/`floor` exceeded the number of instructions their own `len` covers (decoded and compared with the census rows: `PLAYER 0984` 27 -> 25, `PLAYER 09B8` 28 -> 26, `PLAYER 0A20` 150 -> 133, `SETUP 0EF0` 25 -> 18, `SETUP 1454` 33 -> 32, `SETUP 0F19` 13 -> 12, `DSWAP 06C1` 21 -> 18, `START 585C` 22 -> 21, `START 9D62` 2 -> 1, `PLAYER 01B7` 32 -> 39 with its chain arm now reached) and `SETUP 149C` has an unreachable alignment `NOP` (floor 15 of 16). Three loop-entry/ISR fixtures needed work: `MPS_LOGO 006D:00DE` and `0146:148B` got `LIVE_FRAMES` rows and fixtures (their frames were missing, so every state ran long), and `PLAYER 026B:01B7`'s chain arm, never compared before (its states ran long), exposed a real defect in `player_timer_isr_body`: the arm's `POP SS` did not set the interrupt shadow (`inhibit_at`), fixed in `src/matched/matched.c`. The `RSOUND.117` engine tail and shutdown fixtures keyed `0732`/`0797` instead of `0982`/`0997` (the code addresses are `b+76h`/`b+8Bh`): fixed, both prove on five seeds. 19 old rows remain `not testable here (routes only)` by design (routes prove them; they carry no floor).

**Slot tables.** `tools/closure_review.py` now closes slot-table runs mechanically (`slot_verdict`): the binder pattern (`BB base / BF 1C 00 26 8B 05 B2 05 F6 E2 03 D8 BF 22 00`) must carry the table base (DSWAP `0225:08DC`, END `05FA:23FA`, START `0A95:69B8`, VGAME `1E42:011A`, SETUP `024C:08A6`, PLAYER `02A3:11C0`), the overlay headers (`MGRAPHIC` first 0 / 84 entries, `MISC` first 90 / 6, the four `.117` drivers first 100 / 5) must carry their ranges and every header entry must be inventoried known code, a slot that no binder writes must be named by no relocated far pointer, and the EA templates of the saved INT 8/9 chains must be rows of `docs/census-runtime-jumps.tsv`. Which overlays each program loads comes from the slot review of 21 October 2026 (SETUP binds only `MISC`, PLAYER only the sound driver, DSWAP `MGRAPHIC` and `MISC`, START/END/VGAME all three; MPS_LOGO's own 7-byte thunk table is filled from the logo drivers' headers, index 100, eleven entries). Result: 89 of 90 slot-table sites closed (`SETUP 02D66` by a reviewed entry: slots 5 and 47 are named only by functions nothing calls). **One slot site stays open: `SETUP 02F5A`, slot 108**, called at `SETUP 01086` by the INT 8 handler when `[0E34]` is not 1; the review found no way to make that true but did not certify it.
Unresolved sites 282 -> 193.

## Wave C5 closure (2 December 2026)

**Result:** `py -I tools/closure_review.py` reports 0 unresolved sites (205 `cs-write`, 121 `ind-cell`, 54 `ind-mem`, 28 `ind-reg`, 62 `ivt-write`, 3 `mouse-callback`, 90 `slot-table`, 44 `vector-set`, 15 `vector-get`, 9 `retf-dispatch`, all closed or `not-code`) and 0 unresolved flow-gap bytes (482 B closed, 18 B `not-code`).

**Matched in this wave** (five-seed `--states 4000`, 0 mismatching, adopted in `docs/census-code.tsv`): the sound-effect engine interrupt group (ISOUND.117 `08BC`..`0901`, RSOUND.117 `06E2`..`0727`, 12 entries), ASOUND.LOG `0321`, the two MPU-401 interrupt handlers (RSOUND.117 `0D3B`, RSOUND.LOG `03D9`), and eight ASOUND.117 Sound Blaster playback routines (`1B9A 1BE3 1BF0 1C66 1C81 1C94 1CA4 1CBF`) that the improved switch-table tracer reached.

**Mechanical rules added to `closure_review.py`:** C run-time idioms (`POP r ... JMP r` returns, the `_initterm` near and far table walks), saved-vector restores read from the vector table, a dead-restore guard (`CMP byte [flag],0 / JE` on a never-set flag), dead far cells (`MOV CX,[seg] / JCXZ` on a static-zero never-written pair), `POP [cell]` / `JMP [cell]` returns and saved-vector chains, optional callback arguments and record callbacks (`CALL [BP+d]` / `CALL [BX]` behind a zero test, every caller's pushed value checked), the C library `int86` stack stub, switch-table bounds read from the guarding JA/JAE, `JCXZ`/conditional jumps no longer treated as register writers.

**Hand reviews (not mechanical proofs).** Each carries "Hand review (2 December 2026), not a mechanical proof" in its `REVIEWED` note in `tools/closure_review.py` and rests on the facts below, all read from the original bytes:
- *printf/scanf state dispatch* (DSWAP `1717`, END `56C9`, START `9D57`, PLAYER `1ACF`/`2277`, MPS_LOGO `1036`/`1B1F`): the 8- or 6-word tables are listed as reviewed targets; the bound is the C library's state count, not a computed bound.
- *signal()/raise() machinery* (PLAYER, MPS_LOGO): `signal()` (PLAYER `24DE`, MPS_LOGO `1CB8`) and MPS_LOGO `raise()` (`1ADE`) have no call or word reference in their modules, the SIGFPE hook cells are static 0 and never written, and `raise()` tests them before any hook call; the INT 23h handler `25A2` is installed only by `signal()`.
- *vector restores* (END `5020`, START `8CFE`, PLAYER `14D6`, MPS_LOGO `027F`): the saved words are written right after the matching `INT 21h AH=35h` (END `4EC1`, START `8CC9`, PLAYER `0593`/`05A4`); MPS_LOGO's restore sits behind a never-set flag; PLAYER's setter is called only with handler `0560` or those saved vectors.
- *MPS_LOGO mouse and cursor module* (`00DA:04DA`..`0677`, thunks into slots 16/32, the `[7B]` cursor arm of the dispatcher): no reference to any entry exists; the program's `9A` calls into `00DA` name only the thunks `0088/00B9/0129` (called from this module), the sound thunks, `0352`, `0491`, `04C4`.
- *SETUP slot 108* (`lcall 024C:0AC2` at `1086`): runs only when `[0E34]` is not 1; `[0E34]` is stored 1 at `0FC0` before the handler is installed, the calibration `111A` (called only from `0FD8`) leaves it alone when it is 1, and its other stores (`101F`, `1037`) have no reference.
- *SETUP `1E46`*: the tail at `1E3B` has no reference.
- *VGAME `1377` mode dispatch*: the only call of the mode selector (`1377:000C`) is `VGAME 0000:0091` after `PUSH 004Dh`, so only the record at `1377:007C` (letter M) is reached; the E, C and T records are selected by letters nothing pushes (their routines, including `1377:0619` and `06A3`, are therefore not reached; they stay out of the inventory).
- *END `197E`*: the callback table and callers' immediates (`2200h 3682h 372Fh 3B41h`, table words `1013h 1018h 1021h`).
- *MGRAPHIC `046D`*: returns through the address popped at `03E8`.
- *F117.COM* far calls: the launcher stays original; the cells are filled from the loaded child's header words.
- *ISOUND.LOG `072B`*: data cells.
Three assumptions a reviewer may want to re-check: that "no E8/E9/9A or word reference" also excludes entries reached from other overlays (the searches covered the whole module image), that the static `[0E34]`/`[85F2]` initial values are as read, and the E/C/T mode letters in VGAME.

Final gate (2 December 2026): five-seed full-table lockstep (--states 4000) and the clean-directory 24-shard named-cover run are clean (0 mismatching); progress.py reports P2 100.00% with 0 remaining executed unmatched bytes.
