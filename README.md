# Jug

![Jug showing water, battery and filter levels](share/screenshot.png)

Water, battery and filter levels of a Waterdrop ED01W filter jug, on your desktop.

The jug's USB-C port only charges, so nothing can be read from it. Jug works the levels out from what you log instead: every pour drains the tank, the battery and the filter, and a refill, a charge or a new filter sets its own level back to full.

| Level | Full | How it runs down |
| --- | --- | --- |
| Water | 3.5 L | each pour |
| Battery | about 105 L per charge | each pour (Waterdrop quotes about 30 days at 3 to 4 L a day) |
| Filter | 757 L or 90 days | each pour, or age, whichever comes first |

These are estimates. They drift if a pour goes unlogged; a refill, a charge or a new filter puts that level right again.

## Camera

A webcam pointed at the jug can read the water level itself, so pours and refills no longer need logging. It needs a light behind the tank: the surface only shows when the plastic is lit through. Jug looks once a minute while its window is open. A level lower than the estimate is counted as poured water, a higher one as a refill, and a reading within 200 ml of the estimate changes nothing.

It is on once `~/.config/jug/camera.json` says where the tank is in the picture:

```json
{
  "device": "/dev/video0",
  "width": 1920, "height": 1080,
  "x": 860, "w": 100,
  "yFull": 355, "yEmpty": 928,
  "ignore": [[355, 390], [585, 625]]
}
```

`x` and `w` are a strip of the tank clear of the handle's column, `yFull` and `yEmpty` the rows of a full and an empty tank, and `ignore` the rows of lines that are always there (the lid's edge, a window sill behind). The jug has to stand in the same spot for these to hold. `jug read` reads the camera once and prints what it saw.

When no line is in view (no light behind the tank, the jug away, the line behind the handle) the levels stay estimates.

## Shortcuts

| Key | Action |
| --- | --- |
| Space | Pour a glass (430 ml) |
| B | Pour a bottle (500 ml) |
| R | Tank refilled |
| C | Battery fully charged |
| F | New filter fitted |
| V | Read the camera now |
| Ctrl+Z | Undo |
| Ctrl+Shift+Z | Redo |
| ? | Show or hide the shortcuts |
| Q | Quit |

## Build

```sh
bin/build
bin/test
cmake --install build --prefix ~/.local
```

The levels are kept in `~/.local/share/jug/state.json`.
