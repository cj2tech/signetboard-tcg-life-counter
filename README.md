<p align="center">
  <a href="#features">Features</a> •
  <a href="#hardware">Hardware</a> •
  <a href="#install-from-the-browser">Install</a> •
  <a href="#requirements">Requirements</a> •
  <a href="#build-and-upload">Build and Upload</a> •
  <a href="#running-the-simulator">Simulator</a> •
  <a href="#3d-models">3D Models</a> •
  <a href="#inspiration--acknowledgements">Inspiration</a> •
  <a href="#license-and-credit">License</a> •
  <a href="https://github.com/cj2tech/signetboard-tcg-life-counter/wiki"><b>Wiki</b></a>
</p>

<h1 align="center"><img src="docs/images/logo.svg" alt="SignetBoard" width="560"></h1>

SignetBoard is a tabletop life counter for Magic: The Gathering that runs on a 3.5"
ESP32-S3 touchscreen. It seats one to eight players around a single board, or links up
to eight boards into one game.

![Four players on one board](docs/images/device.png)

> This is a working prototype and still changing.

## Features

- **1 to 8 players**, with every tile turned to face its player
- **Commander damage, poison, monarch, initiative** and ten more counters. Tap a counter on a tile to change it right there
- **Six views**, from one player to the whole table. The one-player views also work with the board turned sideways
- **Quick Play** starts a Standard best of 3 or a Commander game from the title page
- **Game modes:** Standard with Best of 3 matches, Commander, Two-Headed Giant with teams of two or three that share a life total, and Kingdoms with secret or public roles
- **Planechase** with the text of 151 plane cards, a deck shuffled for every game and the planar die
- **Bounty** with the 12 bounty cards, a reward that grows each turn and who claimed them
- **Archenemy**, one player against the rest or a Supervillain Rumble, with the text of 102 schemes and a list of the ongoing ones
- **Custom** games that mix the options of every mode
- **Dungeons** with a map of each room
- **Saved players with stats:** wins, losses and draws, and how you do against each of them, with no SD card
- **Undo and full history** for every change
- **Turn tracker** with a timer and an optional time alert
- **Tools:** 3D dice and coins, planar die, calculator, floating mana, and "who goes first?"
- **Linked boards** over ESP-NOW, with no Wi-Fi network needed ([compatible versions](https://github.com/cj2tech/signetboard-tcg-life-counter/wiki/Linking-Boards#compatible-versions))
- **25 themes**, each with its own colors, numbers and sounds, including six for US holidays
- **Updates** from GitHub over Wi-Fi, or straight from another board
- **Battery level** with low-battery warnings
- **Auto dim, auto lock and sleep** to save the battery, with an optional power button
- Games, players and settings are saved and survive a restart

![Dice, floating mana, calculator, dungeons, history, saved players, counters and linked boards](docs/images/features.png)

![The eight game modes](docs/images/game-modes.png)

![All 25 themes](docs/images/themes.png)

![Linking boards, one game on every board, and updating from GitHub or another board](docs/images/linking-and-updates.png)

The [wiki](https://github.com/cj2tech/signetboard-tcg-life-counter/wiki) explains how to set it up
and use it, with pictures. [How to use it](docs/how-to-use.md) is a short version, and the
[releases page](https://github.com/cj2tech/signetboard-tcg-life-counter/releases) lists what changed.

## Hardware

| Part | Details |
|---|---|
| Board | 3.5" ESP32-S3 touch module: [buy on Amazon](https://link.amazon/B043h3rm9), [specs and pinout](https://www.lcdwiki.com/3.5inch_ESP32-S3_Display) |
| Chip | ESP32-S3, 16 MB flash, 8 MB PSRAM |
| Screen | 320x480 IPS with touch (ST77922) |
| Sound (optional) | Speaker on the board's connector |
| Power | USB-C, or a 3.7 V Li-Po battery on the board's connector |
| Battery (optional) | 4000 mAh: [MakerHawk](https://link.amazon/B03Y4XyPb) or [MakerNova](https://link.amazon/B0alv6lrw) |
| Power button (optional) | Locks the screen and puts the board to sleep, so a charge can last weeks between games instead of about 20 hours. [6x6 mm momentary push button](https://link.amazon/B0awVHkUT) on the expansion socket ([wiring](https://github.com/cj2tech/signetboard-tcg-life-counter/wiki/Getting-Started#power-button-optional)) |

Before plugging in a battery, check that the plug fits and that + and - match the
board. Batteries with the same plug can be wired the other way around, which can
damage the board.

Other boards need changes to `lib/board_bsp/` and `src/hal/`.

## Install from the browser

The quickest way, with nothing to download:

1. Connect the board to a computer by USB-C.
2. Open the **[web installer](https://cj2tech.github.io/signetboard-tcg-life-counter/)** in Chrome, Edge or Firefox (151 or newer).
3. Press **Connect** and pick the board, then choose **Install SignetBoard**.

Leave **Erase device** unticked to keep the games and settings on the board. After this, the
board can [update itself](https://github.com/cj2tech/signetboard-tcg-life-counter/wiki/Updating). Go on with
[First start](https://github.com/cj2tech/signetboard-tcg-life-counter/wiki/Getting-Started#first-start), or build the
firmware yourself with the steps below.

## Requirements

**Windows**

- [VS Code](https://code.visualstudio.com/) with
  [PlatformIO IDE](https://platformio.org/install/ide?install=vscode) installed

**Linux**

- git
- Python 3 (3.9 or newer)
- python3-pip
- python3-venv
- [VS Code](https://code.visualstudio.com/) with
  [PlatformIO IDE](https://platformio.org/install/ide?install=vscode) installed

On Debian or Ubuntu, this installs everything except VS Code:

```sh
sudo apt install git python3 python3-pip python3-venv
```

To use `pio` in the Linux terminal after installing PlatformIO IDE, see
[Install shell commands](https://docs.piolabs.com/core/install/shell-commands).

## Build and Upload

Download or clone this repository and connect the board by USB-C.

**In VS Code:** open the project folder and click **Upload** in the PlatformIO toolbar.

**With a command:** run this in the project folder.

Windows and Linux (with PlatformIO IDE set up):

```sh
pio run -e esp32s3 -t upload
```

If `pio` is not recognized, use its full path.

Windows (PowerShell):

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -e esp32s3 -t upload
```

Linux:

```sh
~/.platformio/penv/bin/pio run -e esp32s3 -t upload
```

This builds the firmware and puts it on the board. The first time, it downloads about
1 GB of tools.

If the board is not found, hold **BOOT**, tap **RESET**, release **BOOT**, and upload
again. Boards that link together should all run the same version. The wiki lists
which [versions can link](https://github.com/cj2tech/signetboard-tcg-life-counter/wiki/Linking-Boards#compatible-versions).

To work on the code, start with [How the code is organized](docs/code.md).

## Running the simulator

No board yet? The simulator runs the same code in a window on Windows or Linux,
with the mouse as touch. It needs neither a board nor a PlatformIO build, only
Python, which PlatformIO already includes on Windows. Run it in the project folder:

Windows (PowerShell):

```powershell
.\tools\simulator\start-simulator.bat
```

Linux:

```sh
sh tools/simulator/start-simulator.sh
```

On Windows you can also double-click `start-simulator.bat` in `tools/simulator`.

The first start downloads about 110 MB and takes a few minutes.

| Key | What it does |
|---|---|
| P | Press power button. See the [wiki](https://github.com/cj2tech/signetboard-tcg-life-counter/wiki/Settings#lock-and-sleep) for details |
| F5 | Rebuild and restart |
| F6 | Next battery level |
| F12 | Save a picture of the screen |

See the [simulator's own page](tools/simulator/README.md) for options, such as
opening several boards that can link.

## 3D Models

### Slim dev case

A slim case for the bare board, with every port and button within reach. The files are in
[`3d models/Dev Case`](3d%20models/Dev%20Case), and you can also get it from
[MakerWorld](https://makerworld.com/en/models/3929518-slim-case-for-3-5-esp32-s3-lcdwiki-hosyond).

- Print `dev-tray.stl`, `cover-top.stl` and `cover-bottom.stl` as they load, without supports.
- You also need four M2 x 8 socket head screws. They thread straight into the plastic.

It has no room for a battery or speaker inside.

## Inspiration & Acknowledgements

I won't pretend there aren't other life counter projects out there. There are tons of them, and I've tried quite a few. While SignetBoard was developed from the ground up, with no code copied from or directly referenced from other projects, I won't pretend the broader community hasn't influenced my interest in this space.

There are a lot of cool ideas and features out there, but I haven't found one project that brings everything together in quite the way I envisioned. So, I decided to build what I would consider my ideal device.

With that being said, I still want to give a shout-out to some other awesome projects built around the same general concept. These are projects I've come across, followed, or simply thought were worth highlighting.

### Projects Worth Checking Out

1. **[Mault](https://github.com/maultxyz/mault)** — 🟢 Open Source

   Honestly, this is the project that introduced me to the ESP32 and got me excited about its potential. It's a big part of what got me interested in building something like this in the first place. There's some really cool stuff happening over there.

2. **[CYD MTG Table Companion](https://github.com/jknpj/MTG-Table-Companion-ESP32-CYD)** — 🟢 Open Source

   A really cool project with a focus on token management. Definitely worth checking out.

3. **[Mr. E's Life Counter](https://www.mrexaggeration.com/projects/)** — 🔒 Closed Source (Free to Use)

   Another interesting project that's starting to find its footing. I'd love to see where this one goes.

4. **[Knobby Life Counter](https://github.com/knobby-mtg/knobby-mtg-life-counter)** — 🟢 Open Source

   Some really cool hardware and software choices here. Definitely a unique take on an MTG life counter.

5. **[Orbe](https://codeberg.org/deimian86/orbe_app)** — 🟢 Open Source

   A really impressive feature set, with functionality both on and off the device. The OBS integration is an especially cool concept.

6. **[Didget](https://didgetsthings.com/)** — 🔒 Closed Source (Commercial Product)

   Another cool take on MTG companion devices. It seems to be going for more of an all-in-one approach. I initially hesitated to include a closed-source project, but there's some genuinely cool work here. The developer has also open-sourced **[The Gathering](https://github.com/r0773nluck/the-gathering)** (🟢 Open Source), a communication protocol designed for devices in this space, which I think deserves recognition.

7. **[The Soul Dial](https://souldial.net/)** — 🔒 Closed Source (Commercial Product)

   A premium life counter device with polished hardware and software. Another great example of what's possible in this space.

---

This is a pretty niche corner of the MTG community, but it's awesome seeing how many different people are approaching the same idea. If you're working on something similar, keep at it. I'd love to see what you're building!

---

## License and credit

Copyright (C) 2026 The Blue Portal

The project's own code is licensed under the
[GNU General Public License v3.0](LICENSE), with an added term that requires
keeping the credit. If you share this project or a version based on it:

- keep it under the GPL 3.0 and provide the source code
- say that you changed it
- keep the credit to The Blue Portal and the link to
  <https://github.com/cj2tech/signetboard-tcg-life-counter>

The exact wording is in [NOTICE.md](NOTICE.md). Drivers, fonts and icons made by
others keep their own licenses, listed in
[THIRD_PARTY.md](THIRD_PARTY.md).

This is unofficial Fan Content permitted under the
[Fan Content Policy](https://company.wizards.com/en/legal/fancontentpolicy).
Not approved/endorsed by Wizards. Portions of the materials used are property of
Wizards of the Coast. ©Wizards of the Coast LLC.
