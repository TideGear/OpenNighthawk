# Reviewed static code: reachability audit

The analysis (21 October 2026) covered 10,301 reviewed static bytes that the
route captures leave unexecuted and uncredited (the current reviewed static
total is printed by `py tools/progress.py`; what the measure counts is in
[progress.md](progress.md)). It identified no additional route, which does not
prove that no input can reach them. All these bytes remain in the Phase 2
denominator; this review certifies no new dead code.

**Status of the figures (5 November 2026).** The table below is the 21 October snapshot and sums to 10,301 bytes. `py tools/progress.py` now reports 11,601 reviewed static bytes outside the census
(`reviewed_static_bytes` in `tools/census_classify.py`: reviewed ranges that no route executes). That is a different set, so the two numbers are not expected to match, but the 1,300-byte difference has not
been attributed to specific ranges. It is the same size as the SETUP bootstrap region described under "Encoded SETUP code" (585 code bytes and 715 bytes of metadata and prompt data); whether that is the cause
is unchecked. The reconciliation is open, and this review must not be called complete until each of the 11,601 bytes is in a group below or explained.

An independent review checked 27 ranges (6,505 bytes) in groups A and
D-H against the current installed images: hashes, complete instructions, exact
ends and zero observed execution agree. Its direct walk does not resolve every
indirect transfer, callback registration, interrupt vector or pointer writer.
Absence of a direct reference cannot close those entry paths.

