# pacmenu

A menu for the desktop, for [Wayland](docs/platform.md): launch apps, open folders, lock or log out.
A large window over the screen that is easy to use the first time and does not bury you in what is installed.

![Screenshot](docs/screenshot.png)

- **Few things first:** the browser, mail, your folders and the terminal, then the other apps in about ten kinds.
- **Search by typing**, from anywhere: `internet` finds the browsers, `downloads` the folder.
- **Keyboard and pointer**, both complete. Lock and Leave are at the bottom.
- **Your language**, including right-to-left ones, and optional **speech**.
- **Private:** it keeps only a count of what you open, and sends nothing anywhere.

More in [features](docs/features.md).

## Build and run

Needs `wayland`, `wayland-protocols`, `cairo`, `freetype2`, `xkbcommon`, `fontconfig`, `harfbuzz` and `fribidi`,
and [pacommon](https://github.com/pedroac/pacommon): the submodule (`git submodule update --init`) or a clone
next to this folder (`../pacommon`).
The compositor needs `wlr-layer-shell`.

    make
    ./pacmenu

To start it from [pacbar](../pacbar), set `command = pacmenu` in `pacbar.conf`.
Settings are in [`pacmenu.conf`](pacmenu.conf), read from `/etc/pac/`, `~/.config/pac/` and the current folder;
`make install` puts them there. Build options: see [features](docs/features.md#build-options).

| Key | |
| --- | --- |
| Type | search |
| ↑ ↓ ← → , Tab | move; Enter opens; Home and End |
| Esc | clear the search, then go back, then close |
| Backspace | edit the search; on an empty one, go back |
| Ctrl+Backspace or Ctrl+U | clear the search |

No compositor: `./pacmenu --screenshot menu.png --query internet` draws it to a PNG.

## More

- [Features in detail](docs/features.md) (including [what it reads and keeps](docs/features.md#what-it-reads-and-keeps))
- [Decisions](docs/decisions.md), and [what was tested](docs/platform.md)
- [AGENTS.md](AGENTS.md) for AI agents; the rules of all the pac tools are in [../pacommon](../pacommon/PRINCIPLES.md)

## AI Assistance Disclosure

Claude wrote the code, the tests and the documentation, as the pac tools' [principles](../pacommon/PRINCIPLES.md)
describe. The human author reads, tests and owns it. Tried by the author on Arch Linux, in pacland (not released), Hyprland and sway; nothing was tested on another distribution yet. Known issue: on Hyprland, Leave only exits the menu instead of logging out ([platform](docs/platform.md#known-issues)).

## License

MIT, see [LICENSE](LICENSE).
