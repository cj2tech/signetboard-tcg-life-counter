Up to eight boards can play one game together. They talk to each other directly, so no
Wi-Fi network is needed. A change on one board shows on all of them.

![The Sync tab, the lobby, joining a game, and waiting for the host](images/link-boards.png)

> Boards need versions that can link. See [Compatible versions](#compatible-versions).

## Start a linked game

1. On **one** board, tap **Sync Play** on the title page or open **Settings > Sync**, and
   choose **Host new game**. Pick the game mode, the number of players, the starting life and
   which players sit at it. The board then shows a two-digit table code.
2. On **each other** board, do the same but choose **Join a game**. Tap that code and pick
   its players.
3. On the host, press **Start game**. Every board starts the game and picks who goes first.

To link boards in the middle of a game, choose **Host this game** instead. It keeps the scores.

### Which players a board shows

| Choice | What it does |
|---|---|
| Share players out | Splits the players evenly between the boards |
| Focus mode | One player, with the others' life totals above |
| No players | Shows the whole table, like a center screen |
| Pick players | This board shows the ones you tap, up to four. **Next** asks how they sit, or Focus or Solo for one player |

You can change this later in **Settings > Sync**.

### Names

Set **Your name** in [**Tools > Players**](Tools#players) to show it on every linked board, for the first
player on yours. **Device name** is what others see when they look for your game.

## During the game

- **Who goes first?** plays on every board at once, whichever board starts it.
- [Planechase](Playing-a-Game#planechase) has one plane for the whole table. Any board can roll or
  planeswalk.
- [Bounty](Playing-a-Game#bounty) has one bounty for the whole table. Any board can claim it.
- In [Kingdoms](Playing-a-Game#kingdoms) with secret roles, each board only shows the roles of its own
  players. The game starts once everyone has looked, or when someone taps **Start now**.
- [Archenemy](Playing-a-Game#archenemy) has one scheme deck for the whole table. Any board can set
  or abandon a scheme.
- Undo takes back a change made on **your** board, not someone else's.
- A board that restarts links to its table by itself. Tap **Resume** to go back to the game.
- To play again with the same boards, tap **New game** in **Settings > Sync** on the host. It
  plays the game mode picked in **Settings > Game**.
- **End game** in **Settings > Game** ends the game on every board when the host taps it. On
  another board, only that board leaves.
- To stop, open **Settings > Sync** and choose **Leave table** or **Stop hosting**.

## Wi-Fi and sync status

The outline around the menu button shows both: the **left half is Wi-Fi**, the **right half is
sync**. With only one of them on, the whole outline shows that one.

Under **Wireless indicators** in **Settings > Device** you can pick what it shows:

- **Auto** (default): as above.
- **Wi-Fi + Sync**: always a half each.
- **Wi-Fi** or **Sync**: the whole outline shows only that one.
- **Off**: no outline.

| Color | Wi-Fi | Sync |
|---|---|---|
| Green | Connected | Hosting, or connected to the table |
| White, moving | Connecting | Joining a table |
| Orange | Lost, looking for the network | Host lost, reconnecting |
| Red | Wrong password | Host disconnected or left |
| Gray | Paused, see [With Wi-Fi](#with-wi-fi) | |
| No outline | Off, or no network saved | Off, or not linked |

A banner at the top says what changed for about 4 seconds, with a sound when something connects
or is lost.

When another board drops out, its players turn gray and their name says why:

- **Reconnecting...**: nothing heard for a few seconds. It may come back by itself.
- **Disconnected**: gone for 10 seconds. The board is off or too far away.
- **Left**: someone tapped **Leave table**.

They get their color back when the board links again. Small tiles use shorter words, such as
**Lost** and **Offline**.

The banner, the sounds and the gray players each have a switch in the same place, all on by default.

## If the host is gone

The other boards show **Host lost** and keep trying. If the host is off for good, open
**Settings > Sync** on another board and choose **Host it here**. It keeps the scores, and
the other boards find it by themselves.

## With Wi-Fi

A board has one radio for both. The table uses the channel of the host's Wi-Fi, so a joined
board can only stay on Wi-Fi if it uses the same network. Otherwise its Wi-Fi pauses and
comes back when it leaves the table. The game is not affected.

## Compatible versions

Boards can only link with a version from the same row. **Settings > Update** shows the version.

| Versions | Link with |
|---|---|
| 01.37.11 and newer | Each other. Later versions should stay compatible |
| 01.27.01 to 01.36.00 | Each other, but not with 01.37.11 or newer |

If a board tries to join and the versions can't link, both boards say so. The older one offers
**Get from another board**, **Update from GitHub** and **Wi-Fi settings**. The newer one offers
**Send update**, which shares its version like [**Share with another board**](Updating#from-another-board).
Versions that can link don't show anything.

Boards before 01.39.02 can't show this message. They stay on "Joining...", and only the newer
board tells you.

01.37.11 added the game modes, which changed how boards share a game. The same version on every
board is still best, so that all of them have the same features. See [[Updating]].
