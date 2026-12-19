# R103 speech balance, 12 December 2026

Keep the DAC gain. The takeoff call measured 12.53 dB above the engine here and 11.87 dB on GOG DOSBox with a Sound Blaster Pro 2. DOSBox-X and 86Box measured 14.02 and 14.93 dB. The current peak is only 0.14 dB below full scale. Raising it to match the other two could clip. On the AdLib path the call is quieter than the engine in all four implementations. The GOG AdLib voice varies much less than the other three. Music here follows GOG's AdLib balance, about 5.5 dB above its SB Pro 2 music. The DAC setting replaces speech alone. These are measurements of a single matching radio call and selected scenes. They do not establish exact output for every call, driver or sound card.

## Measurements

Each cell gives raw RMS / sample peak / AC RMS in dBFS. AC RMS removes the mean of each channel in each 10 ms block before measuring energy. That keeps the large zero-frequency OPL bias out of the relative level. The last column gives speech AC RMS minus engine AC RMS in dB. This is a signal-level comparison, without perceptual weighting. All primary windows had zero full-scale samples. The forced OPL2 diagnostic hit the negative rail once and lost the music. Exclude it from the balance decision.

| Capture | Speech | Engine | Music | Logo effect | Speech over engine |
|---|---:|---:|---:|---:|---:|
| 86Box-AdLib | -30.27 / -25.15 / -46.70 | -35.21 / -28.77 / -41.24 | -37.09 / -20.59 / -38.21 | -29.98 / -18.91 / -30.11 | -5.46 |
| 86Box-SBPro2 | -29.02 / -12.34 / -29.19 | -41.04 / -33.20 / -44.12 | -45.31 / -28.79 / -46.44 | -32.94 / -21.82 / -33.06 | +14.93 |
| DOSBox-X-AdLib | -24.47 / -18.18 / -38.02 | -31.69 / -23.16 / -31.79 | -27.20 / -10.94 / -28.29 | -21.22 / -9.83 / -21.34 | -6.23 |
| DOSBox-X-SBPro2 | -17.70 / -1.91 / -17.79 | -31.71 / -23.28 / -31.81 | -32.49 / -16.22 / -33.59 | -21.22 / -9.81 / -21.33 | +14.02 |
| GOG-DOSBox-AdLib | -17.83 / -16.79 / -49.24 | -23.23 / -16.77 / -29.30 | -24.67 / -7.93 / -25.71 | -18.54 / -7.71 / -18.66 | -19.94 |
| GOG-DOSBox-SBPro2-forcedOPL2 | -17.15 / 0.00 / -17.48 | -17.05 / -7.94 / -18.75 | -78.27 / -78.27 / — | -18.54 / -7.61 / -18.66 | +1.27 |
| GOG-DOSBox-SBPro2 | -17.26 / -0.28 / -17.41 | -23.21 / -16.82 / -29.28 | -30.07 / -13.94 / -31.17 | -18.54 / -7.64 / -18.66 | +11.87 |
| OpenNighthawk-DAC | -16.68 / -0.14 / -16.78 | -23.22 / -16.77 / -29.30 | -24.63 / -8.14 / -25.67 | -18.68 / -7.45 / -18.80 | +12.53 |
| OpenNighthawk-OPL | -19.68 / -15.05 / -36.10 | -23.22 / -16.77 / -29.30 | -24.63 / -8.14 / -25.67 | -18.68 / -7.45 / -18.80 | -6.79 |

## Reproducing the checks

Use the front of tools/routes/cargo_pilot.input through 30 seconds after VGAME, selecting AdLib with SETUP choice 2. Use private installs and saves. The intentionally short recording ends before the cargo objective. Mission completion errors are expected. The programs can choose different mission details, so identify the call by its amplitude envelope. Across all main references, correlation of 70 successive 10 ms AC levels against the DAC clip exceeded 0.91 with at most 10 ms alignment adjustment. No signal gain or filtering was applied to the WAVs. The start of each excerpt is relative to its own recording.

- OpenNighthawk uses the original fixes profile, DOS sources, DBOPL, and the stereo 44100 Hz audio dump. Compare adlib-speech=dac and opl. The same replay differs only from 375.795 to 376.609 seconds in the left channel.
- GOG DOSBox 0.74-2.1 uses Ctrl+F6, 9000 cycles and 44100 Hz, with sbtype=none and oplmode=opl2 for AdLib. SB Pro 2 uses 220/7/1, sbmixer=true and oplmode=auto. The first run aborted during the call with DMA segbound wrapping. LOADFIX -16 in a private session shifted the allocation and captured the complete call. No game files changed.
- Custom DOSBox-X uses its AVI audio on an invisible desktop with dummy SDL drivers, nosound=true and the same card choices. The -silent flag forces SBT_NONE in sblaster.cpp. Forcing a single OPL2 on the Pro 2 suppresses the base-port FM writes used by the driver. In that test the engine vanished. Automatic selection restored music and engine. Confirm the DAC by the speech envelope and the marked change from the same driver with SB disabled.
- Custom 86Box uses the DOS 5.00 386DX/33 profile, adlib and sbprov2. Its separate digital tap contains speech only in the SB test during the call. Combine the pre-playback sound and music taps in signed 16-bit units, resampling 49716 Hz FM to 48000 Hz. OpenNighthawk uses reconstructed DAC levels and retains the AdLib synth for other sounds. Different emulators and mixer models have different absolute gains.

