# 6767 — Macro Assist (Geometry Dash 2.2091)

A [Geode](https://geode-sdk.org) mod for Geometry Dash 2.2091. Load a macro (a list of
your clicks for a level) and your own jump clicks are realigned to the macro's timing.

## How it works

- **Pause menu → `Macro` button** opens a popup with *Load* (pick a macro file) and *Clear*.
- **Early clicks** (within the click window before a macro click) are held and delivered
  exactly on the macro's time, so they're snapped to the macro's timing.
- **Late clicks** (within the window after a macro click):
  - With **Auto-fire** on, the macro already pressed on time, so the late click is absorbed
    and can't cause a second jump.
  - With **Auto-fire** off, the click goes through late. A moment that has already passed
    can't be replayed, so late clicks can't be moved back in time.
- **Stray clicks** outside every window are swallowed, so they can't cause unplanned jumps.
  Stray releases still go through, so a held button can't get stuck.

> **Note:** with Auto-fire on, the macro presses by itself, so your clicks no longer matter.
> That's the only way a late or missed click can still land on the macro's timing. Use
> Auto-fire off if you want your clicks to be required.

Settings (Geode mod settings):

| Setting | Default | What it does |
| --- | --- | --- |
| Enable assist | on | Turn the realignment on or off. |
| Click window (ms) | 120 | How far off a click can be and still match a macro click. |
| Auto-fire missed clicks | on | Macro presses on its own timing, so late or missed clicks still land. |
| Record clicks | off | Saves your clicks to `macros/<level>-<time>.txt` in the mod's save folder when you complete a level. |

## Macro file format

Plain text, one event per line. Time is in seconds on the level clock (the level starts at 0).

```
# comments start with '#'
1.2345 down
1.3012 up
```

Accepted actions: `down`/`press`/`on`/`1`/`d` and `up`/`release`/`off`/`0`/`u`.
Commas also work (`1.2345,down`). Recorded macros use the same format.

## Build

The mod is built in GitHub Actions (`.github/workflows/build.yml`) for Windows, macOS and iOS
with the Geode SDK (6.1.0). Android isn't supported yet: the 2.2091 bindings have no hook
addresses for the input and update functions on Android.

To build locally with the Geode CLI:

```bash
geode sdk install
geode sdk install-binaries
geode build
```

## Tests

The timing logic and the file parser have no Geode dependency, so they can be tested anywhere:

```bash
g++ -std=c++17 -Wall -Wextra -Werror -Isrc tests/test_assist.cpp src/Assist.cpp src/MacroFile.cpp -o test_assist
./test_assist
```

## Limits

- It changes gameplay input. Don't use it on online levels or to set leaderboard or
  verified records. It's meant for your own practice and offline play.
- The macro has to match the level. Macros are not checked against the level, so a
  macro from another level will just play out at the wrong times.
- Timing is accurate to the game's frame timing (about one frame).
