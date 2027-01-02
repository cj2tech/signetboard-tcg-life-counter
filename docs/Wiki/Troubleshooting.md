## Installing

**PlatformIO does not find the board**

1. Try another USB-C cable. Some only charge.
2. Hold **BOOT**, tap **RESET**, release **BOOT**, and upload again.

**The web installer does not work**

- It needs Chrome, Edge or Firefox (151 or newer) on a computer.
- If the board is not in the list, use the steps above, then press **Connect** again.
- If it can't open the port, close VS Code and other programs that use the board.

**The computer does not recognize `pio`**

Use the **Upload** button in VS Code, or the full path. Run it in the project folder:

Windows (PowerShell):

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -e esp32s3 -t upload
```

Linux:

```sh
~/.platformio/penv/bin/pio run -e esp32s3 -t upload
```

**It doesn't work on a different board**

The firmware is made for the board in [[Getting Started]]. Others need changes to the code.

## Playing

**A tap did the wrong thing.** Tap the orange undo button, or open **Tools > History**.

**A player shows a skull.** They are out: 0 life, 10 poison (15 or 20 for a team), or 21 commander
damage from one opponent. Undo or **+** brings them back.

**There is no commander damage.** Choose the **Commander** game mode and start a new game.

**There is no sound.** The board needs a speaker. Then check **Button sounds** and the
volume in **Settings > Device**.

## Linking

**The other board does not find the game.** Check that Sync is on for both boards, that the
host shows its table code, and that their versions
[can link](Linking-Boards#compatible-versions). Then move them closer.

**It stays on "Joining...".** The versions may not be able to link. Update the older board, see
[Compatible versions](Linking-Boards#compatible-versions).

**It says "Not compatible" or "Old firmware version".** The two boards have versions that can't
link. Update the older one with the buttons in the message, or in **Settings > Update**.

**It says "Host lost".** Turn the host back on, or choose **Host it here** in
the pop-up or in **Settings > Sync** on another board.

## Wi-Fi

**My network is not listed.** The board only sees 2.4 GHz networks. For a hidden one, tap
**Other network**.

**Wi-Fi says "Paused".** The board is at a table that uses another channel. Join the same
network as the host, or leave the table. See [[Linking Boards]].

### Wi-Fi error codes

If the board can't connect, **Settings > Wi-Fi** shows the reason and a code.

| Code | What it means | What to do |
|---|---|---|
| W1 | Wrong password | Type it again. Capital and small letters count |
| W2 | Network not found | Move closer. The router must be on and use 2.4 GHz |
| W3 | The router doesn't answer, and the signal is weak | Move closer, or restart the router |
| W4 | The router refused | It may have too many devices or block new ones. Restart it |
| W5 | The router gave no IP address | Restart the router |
| W6 | Security type not supported | Set the router to WPA2 or WPA3 |
| W7 | Not on this table's channel | Join the host's network, or leave the table |
| W8 | The radio didn't start | Switch Wi-Fi off and on, or restart the board |
| W9 | Something else | Try again in a moment |
| W10 | The signal is strong, but the router can't hear the board | Restart both, and install the newest firmware |

A number after the code, such as "reason 2", is the Wi-Fi chip's own code. Add it if you report a problem.

## Updating

**It asks to charge the battery first.** Charge to 30%, or connect the board to a computer.

**GitHub could not be reached.** The board is on Wi-Fi, but the network has no working
internet connection.

**The update failed.** The board keeps the version it had. The screen shows a code, such as
U1: see [Error codes](Updating#error-codes).

## Still stuck?

[Open an issue](https://github.com/cj2tech/signetboard-tcg-life-counter/issues) with the version
from **Settings > Update** and what you did before it went wrong.
