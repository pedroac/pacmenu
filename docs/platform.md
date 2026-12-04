# Platform

Linux only, written and tried on Arch Linux. Anything not listed here is untested, not supported.

## What it needs

| | |
| --- | --- |
| Compositor | `wlr-layer-shell` (required); `viewporter` and `fractional-scale-v1` (sharp text on a scaled output: at scale 1 without them); `cursor-shape-v1` (the pointer's shape) |
| Libraries | wayland-client 1.26, cairo 1.18, xkbcommon 1.13 (pkg-config) |
| Programs | `rsvg-convert` for SVG icons (optional, said once if missing); `xdg-open` to open folders; a terminal for apps that need one; `systemctl` and `loginctl` for the session buttons |

## What was tried

| What | Where | By |
| --- | --- | --- |
| `make`, `make test` (330 checks), `make sanitize`, no warnings | Arch Linux, gcc | the AI that wrote it |
| `--screenshot` of the first screen, a search, no results, high contrast, text scale 2, 1920x1080 and 1366x768 | Arch Linux, 166 installed apps | the AI that wrote it |
| `make test` with the sixteen catalogs (475 checks: names of the sections, plurals in each language, question marks, search by words of the language and by English ones, the spoken line), `make sanitize`, `make install` and `make uninstall` of the catalogs, `make I18N=0` (no gettext symbols, no HarfBuzz or FriBidi linked) | Arch Linux, gcc | the AI that wrote it |
| `--screenshot` with apps named in Arabic, Hebrew, Hindi, Thai and Chinese (shaping and direction), and of the first screen in each of the sixteen languages (text that does not fit its place) | Arch Linux, Noto Sans fonts | the AI that wrote it |
| Started on pacland (`timeout 3 ./pacmenu`): connects, gets a surface, no error | Arch Linux, pacland | the AI that wrote it |
| Used as a menu | Arch Linux, pacland (not released), Hyprland and sway | Pedro Amaral Couto |

**Not tried by a person yet:** the sixteen catalogs (machine-written, not read by a native speaker), right-to-left languages on a real screen (mirrored: Arabic seen in screenshots only),  keys and the pointer on a real compositor, key repeat, compose and dead
keys, scrolling, the cursor shape, HiDPI (fractional scale), other distributions
(Debian, Fedora, Alpine/musl), a screen reader. Principle 48 asks a person to try each of these.
(pacland, Hyprland and sway were tried by a person, but not each item of this list on each of them.)

## Known issues

- **Hyprland: Leave does not log out**, it only exits the menu. Found by Pedro Amaral Couto; the default
  `logout_command` ran `hyprctl dispatch exit` there, and the cause is not found yet. That is still the
  fallback when none of pacout, hyprshutdown, wlogout and wleave is installed. If it happens, set
  `logout_command` in `pacmenu.conf` to what works on your setup. On sway, Leave was tried and not reported as a problem.
