**Settings > Update** shows the version on the board. A board can get a new version from
GitHub or from another board.

![The Update tab](images/update.png)

Installing needs 30% battery, or USB power from a computer. The game and settings are kept.
If an update fails or the new version crashes at the start, the board keeps the version it
had.

## Update notifications

While the board is on [Wi-Fi](Settings), it looks for a new version on GitHub: soon after it
connects, then once a day. It never turns Wi-Fi on by itself. When there is a new version:

- A message on the title page shows what's new. **Update** opens the update page, and nothing
  is installed until you press **Update now** there. **Later** closes the message.
- A banner stays at the top of the title page until you update, also after a restart or a factory
  reset, and with Wi-Fi off. It always names the newest version the board has found. Tap it to
  open the update page.
- The **Update** tab shows a bell.

**Skip this version** hides the message and the banner until the next version is out. Nothing
shows during a game, and the board doesn't look while it is in a [linked](Linking-Boards) game.
**Disable this pop-up** turns the message off for all versions; the banner and the bell stay.

**Settings > Update** has a switch for each: **Update notifications** is the banner and the bell,
**Update pop-up** is the message. With both off, the board doesn't look by itself.

## From GitHub

1. Connect the board to [Wi-Fi](Settings).
2. Open **Settings > Update** and choose **Update from GitHub**.
3. Read what's new and press **Update now**. The board restarts by itself.

If the board is up to date, you can install the same version again.

If the connection drops, the board waits up to a minute for Wi-Fi and continues where it
stopped. If that doesn't work, it shows an error with **Continue** and **Start over**. What
has already arrived is kept until you cancel, start over or restart the board.

If the board is [linked](Linking-Boards), it leaves the table during the update and comes back
when it is done.

## From another board

This needs no Wi-Fi network.

1. On the board **with** the version you want, open **Settings > Update** and choose
   **Share with another board**. It shows a 4 digit code.
2. On the **other** board, choose **Get from another board**, tap the first board and type
   the code.
3. Keep both boards on and close together until the second one restarts.

If the boards are [linked](Linking-Boards), they leave the table meanwhile and come back
when it is done.

> Update every board that you link. Some versions can't link with each other: see
> [Compatible versions](Linking-Boards#compatible-versions).

## Error codes

A failed update shows a code at the bottom of the screen. The board keeps the version it had.

| Code | What it means | What to do |
|---|---|---|
| U1 | Wi-Fi was lost | Move closer to the router, then **Continue** |
| U2 | Wi-Fi is on, but the connection to GitHub stopped | **Continue** |
| U3 | The network has no internet | Check the router, or use another network |
| U4 | The network needs a sign-in or blocks GitHub | Use another network, such as a phone hotspot |
| U5 | GitHub had a problem | Try again in a few minutes |
| U6 | The version is not on GitHub | **Check again** |
| U7 | The file doesn't match the version listed | **Check again** |
| U8 | The file arrived damaged | **Start over** |
| U9 | The board couldn't write to its storage | Try again, or install over USB |
| U10 | Not enough memory | Restart the board and try again |
| U11 | The new version didn't start properly, so the old one was put back | Install over USB |
| U12 | Couldn't connect to the other board | Move the boards closer and share again |
| U13 | The other board was lost during the update | Move the boards closer and share again |

## Over USB

You can always install from a computer, with the [web installer](https://cj2tech.github.io/signetboard-tcg-life-counter/) or as in
[[Getting Started]].

## What changed

The [releases page](https://github.com/cj2tech/signetboard-tcg-life-counter/releases) lists the
changes in every version.
