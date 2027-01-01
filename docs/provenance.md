# Provenance

Where the code in this repository came from, so a change upstream can be
traced and a licence question answered.

## From an earlier private project by the same author

Some of this repository's core CPU and DOS modules began as a port from an
earlier, unpublished reverse-engineering project of the author's own (also
GPL-3.0; nothing here builds against its tree, and it is not public). The
port was taken at that project's commit `cfb8cec9`, which the headers of
`cpu.c`, `cpu.h`, `x86_sem.h`, `dos.c` and `pc.c` cite.

| Here | Changes from the ported source |
|---|---|
| `src/cpu/cpu.c`, `cpu.h` | Semantics moved to `x86_sem.h`; STI/MOV SS interrupt shadow; write tracking of translated bytes; `stop_at`; memory watch and tracing removed; faults leave IP at the instruction |
| `src/cpu/x86_sem.h` | Moved out of `cpu.c`, not changed; `IDIV` of `0x80000000` by -1 now traps instead of faulting the host |
| `src/machine/dos*.c`, `pc.c` | Split into DOS/BIOS and devices, the DOS/BIOS part later by service; extended for play ([architecture.md](architecture.md#the-pc)) |
| `tests/sstest.py`, `sst286.py`, `test186.c` | Paths made configurable |
| `tests/cpu_api.c` | Supplies the two machine hooks itself |
| `tools/unpack.py` | DLL path |
| `src/host/midistream.c`, `.h` | Include guard |
| `src/host/host_keys.h` (`pc_scancode`) | The SDL-to-set-1 table |

`tools/fade_calibration.py` uses calibration routine locations and probe
design from that earlier project's own ISR probe. It assembles its own
wrapper using this repository's assembler and extracts the routines from the
user's installation; it has no dependency on the other project's files and
commits no original game bytes.

The bug tracker ([bugs.md](bugs.md)) restates that earlier project's own bug
catalogue, with citations to it under the name "Reimp" (the author's private
shorthand for it, not a published project). Other documents use the same
name when they cite it.

## The 1991 team

The game is the work of the people below, as its manual credits them (printed page 180). None of their work is in this repository: it
comes from the player's own copy.

| Part | People |
|---|---|
| IBM programming | Joe Hellesen and Ed Fletcher, with David McKibbin, Gregg Kreafle and Andy Hollis |
| Project direction, game design | Jeffery L. Briggs, based on the original F-19 Stealth Fighter by Sid Meier |
| Computer graphics | Kim Biscoe, Barbara Bents and Max Remington III, with Chris Soares and Todd Brizzi |
| World database | B. C. Milligan, with Bruce Shelley |
| Music | Jeffery L. Briggs |
| Sound programming | Ken Lagace, Jim McConkey and Scott Patterson |
| Quality assurance | Alan Roireau, Chris Taormino and Dave Shaefer |
| Manual | Written by Jeffery L. Briggs, introduction by Sean Gallager, edited by B. C. Milligan; direction and design by Iris Idokogi with Susan Ullrich; layout by Susan Ullrich, Cheri Glover-Phipps, Stacey Clark and Iris Idokogi; graphics by Barbara Bents, Stacey Clark and Susan Ullrich; chapter illustrations by Stuart Stein |
| Package design | Creative direction by Moshe Milich |

## From DOSBox 0.74-2.1

GOG's install ships DOSBox's source (`DOSBOX/dosbox-0.74-2.1.tar.gz`, GPL-2
or later, compatible with this repository's GPL-3.0). The DOS this machine
provides follows it where the game can see the difference; the ports are
re-expressed in this code base, not copied files:

| Here | DOSBox source | What |
|---|---|---|
| `src/machine/dos_memory.c` memory allocation | `src/dos/dos_memory.cpp` | MCB chain: allocate (first/best/last fit), resize, free, free a process's blocks, compaction |
| `src/machine/dos_programs.c` `dos_load_program`, `make_env`, `psp_make`, `dos_terminate` | `src/dos/dos_execute.cpp`, `dos_classes.cpp` | EXEC sizing and placement, environment, PSP fields, entry registers, terminate |
| `src/machine/dos_files.c` INT 21h services | `src/dos/dos.cpp`, `dos_ioctl.cpp`, `dos_files.cpp` | Register results of 30h, 33h, 09h, 11h/12h (FCB find, volume label), 2Dh, 43h, 44h, 48h-4Dh, 52h |
| `src/machine/mouse.c` INT 33h | `src/ints/mouse.cpp` | Three buttons, X granularity, position set |
| `src/machine/pc.c` port delays | `src/hardware/iohandler.cpp` | Cycles per port read and write |
| `src/machine/pc.c` scanout | `src/hardware/vga_draw.cpp` | Four-part mode-13h draw timing, retrace display-address latch and chain-4 wrapping |
| `src/machine/pc.c` display palette | `src/hardware/vga_dac.cpp` | Triplet publication, changed-mask updates and alias colours |
| `src/host/audio.c` OPL gain | `src/hardware/adlib.cpp` | AdLib mixer `SetScale(2.0)` before clipping |
| `src/host/audio_mix.h` OPL interpolation | `src/hardware/mixer.cpp` | Equal-rate 14-bit interpolation remainder, arithmetic rounding before channel gain |

Values measured from a running DOSBox rather than read from its source -
the BIOS data area, the memory layout the shell leaves, the VGA register
sets after a mode set - come from `tools/fidelity.py`.

## From 86Box

86Box (GPL-2 or later) is the second reference machine. Its source was read
to build the 386DX/33 timing profile; no files are copied, and its costs are
re-expressed in this code base:

| Here | From 86Box | What |
|---|---|---|
| `src/cpu/timing386.c` | `cpu/386.c` (`exec386_2386`), `cpu/386_common.c` (`prefetch_run`) | How one instruction's cycles and prefetch refills are charged |
| `src/cpu/timing386_ops.h` | the `ops_2386_*` handlers' cycle constants | Per-opcode costs, generated by `tools/ref86box/gen_timing386.py` from `tools/ref86box/ops386.json` |
| `src/machine/pc.c`, `src/machine/dos.c` (386 profile) | the reference VM's port decoding; measured runs (`tools/ref86box/probe386.py`) | Port costs, and the costs of DOS/BIOS services this machine answers natively, calibrated so blocks match 86Box |
| `src/host/speaker.c` | `pit.c` | PIT counter 2 behaviour checked against it, including the counts a load of 1 takes in modes 2 and 3 |

The method and line references are in
[timing386.md](../tools/ref86box/timing386.md).

## Third-party

| Component | Licence | Where |
|---|---|---|
| Zig 0.14.1 (Zig contributors) | MIT | default setup compiler; downloaded from ziglang.org at run time with SHA-256 verification, not redistributed in source releases |
| Nuked OPL3 1.8 (nukeykt) | LGPL-2.1 | `third_party/nuked-opl3/` (vendored unchanged) |
| DOSBox DBOPL 0.74-2.1 (The DOSBox Team) | GPL-2-or-later | `third_party/dosbox-dbopl/`; chip algorithms unchanged, DOSBox mixer wrappers removed; source hashes/adaptations in its README |
| SDL 3.4.8 | zlib | an installed SDL3 if CMake finds one, otherwise fetched at configure time (tag `release-3.4.8`; the GPU renderer path needs 3.4) |
| Munt mt32emu (libmt32emu 2.8.3 era) | LGPL-2.1-or-later | fetched by CMake at commit `6e7c01fb` (or a local source tree or installed package, by option), built as a shared library beside the executables (`F117R_WITH_MT32EMU`, on by default); the MT-32 ROMs are the user's own |
| GNU Unifont 16.0.04 glyphs | GPL-2+ with font exception / SIL OFL 1.1 | `src/host/font8x16.h`, generated by `tools/gen_font.py` |
| SingleStepTests 8088 and 80286 vectors (Daniel Balsom) | MIT | not in the repository; read from a local cache |
| Python, CMake and Ninja | PSF, BSD-3-Clause, Apache-2.0 | downloaded by setup at run time to build the game on the player's PC ([versions and hashes](setup-downloads.csv)); not redistributed |
| The colour-blind aid's method ("daltonization": Fidaner, Lin and Ozguven) | a published method | `src/host/colourblind.c` is this project's own code |
| The Unarchiver's `unar` 1.8.1 for Windows (with GNUstep's `Foundation.1.0.dll`) | LGPL-2.1 | downloaded by setup at run time only when the user imports the Mac version's sounds and graphics files, to unpack their own StuffIt archive or disk image; pinned SHA-256, deleted with the build workspace, not redistributed. The Mac `snd ` decoding (`tools/mac_sounds.py`) is this project's own code |
| The 68020 interpreter, the 80-bit arithmetic and the Macintosh system calls | this project's own code | `src/mac/`; they run the drawing code of the player's own Macintosh copy ([the Macintosh graphics](mac-graphics.md)), of which nothing is here. `tests/m68k_vectors.h` holds what Unicorn 2.1.4 (GPL-2.0, from QEMU) computed for 900 random instructions; Unicorn itself is only used by a developer's check |
| librashader 0.12.0 (SnowflakePowered) | MPL-2.0 (its C headers MIT) | the two headers are vendored unchanged in `third_party/librashader/` (tag `librashader-v0.12.0`); setup downloads the official prebuilt `librashader.dll` (pinned SHA-256) at run time and places it, with Microsoft's `dxcompiler.dll` and `dxil.dll` from the DXC package below, beside the game; setup for macOS does the same with the official `librashader.dylib`; on Linux the player installs the author's package. The game loads it only when `--shader` names a preset. Not redistributed in source releases; no presets are shipped (they carry their own licences) |
| PDFium (Google and contributors), the Linux files built by bblanchon/pdfium-binaries, `chromium/8244` | Apache-2.0, with the licences of the libraries inside it (MIT packaging) | setup for Linux downloads the pinned file (SHA-256), places `libpdfium.so` beside the game and its licence texts in `licences/pdfium`; `src/host/pdfdoc.c` loads it while the manual is open. The functions are declared from PDFium's public headers; nothing is redistributed |
| CoreGraphics, CoreMIDI (Apple); ALSA's `libasound` (LGPL-2.1) | part of the system | loaded at run time for the manual's pages and a MIDI port (`src/host/pdfdoc.c`, `src/host/midiport.c`), with this project's own declarations; nothing copied or downloaded |
| `Windows.Data.Pdf` (Microsoft) | part of Windows | draws the pages of the player's own PDF manual (`src/host/pdfdoc.c`); called at run time, nothing copied or downloaded; the interface ids and method order are declared from the published Windows SDK definitions. The manual itself is the player's: setup copies it to their own library, and the source package refuses PDF files |
| Corrections to the text behind the manual's pages | this project's own work, 25 Dec 2026 | `src/host/manualtext_data.c` holds corrections and word positions for the player's own PDF. Windows OCR and RapidOCR supplied readings of the scans. A second pass with Tesseract and visual checks against the scans covered all 184 pages. [How the game applies the corrections](architecture.md) |
| `dxc` | LLVM/NCSA (`LICENSE-LLVM.txt`), MIT (`LICENSE-MIT.txt`), Microsoft (`LICENSE-MS.txt`); the standalone package is not MIT-only; SDK terms for an SDK installation | setup downloads the pinned standalone compiler at run time; compiles this project's shaders locally, not redistributed in source releases |

This document records the dependency and download arrangement; it is not a legal opinion.

## Not in the repository, ever

The original executables and data, anything unpacked or decoded from them,
the recompiler's output (C derived from the original machine code), coverage
files, recordings and screenshots. All of it is produced from the user's own
copy into a work directory outside the repository.
