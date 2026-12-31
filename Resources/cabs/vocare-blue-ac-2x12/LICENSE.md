# Vocare Cab impulse responses

Copyright © 2023 João Victor Dias.

The 22 `.wav` files in this folder are licensed under the **Creative Commons Attribution 4.0 International License** (CC BY 4.0):
<https://creativecommons.org/licenses/by/4.0/>. They are provided as-is, without warranties.

Required attribution:

> Vocare Cab IRs by João Victor Dias, licensed under CC BY 4.0.

The rest of Timbrex has its own license (AGPL-3.0, in the `LICENSE` file at the repository root). It does not replace or restrict the CC BY 4.0 license for these files.

## Adaptations for Timbrex

- Selected the 48 kHz versions of five single microphones and six supplied microphone blends, each in Regular and EQ voicings.
- Trimmed each file from 500 ms to 4,096 samples (about 85 ms), with a fade-out over the final 1,024 samples.
- Renamed the files to `vc00.wav` through `vc21.wav` in the frozen order used by presets and automation.

Sample rate (48 kHz), bit depth (24), channel count, level, equalization, polarity and timing are otherwise unchanged. `prepare.py` creates these files from the private source folder and verifies the selected source PCM by hash.

Full legal text: <https://creativecommons.org/licenses/by/4.0/legalcode>
