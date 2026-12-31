# Dreamer Cab impulse responses

The 28 `.wav` files in this folder are the Dreamer Cab impulse-response set.

They are licensed under the **Creative Commons Attribution 4.0 International License** (CC BY 4.0):
<https://creativecommons.org/licenses/by/4.0/>. As that license says, they come without warranties.

The rights holder gave Timbrex written permission to include, distribute, adapt and publish these files under CC BY 4.0, and expressly waived attribution and links.

The rest of Timbrex has its own license (AGPL-3.0, in the `LICENSE` file at the root). It does not apply to these files and does not limit what CC BY 4.0 allows you to do with them.

## Adaptations for Timbrex

- Created through the maintainer's hardware.
- Selected as a consistent set of seven microphones in four close positions: Cap, Cap Edge, Cone and Cone Edge.
- Trimmed from 500 ms to 85 ms, with a fade-out.
- Level-matched by perceived loudness, so that changing the microphone does not change the volume.
- Renamed, and embedded metadata replaced.

Sample rate (48 kHz), bit depth (24), polarity and timing are unchanged. `prepare.py` makes these files from the private source folder and verifies their combined PCM hash.

## Not known

The power amp used during the original measurement is not confirmed.
