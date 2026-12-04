# Features in detail

## First screen

The few things most people want (the browser, mail, your folders, the terminal), then the rest of the apps
in about ten kinds (Internet, Office, Games, ...), and the session buttons (Lock and Leave) small at the
bottom. What you open often is shown first next time.

## Who is logged in

Your picture (`~/.face`, or the one AccountsService has) and user name, bottom left, to check that it is
the right account. Only with `resources = normal` and `privacy = normal`.

## Essentials

The first tiles are set with `essentials` lines in `pacmenu.conf` (the first in a file replaces the defaults
and earlier files), one line for each tile: a role
(`browser`), a folder (`downloads`), a `.desktop` file, `auto` (the app you use most that is not shown yet),
`auto games` (the most used of a role or kind) or `exec firefox --private-window` (any command, never written
to the usage file).

## Search

Type from anywhere; Enter opens the first result. You do not have to know the name: `internet` finds the
browsers, `downloads` the folder, `images` the Pictures folder and the image viewers, `game` the games,
`leave` the log out button. Every result has a large icon, its name and a few words.

## Keyboard and pointer

Arrows, Tab, Page Up and Page Down (from section to section: Essentials, Used lately, the kinds, Lock and
Leave), Enter, Esc, or click and the wheel. Leave turns red when selected, because logging out can lose what other apps have not saved; it logs out at once; `confirm = yes` makes it ask a second time.

## Fonts

The text and the symbols of the menu itself (kinds of apps, folders, search, lock, leave) use an installed
Nerd Font, so they share one style; without one, Sans and the icon theme.

## Input methods

Chinese, Japanese, Korean... can be composed in the search (`text-input-v3`; needs a compositor that relays
it, not tried with a real input method yet). The surrounding text is never sent.

## Speech

With `speech = yes` (the default, in a build with speech-dispatcher) it says who is logged in, what has the
focus, how many results a search has and the question before Leave; never what you typed. It waits for a
pause before speaking (500 ms while you type, 150 ms while you move about), says the name of what has the
focus first and its description 1 s later, and the number of results only when it changes
(`SPEECH_DEBOUNCE_MS`, `SPEECH_NAV_DEBOUNCE_MS` and `SPEECH_DESC_DELAY_MS` in `src/tunables.h`).
`make SPEECH=none` builds without it. To be heard it needs speech-dispatcher **and a speech engine** such as
espeak-ng installed.

## Languages

The menu's own texts, the section names, what it says aloud, and the words you can search by (`navegador`
finds the browsers in Portuguese as `browser` does; the English ones always work) come from a catalog in
[`po/`](../po) for your language (`language` in the settings, or the environment's). A catalog is
machine-written until a native speaker has read it. The same sixteen languages as the other pac tools:
Arabic, Bengali, German, Spanish, Persian, French, Hebrew, Hindi, Italian, Japanese, Korean, Portuguese,
Russian, Thai and Chinese (simplified and traditional).

Text of every script is drawn right, an app's name too: Arabic and Hebrew letters join and run right to
left, Indic and Thai vowel signs are where they belong, Chinese, Japanese and Korean use their own fonts
(pacommon's `textdraw`).

In a right-to-left language (Arabic, Hebrew, Persian) the **whole menu is turned over**, not only its lines:
the tiles start at the right, an icon is at the right of its text, the search box, the scrollbar and the
footer change sides, the back, leave and search symbols point the other way (and an icon theme's own
right-to-left variant is used, as `go-next-rtl`, where it has one), and the arrow keys follow what you see.
The caret is where the layout puts the end of what you typed, which is right even for a line that has Latin
and Arabic in it.

`make I18N=0` builds English only, with no catalogs and none of that.

## Build options

- `make I18N=0`: no translations.
- `make SPEECH=none`: no speech.
- `make PACOMMON=path`: which pacommon to build with. By default the `./pacommon` submodule, if checked out,
  else `../pacommon`.
- `rsvg-convert` is optional: without it SVG icons are not shown.

## Only one at a time

A second pacmenu exits at once (a lock on `$XDG_RUNTIME_DIR/pacmenu.lock`).

## What it reads and keeps

It reads the `.desktop` files of the data folders (`$XDG_DATA_HOME`, `$XDG_DATA_DIRS`), your folders
(`user-dirs.dirs`), your choice of browser and the like (`~/.config/mimeapps.list`) and the icon theme
(GTK 3 settings). It **keeps one file**: `~/.local/state/pac/pacmenu/usage`, mode 0600, a count of how
many times you opened each app or folder (names only), to show what you use first. Delete it to forget
it, or set `remember = no`. It sends nothing anywhere.
