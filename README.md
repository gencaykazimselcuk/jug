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

## Shortcuts

| Key | Action |
| --- | --- |
| Space | Pour a glass (250 ml) |
| B | Pour a bottle (500 ml) |
| R | Tank refilled |
| C | Battery fully charged |
| F | New filter fitted |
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
