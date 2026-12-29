# SignetBoard Web Installer

This folder contains a browser-based USB firmware installer for the SignetBoard ESP32-S3.

## Enable GitHub Pages

1. Push the `web/` folder to the `main` branch.
2. Open **Settings → Pages** in the repository.
3. Under **Build and deployment**, choose **Deploy from a branch**.
4. Select branch `main` and folder `/web`, then Save.
5. After GitHub Pages publishes it, the installer will be available at:

   `https://cj2tech.github.io/signetboard-tcg-life-counter/`

## How it works

- Reads the latest stable release using the public GitHub Releases API.
- Builds an ESP Web Tools manifest in the browser from that release's asset URLs.
- Supports either a single merged/factory `.bin` at offset `0x0`, or the standard PlatformIO/ESP-IDF set:
  - `bootloader.bin` at `0x0000`
  - `partitions.bin` at `0x8000`
  - `boot_app0.bin` at `0xE000`
  - `firmware.bin` at `0x10000`
- If it cannot identify a complete image safely, it disables flashing rather than guessing.

## Browser support

Web Serial is supported in desktop Chromium browsers such as Google Chrome and Microsoft Edge. It does not work in iOS Safari or Firefox.

## Important release asset check

Before publishing, verify that the release assets use the expected names/layout above. The latest release page currently reports four assets, but the GitHub page renderer does not expose their filenames reliably. If the release uses different filenames, adjust the matching expressions in `index.html` after confirming each binary's flash offset. Do not guess offsets.

## Credits and license

This installer is an addition to the SignetBoard repository. Preserve the project's GPL-3.0 license and required credit notices when distributing modified copies.
