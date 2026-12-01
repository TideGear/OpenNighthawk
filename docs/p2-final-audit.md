# Phase 2 completion audit

This is a checklist for the final revision, not a claim of completion or a
replacement for the requirements in `progress.md`. The last accepted score
at the start of this audit was 99.83% (commit `516f5c7`). A rounded score or
an isolated fixture result does not close an item.

## Same-day critical path

1. The fresh integrated single-compiler build, selected 64-state smoke, and
   real encoded-dispatch check have run. Resolve the 14 VGAME skips, complete
   instruction-boundary coverage for newly registered candidates, then refresh
   the SETUP multi-seed proof and finish its NOP-entry, mutation and optimized
   checks. Repair failures against the original bytes, not by relaxing checks.
2. Review and integrate the saved front-end and VGAME/DSWAP candidates with
   SETUP in one controlled source snapshot. Re-run changed-body proofs,
   required seeds, coverage and mutations against their actual inputs; inspect
   all skips and first divergences. Check observer collisions before the gate.
3. In the intervals while the compiler runs, resolve the closure findings
   against canonical module addresses and existing evidence. Start with the
   large sound-driver tables and verify bounds, callers, targets and aliases;
   add genuinely missing code to the same work queue. Independently address
   the scanner's computed-writer, cross-module and decoded-code blind spots.
4. Once the integrated snapshot is ready, stop proof work, run one fresh full
   acceptance gate, and reconcile every row below against the final source,
   binaries and published evidence. Reserve at least the previous measured
   42–56 minutes for the gate itself, plus build and repair time.

The review may discover additional reachable code, and candidate failures may
require new proofs. The available evidence does not support promising a
same-day finish; report a missed deadline rather than lower the criteria.

| Requirement | Current evidence and remaining work |
|---|---|
| Route-executed code | The last published progress record reports no remaining route bytes. Reconcile against the final validated route captures and require matching or an applicable second-read design rule. Fixture-only execution is not route evidence. |
| All-code inventory | The last published record still has unmatched bytes. Finish the interrupted SETUP, front-end and VGAME/DSWAP work, review boundaries and aliases, and reconcile the entire current census and static inventory; apply only established design rules or strict dead/data certificates. |
| Error paths and probable-dead code | Recount the current rows and prove remaining machine-option-only failures with lockstep inputs, without test-only machine options. Probable-dead status alone closes nothing. |
| Outside-route references | Reconcile every byte with a supported, evidenced, independently read entry. `probable-dead`, `needs-route`, and `unreached-held` are still open work. PLAYER's `00D5F..00DAF` grayscale exception still needs a selecting route unless the accepted evidence already proves it. |
| XOR-encoded SETUP code | The pinned 585 bytes have an independent transform review. The interrupted matched bodies, fixture and score changes are candidates, not accepted proof. Verify their decoded instruction coverage, mutation sensitivity and real runtime dispatch; preserve hash and instruction-boundary validation and never publish a decoded binary. |
| Packed stub | The independent measurement and second read are recorded in `static-code-review.md`. Confirm the original-by-design rule and packed/unpacked separation remain valid for the final score and captures. |
| Indirect and dynamic entries | `closure-review.md` records a first pass: 323 unresolved sites and 4,066 distinct discovered bytes outside the inventory. Resolve or substantiate each finding, including sound dispatch tables, vector and callback writers, overlays, slot binding, self-modification and computed pointers. The scanner does not cover all computed or cross-module writes and does not decode the encoded SETUP rows; address those gaps independently. |
| Evidence for matched bodies | For each final candidate, retain original-byte and boundary review, positive lockstep comparisons, skips and branch/instruction coverage, required seeds, caught mutations and optimized checks. Re-run evidence whose actual inputs changed; do not count old executables or private pruned runners as final acceptance. |
| Integration and release gates | Check observer collisions and module rules, then run the required full build, CTests, instruction and routine lockstep, route parity, both timing profiles, event-limit, optimized and presentation/host checks on the exact final source. Record inputs, hashes, commands, outcomes and any applicable independent reviews. |
| Final reconciliation | Recompute the score from accepted current evidence, reconcile all denominators and exclusions, resolve all closure findings, and make documentation and the published revision agree. The final audit must establish every requirement, not merely show a percentage. |

## Current candidate warning

The candidate runtime guard now checks the complete reviewed decoded rows at
the nine registered entries. A separate real-dispatch integration check passed
for encoded, decoded and deliberately modified memory. Five 2,000-state runs
on the pinned source and executable listed in `handoff.md` had no mismatches or
skips; their logs and instruction coverage are in `p2-encoded-evidence/`.
Five NOPs after unconditional transfers still need entry analysis and strict
classification. This is not acceptance evidence: mutation, optimized and
full-gate checks remain in progress.

The combined front-end and VGAME/DSWAP candidates compile on the integrated
source. A selected 64-state smoke compared 820 states with no mismatches, but
VGAME `0000:1DA8` and `1058:0CB5` still skipped 9 and 5 states respectively;
all 14 reasons remain unclassified. `MPS_LOGO 0146:1CB8` no longer shows the
previous one-clock mismatch in this smoke, but reached only 68 of 74 named
instructions. The new VGAME/DSWAP entries also need manual `COVERED` rows with
verified instruction boundaries. These results do not establish acceptance.
