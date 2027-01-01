# Setup release review — 6 November 2026

Status: preparation only; no merge or publication is authorized by this document.
README on the setup branch matches master. Setup wording is held for separate approval.

## Recorded validation

See [Zig setup validation](zig-setup-validation.md) for the clean build, state hashes,
63-route gate, five locksteps and 2,703 GPU picture comparisons. Those results
remain distinct from the full unit/coverage pipeline.

A full default-target Zig build was attempted on 6 November with 12 jobs using
`D:/f117-dl/wizard/clean-full-02/build`. It stopped at `tests/test_rerun.c:132`
and `:133`: `0x061E+2` is a single invalid preprocessing number under Zig's C
compiler. Evidence: `D:/f117-dl/wizard/release-review/unit-build.log`.
The repository test was not changed. Consequently the complete unit suite and
coverage-generation pipeline have not passed under Zig. The ordinary
`build_recomp.py` pipeline also invokes the MSVC-oriented `build.cmd`; the
completed Zig route gate used its explicit parity-only mode and existing Zig
build. This is a release limitation, not a unit-test pass.

## Script review

The setup helpers pin SHA-256 before extraction and execution. A mismatch throws
and prevents that archive's contents from being executed. Download or extraction
errors propagate; no fallback to unchecked tools occurs. Partial work folders can
remain after failure. Rerunning setup now cleans recognized incomplete work
after validating every path, then restarts in the same folder. Completed builds
are preserved. A per-work-folder handle prevents concurrent cleanup; this is
separate from HEAVY.lock, which setup never acquires.

Downloaded Python executes local verification/recompiler scripts; CMake executes
local and downloaded SDL/Munt build descriptions and compiler probes. Ninja runs
build commands. Zig compiles, archives and compiles Windows resources; DXC compiles
shaders. These are executable-code downloads, not data-only downloads. They run as
the invoking user. Visual Studio fallback locates installed Build Tools and runs
its environment script; it does not silently install Visual Studio.

`setup.ps1`, the Python/source/build-tool helpers and `build-zig.ps1` validate
output paths before creating them. Source/game installations and paths through
existing links/junctions are rejected, except for the shortcuts; a OneDrive folder is no link
(`tools/check-setup-shortcuts.ps1`, GitHub issue #10). The game verifier and recompiler read the
supplied install. Builds, generated code, dependencies and caches belong in Work.
The desktop shortcut is the intended write outside Work. Windows may also write
normal user/process caches. Developer `build.cmd` uses its separate user-profile
work folder and checkout build junction; it is not the one-click setup path.
`package-source.py` writes its requested ZIP, sidecar and temporary archive outside
the repository and refuses output inside recognizable game installs. It rejects
symlinks and known game/build artifacts; archive checks complement provenance
review and cannot establish provenance by filename alone.

`setup-standard-user-test.ps1` is a developer-only, owner-authorized harness. Its
admin phase manages only the recognized temporary standard account and test-copy
ACLs. Downloads/build/game launch run in a separate non-admin worker. The worker
clears developer PATH/environment, uses read-only source/data copies, creates the
default desktop shortcut and requests a hidden launch with dummy audio. The
account is disabled in the admin phase's finally block. It does not alter the
original game install. A fresh account on this development PC is not a second
clean PC: installed runtimes, drivers and machine-wide components remain present.

## Release boundary

Only committed source is archived. No downloaded compiler/runtime, original game
data, generated translation, ROM or game executable is part of the release.
Downloaded dependency licenses and notices remain with their downloaded packages;
see [provenance](provenance.md). Zig and DXC licensing arrangement, merge,
README wording and source-only publication remain owner decisions.

## Review scope and pins

Licence notice (added 6 November after review): `tools/setup-licences.ps1` shows the
downloaded tools' licences, including the Microsoft shader-compiler terms (Windows
only, may send usage data, no redistribution), and asks for `YES` before any
download; `-AcceptLicences` agrees non-interactively, and a run without a console
and without that switch stops with nothing downloaded. Tested under Windows
PowerShell 5.1 (accept, refuse, full `setup.ps1` refusal creating no work folder);
the interactive `YES` prompt itself was not exercised in a console and PowerShell 7
was not available on this PC for this change.

Launcher installs (27 December): Quiver Launcher runs `prepare.cmd` from `recomplauncher.json` but does not read
the step's `options`, so it never passes `-AcceptLicences`, and setup used to stop there. Setup now shows the same
terms in a Yes/No window (No is the default button; half an hour without an answer stops). RecompLauncher still
passes the player's agreement and sees no window.
It builds in the temporary folder that RecompLauncher makes in the game's folder and empties after every run
(`.recomplauncher-tmp`), the one place inside the package where build files may go; when that path is too long for
the build, and for every other launcher, in `%LOCALAPPDATA%\OpenNighthawk\launcher-work`.