Local evidence is in D:/F117A-Scratch-Files/r103-reference and Desktop/ONShots/20261212-R103-speech. Each JSON names the capture directory and start and duration for the four measurements. The 1.5 second speech WAV includes padding. Measure 0.29 through 0.99 seconds. Engine is four seconds of steady running before the later effect. Music is ten seconds from PLAYER. The 3.4 second effect is from MPS_LOGO. Use tools/audio_levels.py SOURCE START END with optional --wav OUTPUT on the raw dump, WAV, AVI or paired 86Box .sound.pcm and .music.pcm files. Use the sound filename for a pair. Exports preserve stereo and reject out-of-range samples.

Example for the GOG reference from its capture directory

    python PATH/TO/tools/audio_levels.py mps_logo_000.wav 375.45 376.15

## Independent volume controls

The host applies the three [Audio Settings](settings.md) levels after driver selection. The guest continues to run with the same requests and clocks at every setting. Mac recordings retain the category of each voice, including calls assembled from several words. The speaker uses its active tune for tones and the mode 0 waveform for speech. DAC speech has a separate held sample.

For AdLib, tag each keyed voice by its sequence and retain that assignment through key release. Channel zero at frequency zero carries speech. The second AdLib chip carries effects. DBOPL and Nuked scale channel contributions before summing, using the same gain for both stereo outputs. At 100% the normal synthesis path stays in use.

Roland parts follow the sequence selected at note-on. Munt and Windows MIDI receive expression changes on the affected parts, preserving the driver's own expression and running status. A physical receiver must implement CC11. Synth response, noise floor and reverb depend on the device.

## Balance between the sources

Measured 16 December 2026 on the sound board's renders: K-weighted loudness of the loudest 400 ms, each source as it was mixed until then.

| Against the Mac recording | Effects (21) | Music (3) | Radio calls |
|---|---:|---:|---:|
| AdLib | -6.7 dB | -5.9 dB | |
| Roland (Munt) | -15.2 dB | -11.6 dB | |
| PC speaker (the driver used with Roland) | | | about -15 dB |

Roland music is 5.3 dB below the AdLib's (5 tunes). The AdLib keeps its DOSBox level, so AdLib-only play is unchanged. The recordings play at
45% (-6.9 dB), Munt at 200% (+6.0 dB), and the PC speaker at 200% when the Roland driver is loaded, where it only speaks (alone: 100%). These are
what 100 means on the four source sliders (`apply_volumes` in main.c). Lowering the recordings avoids clipping: they peak 3 dB below full scale,
and the boosted Roland's loudest tune (39) peaks near -4 dB. Music, Effects and Speech volume still apply on top.

Checked on two recorded Roland flights with the Mac sounds on, the same replay in the old and new build: seconds with only AdLib sound changed by
0 dB, Mac-only by -7, Roland-only by +6. Full-scale samples fell from 100 and 1,604 to none.

### Replay checks

The two 71,413,952-byte stereo captures of cargo_pilot at default levels matched the pre-change DAC and OPL captures respectively. The SHA-256 prefixes are `981f907962` and `34436a9a5a`. The following values are left-channel RMS in signed PCM16 units. The comparison kept effects at 100 and muted music and speech together. The speaker and Munt checks used the same input with the initial driver selection changed. Munt used control 1.07 and seed 1.

| Driver | Logo effect, 1–5 s, before / after | Intro, 10–20 s, before / after |
| --- | ---: | ---: |
| AdLib DAC | 3718.8 / 3718.8 | 1873.5 / 4.0 |
| Speaker | 4735.5 / 4735.5 | 3885.0 / 0.0 |
| Munt | 1210.3 / 1210.3 | 418.7 / 3.5 |

AdLib's muted intro was a constant −4. Its call window at 375.8–376.6 seconds fell from 4531.7 to zero and the engine stayed at 2251.3 over 387–391 seconds. At 50% music, Munt measured 80.7 during the intro. Hardware MIDI was not auditioned.

## R118, 19 December 2026: clean samples and the speaker's pitch

GitHub issue #6 heard static on "cleared for take off". The cause is the original driver, not the DAC mode: ASOUND keeps only each sample's top six bits and maps them through its 64-entry level table (file offset 1D78h), and the recording is quiet (mean swing 10 of 128), so the words land on four or five levels around the middle; the error is a fifth of the signal (signal to error 5.5, against 14 for a plain 6-bit cut). The OPL method shows the same steps about 23 times smaller; the DAC mode played them full-scale. `dac` now plays the sample byte the driver read (170 distinct levels in the call against 28); `dac-levels` keeps the R103 sound. Fix D107 plays the DAC speech at the PC speaker driver's 7,552 samples a second instead of 7,955. The game is untouched: the AdLib replay ends in the same machine hash with each mode and with D107 on and off. Listening page with the methods side by side: https://claude.ai/artifact/38Ksdf52C8LU7No4WmSzbg (private to the owner); clips in Desktop/ONShots/issue6-speech.
