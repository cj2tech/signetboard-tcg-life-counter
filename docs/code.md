# How the code is organized

PlatformIO, Arduino core 3.2 and LVGL 8.3. The PlatformIO environment is
`esp32s3`; see the [README](../README.md#build-and-upload) for the build commands.

```
platformio.ini        board, flash and PSRAM settings
include/lv_conf.h     LVGL settings
lib/board_bsp/        display, touch and audio drivers (adapted)
src/main.cpp          start-up
src/hal/              screen, sound, battery, power button, sleep and pins
src/game/game.*       game rules, history and undo (no Arduino code)
src/game/session.*    the running game and settings
src/game/             also the cards and rules of planes, schemes, bounties, dungeons and Kingdoms
src/game/people.*     saved players, who sits where and their stats
src/game/storage*     saving to flash
src/net/link*         linking boards over ESP-NOW
src/net/wlan*         Wi-Fi
src/net/update*       updates from GitHub or another board
src/ui/               screens, menus, themes and tools
src/ui/fonts/         generated fonts, icons and pictures
src/version.h         the version, credit and repository address
tools/make_update.py  makes the file boards read to find an update
tools/make_installer.py  puts a release into the web installer (`web/`, published by `.github/workflows/web.yml`)
```

## Good to know

- Every change goes through `Game::apply(Change)`, a small fixed-size record.
  Undo, history and linked boards all build on it.
- On linked boards the host keeps the real game. The others apply their own taps
  right away, then follow the host.
- ESP-NOW and Wi-Fi share one radio, so a table uses the channel of the host's
  Wi-Fi network.
- LVGL runs in its own task. From `loop()` or another task, wrap LVGL calls in
  `screen_lock()` and `screen_unlock()`. LVGL timers and event callbacks are
  already locked.
- Touch and the audio chip share one I2C bus; whichever starts first creates it.
  `setup()` draws the first page before starting them, so it shows sooner.
- Turned tiles are drawn once to an image and then rotated (`rot_view.cpp`),
  because LVGL's own rotation is too slow here.
- Use `touch_guard()` and `touch_slider()` on new controls so scrolling does not
  press them.
- Light sleep (`power.cpp`) stops LVGL's clock first. Do not draw while the panel is asleep:
  it sends no frame signal, and drawing waits for one.
- A saved player with their own board is known by that board's id, not by the name. The result of
  a linked game is its own packet (`P_RESULT`), which older versions ignore.
- Linked boards tell each other their version (`P_VERSION` in `link.cpp`, since 01.39.02). They can link
  if `Game::VERSION`, the number of packets in a copy of the game (`COPY_PARTS`) and the link's own
  `VERSION` are the same. Raise `Game::VERSION` when a change breaks linking in another way, and
  never change what is in `P_VERSION`. Also update `SILENT` in `link_screen.cpp` and the wiki's list then.
- The game is saved about 1.5 seconds after the last change.
- An update goes to the other half of the flash. The board starts it only if its
  checksum is right, and goes back to the old version if the new one crashes in its
  first seconds (`update_hw.cpp`). A download from GitHub that loses its connection continues
  with an HTTP Range request. The error numbers (`UpdErr` in `update.h`) are in the wiki, so
  don't change them.
- The board looks for a new version by itself (`update_news_tick()` in `update.cpp`), only while it is already
  on Wi-Fi. It must never switch Wi-Fi on: that is the user's choice.

## Publishing an update

1. Raise `APP_VERSION` in `src/version.h` and list the changes in `whats-new.txt`,
   one per line, starting with `Added:`, `Changed:`, `Removed:` or `Fixed:`. The
   releases page groups them by that word. A line can end with a page of the wiki,
   like `[[Tools]]` or `[[Updating#Error codes]]`: the releases page links to it, and
   boards don't show it. The page has to be in `docs/Wiki`, or the build stops, so
   upload the wiki too.
2. Push to `main`. GitHub sees the new version number, builds the firmware and
   publishes the release (`.github/workflows/release.yml`). To start it by hand:
   Actions > Release > Run workflow.

Boards read the latest release of the repository in `src/version.h`. It must be
public, and copies of this project should put their own address there.