Decomp Buddy (27 December) unpacks the ZIP and leaves `setup.cmd` to the player. Its Play button starts only an
`.exe` or `.bat` from that folder, and it cannot start a `.bat` when the folder's name has a space, which its
names have. The ZIP stays source only, so after installing from such a folder (`decomp-buddy.json` in it) setup
compiles a 5 KB starter there, `OpenNighthawk.exe`, with the C# compiler of Windows' own .NET Framework
(`tools/launcher-starter.ps1`). It runs `tools/play.ps1`: the installed game if it is the same version or newer,
else this version's setup in its own window. `tools/source-version.txt` holds the commit's time and id for that
comparison; `git archive` fills it in and `tools/package-source.py` refuses a package without it.

Reviewed in full: `setup.cmd`, `build.cmd`, `tools/setup.ps1`,
`tools/setup-python.ps1`, `tools/setup-sources.ps1`,
`tools/setup-build-tools.ps1`, `tools/setup-visual-studio.ps1`,
`tools/setup-paths.ps1`, `tools/setup-retry.ps1`, `tools/check-setup-retry.ps1`,
`tools/setup-standard-user-test.ps1`,
`tools/build-zig.ps1`, `tools/find-f117-install.ps1`,
`tools/package-source.py`, both `tools/cmake/*.cmake` files and all 2,164 lines
of the root CMakeLists.txt. Most of CMake's length is test registration.
The root file is unchanged. Developer CMake can use installed SDL, otherwise its
Git fallback names SDL's release tag; setup supplies the hash-checked SDL tree.
Munt's Git fallback names a complete commit; setup supplies its hash-checked
source tree. Setup does not need Git for either dependency.

[Download inventory](setup-downloads.csv) gives all seven archive names, exact
versions, byte sizes, SHA-256 values, URLs and license inventory. Cached archives
were rehashed on 6 November; all matched the pins. No downloaded archive is
included in the source ZIP. The DXC package contains separate MIT, LLVM/NCSA and
Microsoft terms; it must not be described as solely MIT-licensed. This records
package notices and the download arrangement, not a legal opinion or permission
to redistribute the compiler. The fallback's Microsoft installer is obtained
separately by the user, outside the scripted download inventory.

## Fresh standard-user result

The corrected owner-approved administrator retry passed on Windows 10 Home
10.0.19045. The new `F117SetupTest` account was not an administrator; PATH was
only Windows System32 and Windows PowerShell. Git, cl, CMake, Ninja, Python,
python3 and py were absent from that PATH. The setup copied from commit
`0b4054b` fetched its own tools and built the full app in the new user's local
profile; the builder reported **434.78 seconds**, excluding earlier setup helper
downloads/extraction. The default desktop shortcut targeted that app and was
actually opened. The process belonged to F117SetupTest and remained running for
ten seconds with `F117_HIDDEN_WINDOW=1`, dummy audio and software SDL rendering requested.
The harness stopped only its own game process afterward. The account is disabled;
the test profile/private build are retained. The original install and read-only
private data copy both still verified 18/18 after the launch.

Evidence: `C:/Users/Public/OpenNighthawk-StandardUser-20261106/results/setup.log`
and `results/standard-user.json`. The admin wrapper's process ExitCode property
was null; success is established by the worker's explicit setup/shortcut/owner
assertions and recorded result, not a claimed numeric wrapper exit code.
The first admin attempt failed before worker launch because of an account-member
argument type; the owner authorized the corrected retry. Both attempts' finally
blocks disabled the account when finished.

Limits: same PC, shared installed runtimes, SDKs and drivers; no uninstall of Visual
Studio/Python. The worker had no developer tools on PATH and used downloaded
absolute paths. This run supplied a private GOG copy explicitly rather than
retesting discovery under the new account. Owner-account GOG and Steam discovery
were tested earlier. Hidden ten-second startup does not validate visible output,
interactive controls, sound or a full flight. The separate GPU picture guards
provide the recorded D3D12 evidence. This is not a second clean-PC result; follow
[the user guide](setup-user-guide.md) for that check.


## Remaining release questions

The recorded 2,703 GPU-composed image matches cover the specified guard runs.
They do not resolve the separate **92-of-901 Zig-versus-MSVC Remastered picture
question** documented in [GPU compositor notes](gpu-compositor.md). Its cause is
not established here; recheck with the exact-raster branch after it merges.
No new picture comparison was run during this setup-only change.
Visible gameplay, a second clean PC and the full Zig unit/coverage pipeline also
remain untested. The token spacing fixes it needs were made on 3 December.

Current master was fetched and `git merge origin/master` reported already up to
date: it is already an ancestor of the setup branch. No merge into master was
performed. `build.cmd` still checks the proven Visual Studio 18 Build Tools
vcvars64.bat before vswhere (an explicit F117R_VCVARS override takes precedence).
The README change remains only on `codex/setup-readme-proposal`.

