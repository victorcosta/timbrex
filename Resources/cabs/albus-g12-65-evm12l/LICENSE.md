# Albus Cab impulse responses

The four Albus Cab impulse responses, `ac00.wav` to `ac03.wav`, are embedded in the Timbrex app and plugins. Their source files are in
<https://github.com/victorcosta/timbrex/tree/main/Resources/cabs/albus-g12-65-evm12l>. They are adapted from **TL806 and "Basement" 1960B Guitar Cab Impulse Responses** by **Zach Weeks** (Epicurean Shoppe), captured at God City Studio in Salem, MA, in May 2022:
<https://zachweeks.gumroad.com/l/tl806cabir>.

The original work and these adapted files are licensed under the **Creative Commons Attribution-ShareAlike 4.0 International License** (CC BY-SA 4.0):
<https://creativecommons.org/licenses/by-sa/4.0/>. They are provided as-is, without warranties. The author does not endorse Timbrex.

If you share these files, changed or not, keep this credit and the same license.

The rest of Timbrex has its own license (AGPL-3.0, in the `LICENSE` file at the repository root). It does not replace or restrict the CC BY-SA 4.0 license for these files.

| File | Speaker and cabinet | Microphone |
|---|---|---|
| `ac00.wav` | Rola Celestion G12-65, 1982 Marshall 1960B 4x12 | Sennheiser e906 |
| `ac01.wav` | Electro-Voice EVM12L, 1980s ported 1x12 | Shure SM57, modified |
| `ac02.wav` | same | AEA N22 ribbon |
| `ac03.wav` | same | both, summed by the author |

## Adaptations for Timbrex

- Resampled from 96 kHz to 48 kHz.
- Applied the high cut that the author recommends for each file (10 kHz for `ac00` and `ac01`, 8 kHz for `ac02` and `ac03`), at 12 dB per octave.
- Adjusted the level so that the four sound equally loud.
- Trimmed to 4,096 samples (about 85 ms), with a fade-out over the final 1,024 samples.
- Renamed the files in the frozen order used by presets and automation.

`prepare.py` creates these files from the original package and verifies the source audio by hash.

Full legal text: <https://creativecommons.org/licenses/by-sa/4.0/legalcode>
