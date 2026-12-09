# Lucide source icons

Downloaded from the official lucide-icons/lucide repository on 2026-11-29.
The original SVG files and upstream ISC/MIT license are retained here.

- `wifi.svg`: https://github.com/lucide-icons/lucide/blob/main/icons/wifi.svg
  SHA-256: `5c4c795d014fa95d1e1038362df44a0f0f32ded9cb08c833ae72419ebadc9a91`
- `bluetooth.svg`: https://github.com/lucide-icons/lucide/blob/main/icons/bluetooth.svg
  SHA-256: `f2bf3d88cf608834dc389f01b1ee41fdb7bf3656dabef69632c60d5498f3bf29`
- `LICENSE`: https://github.com/lucide-icons/lucide/blob/main/LICENSE
  SHA-256: `b495047bd93a9b06913511076f504daba17d5bbeb3e0650f3bb53a4220329c57`

Regenerate the pinned SVGs into 16/32px packed 4-bit coverage with
`python3 tools/generate_status_icons.py`. No third-party Python packages are
needed. Runtime applies RGB565 foreground/background colors to two-row tiles;
it does not parse SVG or load an icon font. `--check` verifies reproducibility.