## Interrupted setup and retry validation

An actual Windows PowerShell 5.1 setup run was interrupted during CMake extraction
with 2,669 extracted files present. The same command and same `-Work` folder were
rerun: it logged cleanup of `python` and `tools`, rechecked every pinned archive,
and built f117a.exe, SDL3.dll, shared Munt and all GPU shaders. Build stage:
321.93 seconds. This run used the seven cached archives, not fresh network
transfers, and Windows-system-only PATH on the ordinary non-admin owner account.
Its shortcut target and quoted data argument were verified. This retry test did
not launch the app; the earlier standard-user test covers hidden startup.

Evidence: `D:/f117-dl/wizard/retry-validation-01/interruption.txt`,
`interrupted-2.log`, `rerun.log`, `rerun.err` and its private work folder.
The first diagnostic runner inherited the wrong PowerShell module path; it failed
before hash verification, was corrected, and reused that same work folder.
No checksum mismatch occurred. The original installation verified 18/18 after
completion. A subsequent invocation preserved the completed executable's hash
and reported that setup had already finished.

`tools/check-setup-retry.ps1` passed under Windows PowerShell 5.1 and PowerShell 7:
concurrent-run refusal, incomplete cleanup, unexpected-file preservation, nested
junction refusal, lock-path junction refusal, game-install refusal and completed
build preservation. A separate live CMake diagnostic process also prevented
cleanup until it exited. All setup script syntax and the packaging Python syntax
were checked; `git diff --check` passed. No game/renderer/core-CMake or Phase 2
test edits were made. This is functional validation, not a timing benchmark;
no HEAVY.lock was acquired or held.

Retry cleanup is deliberately limited to folders marked by this launcher. It
checks the entire existing tree and absolute cleanup boundaries before deleting
known partial outputs. Unexpected contents, links and live build tools cause a
plain error. Completed builds are retained. For a separate completed build,
choose another explicit `-Work` folder. The default folder is now stable across
attempts: `%LOCALAPPDATA%/OpenNighthawk/setup-work`.

## Second clean-PC check

Use a Windows 10/11 x64 PC with no developer tools installed. Record Windows
version, CPU, available disk space and graphics driver. Install your own GOG or
Steam game normally. Verify the owner's source ZIP SHA-256, extract it, and run
`setup.cmd` as a standard user. Record discovery, all downloads, elapsed time,
errors, work folder and shortcut target. Launch the desktop shortcut and check
visible output, controls and sound. Confirm the original installation's hashes
are unchanged. Report any failure with the setup console output. Do not publish
the private generated folder or game data with the report.

## Owner smoke test — visible shortcut (one page)

Do this before approving publication. Use the source ZIP and SHA-256 supplied
with the release review. Run as your normal standard user. Keep the setup log
and record Windows version, graphics device/driver, compiler choice and ZIP hash.
Do not set hidden-window, dummy-audio or test replay options for this check.

- [ ] **Build:** extract the ZIP and run `setup.cmd`; answer the wizard (defaults are fine). Confirm the game installation
  is found and verification succeeds. Record elapsed time and the work folder.
  If setup stops, save the error; rerun after resolving it. Never bypass a hash
  check. Expect the OpenNighthawk desktop shortcut after success.
- [ ] **Launch visibly:** double-click that real shortcut. Confirm a visible game
  window opens and the original SETUP questions can be answered. Choose your
  normal input and sound device; AdLib is option 2. Record any blank window,
  missing DLL, unexpected prompt or error.
- [ ] **Start a short flight:** use a practice/training mission. Reach the cockpit,
  take off and fly for a few minutes. Check that the picture updates normally.
  Note the presentation options used; this smoke test does not prove pixel parity.
- [ ] **Controls:** check keyboard/menu navigation, throttle, pitch, roll, views
  and pause. If using a joystick, check calibration and flight control too.
  Record the device and any unresponsive, stuck or unexpected control.
- [ ] **Sound:** listen to music and effects at a comfortable volume. Confirm
  sound reaches the selected device without persistent crackling or dropouts.
  Record the selected driver. Roland/Munt additionally needs your own ROMs;
  do not mark an untested sound option as passed.
- [ ] **Quit:** return through the game/menu and quit normally. Confirm its
  process exits and the shortcut opens it again. Check the original installation
  still verifies with `tools/verify_install.py` using the private setup Python.
- [ ] **Report:** give pass/fail for each item, errors, build time, hardware and
  the ZIP SHA-256. Share logs only after checking them for private paths. Do not
  share game data, generated C, recordings or the privately built executable.

A pass is an owner's gameplay smoke test, not the full Zig unit/coverage pipeline,
a second clean-PC test, or resolution of the 92-of-901 cross-compiler Remastered
picture question. Recheck that question with the exact-raster branch once merged.
Recommend publishing the source-only release only after this checklist passes.
