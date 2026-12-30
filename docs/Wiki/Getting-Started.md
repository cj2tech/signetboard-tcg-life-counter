## What you need

| Part | Details |
|---|---|
| Board | 3.5" ESP32-S3 touch module with 16 MB flash and 8 MB PSRAM: [buy on Amazon](https://link.amazon/B043h3rm9), [specs and pinout](https://www.lcdwiki.com/3.5inch_ESP32-S3_Display) |
| Cable | USB-C, able to carry data |
| Battery (optional) | 3.7 V Li-Po, for example 4000 mAh from [MakerHawk](https://link.amazon/B03Y4XyPb) or [MakerNova](https://link.amazon/B0alv6lrw) |
| Speaker (optional) | Plugs into the board's speaker connector |
| Power button (optional) | [6x6 mm momentary push button](https://link.amazon/B0awVHkUT) and a 4-pin 1.25 mm plug with wires. See [Power button](#power-button-optional) |

> **Check the battery plug first.** The plug has to fit, and + and - have to match the
> board. Batteries with the same plug can be wired the other way around, which can damage
> the board.

## Install from the browser

The quickest way, with nothing to download:

1. Connect the board to a computer by USB-C.
2. Open the **[web installer](https://cj2tech.github.io/signetboard-tcg-life-counter/)** in Chrome, Edge or Firefox (151 or newer).
3. Press **Connect** and pick the board, then choose **Install SignetBoard**.

Leave **Erase device** unticked to keep the games and settings on the board. After this, the
board can [update itself](Updating). Go on with [First start](#first-start), or build the
firmware yourself with the steps below.

## Requirements

You need this only to build the firmware yourself.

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

This builds the firmware and puts it on the board. The first time, it downloads about 1 GB
of tools, so it takes a while. Later builds are much faster.

Download the code first: on the
[main page](https://github.com/cj2tech/signetboard-tcg-life-counter), choose
**Code > Download ZIP** and unpack it. Then connect the board to the computer by USB-C.

### In VS Code

1. Choose **File > Open Folder** and pick the project folder, the one with `platformio.ini`
   in it.
2. Click **Upload** (the arrow) in the PlatformIO toolbar at the bottom.

### With a command

In VS Code, choose **Terminal > New Terminal**. In any other terminal, first go to the
project folder.

Windows and Linux (with PlatformIO IDE set up):

```sh
pio run -e esp32s3 -t upload
```

| Part | What it means |
|---|---|
| `pio run` | Build the project |
| `-e esp32s3` | Use the settings for this board, from `platformio.ini` |
| `-t upload` | Then put it on the board. Without this part it only builds, and needs no board |

If `pio` is not recognized, use its full path.

Windows (PowerShell):

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -e esp32s3 -t upload
```

Linux:

```sh
~/.platformio/penv/bin/pio run -e esp32s3 -t upload
```

### When it is done

Keep the board connected until it says **SUCCESS**. The board then restarts and opens the
life counter.

If the board is not found, hold **BOOT**, tap **RESET**, release **BOOT**, and upload again.
PlatformIO finds the right port by itself. If it picks the wrong one, unplug other USB
devices such as a second board. More fixes are in [[Troubleshooting]].

## First start

The board opens the title page. Tap **New Game**, then choose the game mode, the number of
players, the starting life, what to show and who sits where. The board then picks who goes first.

**Quick Play** asks less: **Standard** is a best of 3 for two players with 20 life, and
**Commander** is a game for four with 40 life.

## Power button (optional)

A button [locks the screen and puts the board to sleep](Settings#lock-and-sleep). Everything
else works without one. Use a momentary button, one that springs back.

Turn the board off and unplug USB and the battery. Then connect the button to the
**expansion IO** socket:

| Pin | Signal | Connect to |
|---|---|---|
| 1 | 3.3 V | Nothing |
| 2 | GND | One leg of the button |
| 3 | IO46 | The other leg |
| 4 | IO45 | Nothing |

> **Check the socket and the pin numbers first.** Other sockets on the board look the same,
> and wire colors differ between plugs. A wrong connection can damage the board or keep it
> from starting.

To test it, choose a time under **Settings > Device > Auto lock after**. Press the button
when the board asks for it, and the check turns green.

Next: [[Playing a Game]].
