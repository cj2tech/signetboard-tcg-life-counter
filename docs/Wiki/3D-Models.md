Parts you can print for your SignetBoard.

| Model | What it is | Get it |
|---|---|---|
| [Slim dev case](#slim-dev-case) | A slim case for the bare board | [MakerWorld](https://makerworld.com/en/models/3929518-slim-case-for-3-5-esp32-s3-lcdwiki-hosyond) or [GitHub](https://github.com/cj2tech/signetboard-tcg-life-counter/tree/main/3d%20models/Dev%20Case) |

## Slim dev case

It protects the back of the board and keeps every port and button within reach. With the
board inside, it is 12.4 mm thick.

![The dev case, assembled and in parts](images/dev-case.png)

**You need**

- `dev-tray.stl`, `cover-top.stl` and `cover-bottom.stl`
- Four M2 x 8 mm socket head screws

**Print it**

Print the tray flat on its back and the covers with their smooth face down, without
supports. The files already load that way.

**Put it together**

1. Drop the board into the tray.
2. Press the two covers in above and below the screen.
3. Put in the four screws slowly and stop when they are snug. They cut their own thread in
   the plastic, so don't overtighten them.

**RESET** and **BOOT** are labeled tabs on the back. Each one presses the button under it.

There is no room inside for a battery or speaker, but both can be plugged in from outside.

To change the case, open the STEP files in a CAD program, or edit the sizes at the top of
`dev_tray.py` and `covers.py`.