| Group | Static bytes | What is established; what remains |
|---|---:|---|
| A: VGAME raster helpers | 1,042 | Normal startup selects M. The reviewed `1377:0204..0356` range also contains EGA and MCGA pixel routines; it is not exclusively CGA/Tandy. Caller and pointer-writer closure remains open. |
| B: formatting arms | 1,251 | Scanned format literals use no modifier states. Variable or constructed format arguments were not fully resolved; some reviewed rows also contain executed arms. |
| C: DSWAP formatting core | 1,104 | Identified callers require floppy-read success or DOS allocation/free failure. The owner declined floppy support, so the floppy path stays original; machine-option-only error paths are proved with test inputs ([progress.md](progress.md#phase-2-completion-requirements-owner-23-24-and-27-october-2026)). Neither is dead code. |
| D: SETUP library cluster | 2,724 | No reachable direct root identified. Indirect runtime calls and callback-table writers remain unresolved. |
| E: picture/stream/span wrappers | 1,480 | No reachable direct caller identified. Writable and stack-supplied callback domains need closure. |
| F: signal and INT 23h shims | 569 | The candidate registration functions install real handlers. Their registration, handler fallthrough and dynamic callback paths must be checked together. |
| G: MPS_LOGO mouse helpers | 230 | Initialization installs an INT 33h callback. Registration and callback pointer writers need closure. |
| H: PLAYER report formatter | 460 | The report helper's direct root has no identified caller. Computed entries and runtime callbacks remain unresolved. |
| I: VGAME spawn/3D helpers | 1,441 | No reachable direct root identified. Computed entries remain unresolved; one reviewed row includes an executed tail. |

## Corrections to the earlier route plan

VGAME startup passes literal M to `1377:000C`. Its dispatch table at `007C`
includes pixel entry `0287`, inside the reviewed range `0204..0356`. Wrapper
`0043` selects that slot through the table. The wrapper itself is not executed
by the captures, so this establishes neither a live player route nor deadness.
It disproves the earlier argument that selecting M excludes the whole range.
The initial table pointer is `0070` (EGA), and initialization changes it to
`007C`; proving all writers and entries requires more than inspecting that
normal initialization.

The saved MPS_LOGO pointer scan used header SS `041A` as its data segment.
Relocated startup and callback code use `0332`. The corrected scan's lack of
candidate initializers remains limited negative evidence. Mouse initialization
at `00DA:04DA` installs callback `00DA:0677` through INT 33h; that callback can
dispatch through a writable far pointer. Signal registration similarly installs
INT 23h handlers in PLAYER and MPS_LOGO, with fallthrough into reviewed code.
These mechanisms must appear in any later per-range certificate.

Whole reviewed rows must not be removed merely because some of their arms
appear unused. Formatting rows in PLAYER and MPS_LOGO, and VGAME's
`120A:0EE9` row, include executed bytes. Any eventual certificate must describe
precise byte ranges and preserve all accepted matching credit.

## Evidence and adoption rule

Private evidence is in `D:/f117-gate/static-route-verify-20261021/`:
`resumed-candidates.tsv/json`, `resumed-audit.py/txt`, `resumed-report.md` and
`group-a-closure.md` (it replaces the report's group A finding) with its
table/writer inventory. `static-route-plan-20261021/` is only a route-planning
lead: its categorical unreachability assertions do not hold.

A later exclusion needs a certificate for each exact range, covering direct,
computed, callback, vector, fallthrough and relevant writer paths under the
supported machine and input conditions. Until that evidence exists, retain
the workload. Lack of current route coverage is not a certificate.

## Encoded SETUP code

`census-encoded-code.json` pins two independently reviewed code ranges at
SETUP `01E1:0050..00CE` and `01E1:0141..030C`: 585 bytes / 268 instructions.
`tools/encoded_code.py` validates them during every census refresh. It pins
the shipped file and immutable image, bootstrap and complete source block,
transform-region hash, complete decoded-block hash and both row hashes.
Only the fixed XOR with the low byte of segment-relative IP over
`01E1:0050..0564` is supported. Code rows must decode to whole instructions
with exact counts and overlap neither another encoded row nor a plain review.
Relocations in the source block are rejected. The installed file and module
image remain untouched; decoded bytes exist only in memory.

The bootstrap transforms 1,300 bytes. Of these, 585 are code and 715 are
metadata, scratch and prompt data; transforming bytes does not make them code.
The accepted rows add 585 workload bytes, zero matched credit. Second-read
`unreached-held` reference entries account for those bytes in the checklist.
No actual entry route or dead certificate is established. The media-check helpers,
BIOS disk retries, saved DOS vector and reencoding tail remain proof work.

The first semantic review and independent transform audit agree on all byte
hashes, lengths, code/data boundaries and unresolved entry paths. Private
evidence: `static-review-20261021/followup-review-report.md` and
`static-route-verify-20261021/setup-xor-independent-report.md`. Five synthetic
validator tests cover altered hashes, phase/bounds errors, overlaps,
relocations, partial instructions, wrong counts and absent review evidence.

## Packer stub (LZEXE 0.91)

Seven programs are LZEXE 0.91 packed (`LZ91` at file offset 1Ch): SETUP, MPS_LOGO, PLAYER, DSWAP, START, VGAME and
END. Each carries the same decompressor after its packed image (`recompiler/modules.py`, `lzexe_stub`, loaded as the
floating module `LZEXE091.STUB`). Measured 1 Dec 2026 from the shipped files (stub offsets relative to the stub's own
segment, the header's CS):

| Part | Stub offsets | Bytes | Instructions | SHA-256 |
|---|---|---:|---:|---|
| Copy up, then decompress | `000E..00F6` | 233 | 121 | `0b10ab4f...c6f983ed` |
| Signature `*FAB*` (data) | `00F7..00FB` | 5 | - | - |
| Relocate, set SS:SP, jump to the program | `00FC..0157` | 92 | 42 | `9dda8285...5ebafaae` |

The 330 bytes `000E..0157` are byte-identical in all seven files (SHA-256 `50b9a005...99da237a6e`). The first
14 bytes (the program's CS:IP, SS:SP and sizes) and the relocation records from `0158` differ per program and are
data. Flow: copy the whole stub upward with a backward `rep movsb`, `retf` into the copy at `002B`; move the packed
image up in 64 KB steps; decompress (bit stream, literal and back-reference runs; a zero length byte ends it at
`00FC`, one segment-normalises both pointers); add the load segment to each relocated word; set SS:SP from the
header; `jmp far cs:[bx]` with BX = 0 (the relocated CS:IP at stub offset 0) to the program's entry. It never returns.

**Design rule `packer stub`.** It stays original: it runs only in the packed representation, before the unpacked
program exists; it moves its own code and ends in a far jump, so no lockstep state can bring it back to a caller
(the same reason the C start-up stays original). It belongs to the packed files, not to any unpacked image, so its
addresses are never credited as program code: `tools/census_classify.py` rejects its 112 route records (the
packed-bootstrap class) and gives it no score, and it is in no P2 denominator. Phase 1 translates it like the rest
of the code, and the parity routes run it for every program start.

Second read (1 Dec 2026, independent reader): re-derived from the shipped files with a separate script
(`D:/f117-gate/p2-closure-20261201/stub_check.py`, output `stub-second-read.txt`), not from `modules.py`. Exactly the
seven programs named carry `LZ91` at 1Ch (the overlays, drivers and F117.COM do not); in each, the stub at header CS
has `000E..0157` byte-identical, `*FAB*` at `00F7..00FB`, and the three SHA-256 values above; x86dec decodes 121
instructions ending exactly at `00F7` and 42 ending exactly at `0158`; Capstone agrees on the flow (backward
`rep movsb`, `retf` to `002B`, 1000h-paragraph moves, zero length byte to `00FC`, value 1 normalises, relocation
loop, SS:SP, far jump). Correction: the second part's hash ends `5ebafaae`, not `0ebafaae`; the final jump is
`jmp far cs:[bx]` with BX = 0. The 112 rejected records are the 16 pre-copy instructions `000E..002A` per program,
recorded under the program's name and rejected as changed code; no capture names the copy after `002B`.
`modules_scope()` excludes the floating module, so it is in no P2 denominator.
