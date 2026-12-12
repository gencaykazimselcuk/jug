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

A webcam pointed at the jug can read the water level itself, so pours and refills no longer need logging. It needs a light behind the tank: the surface only shows when the plastic is lit through. Jug watches the whole time its window is open, a picture every second, and takes a level once three in a row agree. A level lower than the estimate is counted as poured water, a higher one as a refill, and a reading within 100 ml of the estimate changes nothing. A reading 1.5 L or more from the estimate is more often a moved jug than water, so it waits: press `S` or the Sync button to take what the camera sees as the level. The webcam serves one program at a time, so close Jug to use the camera for something else.

Press `A` to aim it: Jug shows what the camera sees, and you drag a box over the tank, its top at the full mark and its bottom at the tank's floor, clear of the handle. Do it again whenever the jug or the camera has moved. The box is kept in `~/.config/jug/camera.json`, and from a terminal `jug read` reads the camera once and `jug watch` keeps printing the level as it settles.

The full mark trains itself. Press `R` when the tank is full, and the next reading moves the mark to where the surface is, so the scale keeps up with small shifts of the jug.

When no line is in view (no light behind the tank, the jug away, the line behind the handle) the levels stay estimates.

## Shortcuts

| Key | Action |
| --- | --- |
| Space | Pour a glass (430 ml) |
| B | Pour a bottle (500 ml) |
| R | Tank refilled |
| C | Battery fully charged |
| F | New filter fitted |
| A | Aim the camera at the tank |
| S | Sync the water with what the camera sees |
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
