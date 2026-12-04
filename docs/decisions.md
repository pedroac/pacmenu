# Decisions

Why pacmenu is the way it is. A decision that is changed gets an entry here.

## 2026-11-17

- **One process per use, no daemon.** `pacbar` starts it, it reads the apps (about 0.15 s for 166
  files), draws, and exits when something is opened. Why: idle cost is zero (principle 8) and nothing
  can be stale. Considered: a resident menu that shows and hides; faster to appear, but it needs
  watching the folders of apps and memory all day.
- **A surface over the working area (not the bars), with a panel in the middle.** The exclusive zone
  is 0, so the compositor leaves the space the bars reserve. Why: a click outside puts the menu
  away, the keyboard is the menu's (`exclusive`), and a large panel can use the screen. Cost: a
  full-screen buffer (8 MiB at 1080p, drawn only when something changes). Considered: a panel-sized
  surface; it cannot see a click outside.
- **Few things first, the rest in about ten kinds** (principles 27 and 28). The first screen is at
  most eight "essentials", then at most four of what was used lately, then the kinds. A kind is
  chosen from the `Categories=` of the apps by a fixed order (`catalog_group_of`); a terminal, a file
  manager and a text editor are "Tools", not "System". Why: hundreds of apps are not a list a first-time
  person can read.
- **An app is "the browser" by the person's choice, then by use, then by name.** `mimeapps.list` is
  read for `x-scheme-handler/http`, `mailto`, `inode/directory` and `text/plain`. Not `xdg-settings`
  (a program run for a file that is a few lines to read, principle 3 the other way round).
- **Search finds words that are not in the name.** Each entry carries its generic name, keywords,
  comment, the words people use for its kinds (`category_words` in `catalog.c`: `WebBrowser` is
  "internet web browser www") and, for folders, plain words ("images" for Pictures). Every typed word
  must be found; the name counts most, then the start of a word, then anywhere. Folders get a bonus, so
  "pictures" is the folder before the viewers; the person's own browser gets one, so "internet" is
  Firefox before Discord. Letters are folded to lower case without Latin-1 accents. Not folded: other
  scripts, and no fuzzy matching ("frefox" finds nothing): a typo is shown as "Nothing found" with
  what to try.
- **Only English text for now.** The names of apps come in the person's language (`Name[pt_BR]`), the
  folders as the person's language names them, but pacmenu's own words ("Essentials", "Lock") are not
  translated (principle 38 is not met). Why: the first version is about the design; gettext, HarfBuzz
  and FriBidi come with `I18N=1` like in paclock. Right-to-left text is not shaped.
- **`OnlyShowIn=` hides an entry.** `XDG_CURRENT_DESKTOP` is not in the variables the tools may read
  (principle 19), and the apps for one desktop only (GNOME, KDE) are noise on the others.
- **SVG icons by `rsvg-convert`, at most six per frame** (principle 3, as pacbar does it). The copy of
  pacbar's code is `icons.c`: the next tool that needs it should get it from pacommon.
- **Fonts by name, through Cairo's `select_font_face`, Nerd Fonts first.** `font = auto` picks the first
  installed of NotoSans, Ubuntu and Arimo Nerd Font, else Sans; fontconfig (`fonts.c`) says what is installed.
  The menu's own icons (kinds of apps, folders, search, lock, leave) are Nerd Font symbols in the text
  color, so they match; an app keeps its own picture. With no Nerd Font installed they fall back to the
  icon theme. Not `fontfind` and FreeType as paclock does: pacmenu has no translated build to need shaping
  yet, and fontconfig finds fallbacks for other scripts. `font = /path/file.ttf` is not supported.
- **Leave logs out at once**, as asked; `confirm = yes` makes it ask a second time (principle 26), with the
  focus on the action, so Enter twice does it, and Esc cancels. On Hyprland it was found to exit only the menu
  (see [known issues](platform.md#known-issues)).
- **A command that fails says nothing.** The menu starts it and exits, with the program's output on
  `/dev/null`. A lock button with no `paclock` installed does nothing, and the menu has closed.
  Known gap (principle 29): the menu should check the first word of an action's command with
  `launch_has` and say so before closing.
- **pacommon is the `./pacommon` submodule when it is checked out, else `../pacommon`.** A change made in
  `../pacommon` is built here with `make PACOMMON=../pacommon`.
- **Speech says the state, not the keys.** After every redraw `ui_announce` gives the sentence for the state
  (question, result count, the focused name and what it is); it is spoken only when it differs from the
  last one. The query is never spoken (principle: never what is typed). Opening says who is logged in, only
  when the account is shown (privacy normal). A failed speech server leaves the menu silent, not broken.

## Essentials are one line each

- **`essentials` is repeated, one tile per line, the first line replacing the defaults.** Why: `exec`
  takes a whole command, which may hold commas, so a comma list could not carry it. The old
  `essentials = browser, email` (a comma list) and the old role name `editor` are refused and reported, and
  the tiles stay. The first line of each file starts the list again (`settings_load_file`), so that a
  person's file can replace the system's; the lines of the example `pacmenu.conf` are commented out.
  `exec` tiles are entries of the catalog (id `exec:COMMAND`), named by their program, and are not written
  to the usage file (`catalog_remembered`): a command line may hold a secret.
- **Leave never ends the person's other sessions.** With no logout program found it asks sway or Hyprland to
  exit, else `loginctl terminate-session`. `hyprshutdown` is chosen only on Hyprland.

## Files are written with pacommon's `atomic_write`

- **Decided:** `usage_save` calls `atomic_write` (`pacommon/src/atomic_file.c`). It formats the lines into one static buffer sized from `USAGE_MAX` and the id size, then writes it with `atomic_write`; it still makes the folders itself.
- **Why:** seven tools had their own copy of the same temporary-file-and-rename code, with different checks (`pacommon/docs/decisions.md`, 2026-11-18).
- **When:** 2026-11-18

## The editing keys are pacommon's `field_edit_key`

- **Decided:** the search box is edited with `field_edit_key` (`pacommon/src/field.c`): Backspace, Ctrl+Backspace, Ctrl+U and typed text, the same in every pac tool (`pacommon/docs/decisions.md`, 2026-11-18). The tool keeps its own keys (Enter, Tab, arrows, Escape).
- **Changed:** Backspace or Ctrl+U on an empty field is not an edit any more, so it does not reset the selection. Ctrl+U now clears the search (it did not).
- **When:** 2026-11-18

## Translated: gettext, the words people search by, and what is not done yet

- **Decided:** everything pacmenu shows, says or prints goes through gettext (`i18n.h`, domain `pacmenu`, `make I18N=0` for English only), as principle 38 asks: the sections, the kinds of apps, the folders and the two session buttons (their names and what they say), the messages, `--help`, and what is spoken (`%s?` and `%s.` are strings too, because other languages punctuate differently). Two plurals use `ngettext`. `language` in the settings picks the language, as in the other tools (`pac_set_language`). Folder names that the person's own `user-dirs` already gives in their language are used as they are.
- **The words people search by are translated too:** a kind of app, a folder or a button has English words that find it (`internet web online network`). The translation of that string is the words a person of that language would type; both are searched, so English keeps working in every language and a person need not know it. They are marked for translators (`TRANSLATORS:`) as such.
- **Catalogs:** sixteen, the same as the other pac tools have: Arabic, Bengali, German, Spanish, Persian, French, Hebrew, Hindi, Italian, Japanese, Korean, European Portuguese, Russian, Thai and Chinese (simplified and traditional). All are machine-written and not reviewed by a native speaker (each header says so), as the other tools' are. They reuse what the pacgreet and paclock catalogs already said where it was the same (exact matches only: the fuzzy matches `msgmerge` suggested were wrong, such as "download upload files" becoming "not a regular file"); the sibling catalogs of the languages added later (all but Portuguese) leave the shared config messages of pacommon untranslated, so those are translated here. Checked: every message is translated in all sixteen, `msgfmt --check` accepts the placeholders, and the tests cover each language's plural rule (French counts 0 as one; Russian has three forms; Arabic six; Japanese, Korean, Thai and Chinese one), the question marks of each script (`¿%s?`, `%s ?` with a no-break space, `%s؟`, `%s？`) and that a word in the language finds an entry. Danda (`।`) ends the spoken section name in Hindi and Bengali, Thai has no full stop. Looked at in a screenshot of the first screen of each language: scripts shaped, nothing cut off except the Russian "Lock" button, which said "Заблокировать" and now says "Блокировка". Not tried: any of the right-to-left catalogs by a person who reads them, and long app names in them.
- **Every script is drawn:** pacmenu draws text with pacommon's `textdraw` (`pac_font_*`): the font of the menu's family is the file fontconfig has for it (and its bold), loaded with FreeType; the letters it does not have come from the font of their script. Looked at in screenshots made with `--screenshot`: Arabic joined and in order, in a line that also has Latin; Hebrew right to left; Hindi with its vowel signs and conjuncts; Thai with its tone marks, and a Thai search found the app; Chinese. This costs three dependencies in a translated build (FreeType, HarfBuzz and FriBidi, as pacgreet and paclock have) and about 20 kB of binary (117 kB to 138 kB, default build). Only the single symbols of the Nerd Font (search, lock, folders) still use Cairo's own text call: one glyph, nothing to shape.
- **Not done, and known:** (1) the letter shown on an app with no icon is the first character of its name, which in Thai can be a vowel that is written before the consonant (`เ`) and means nothing alone; (2) where the Noto font of a script is not installed, its letters are drawn as boxes (the fonts are found by name, as in pacgreet and paclock; fontconfig could find one by coverage); (3) the menu was not run on a compositor after drawing changed: tests and `--screenshot` only. The mirroring of the layout is in the next entry.
- **When:** 2026-11-18

## `text_scale` is read by pacommon's `pac_text_scale_parse`

- **Decided:** the setting uses the shared parser instead of `strtod` and its own range check. Tests added for `nan`, `inf`, an empty value and a negative one.
- **Why:** the same check was written in four tools; pacpeek's accepted `nan`, and `strtod` reads `1.5` wrongly where the decimal separator is a comma (`pacommon/docs/decisions.md`, 2026-11-18, accessibility audit).
- **When:** 2026-11-18

## A right-to-left language turns the whole menu over

- **Decided:** for a right-to-left language (`pac_text_language_rtl` of the language, set once with `ui_set_direction`) the menu is mirrored, not only the order of the letters of each line (which `textdraw` already did): about the middle of the body, every cell is turned over, so the first tile is the right-most of its row and a row of the list has its icon at the right, its name and description right aligned and its kind at the left; a label (a section, the title of a kind) is right aligned and ends where its start offset says; the search icon, the words and the caret are at the right; the user's picture and name are at the right of the footer and the buttons at the left (their order reads from the right); the scrollbar is at the left; in a question, Yes is at the right. The symbols that point (the back arrow, the leave door, the magnifying glass) are turned over; the others are not. It is a mirror of what was laid out, not a second layout: the cells keep their sizes and rows.
- **The keys follow what is seen:** the arrows move to the cell in that direction on the screen (the neighbour is found by position, so it came free once the cells were turned over); where a row ends, Right goes back and Left goes on, in the order of reading, as Right and Left do the other way in a left-to-right language. Tab and Shift+Tab, Home and End, Page Up and Page Down are about the order of reading and did not change. The pointer finds the cell where it is drawn.
- **The caret is at the end of what was typed**, where the layout puts it (`pac_font_caret_x`, from pacommon): on the right of Latin letters, on the left of Arabic or Hebrew ones, and in a line that has both at the end of the last run in the order it was typed (in the middle, for "web" and then Arabic in a left-to-right menu), whichever the language of the menu. The first version looked at the first letter that has a direction (`starts_rtl`); it was right for one direction and wrong for mixed text, and is gone.
- **Found by looking:** in the first drawing of the list the kind of app ("Internet") was drawn over the icon, because its place had been measured from the wrong edge; the tests check where every cell is and which side the search icon and words are on (a mirror pass that is switched off fails 8 checks, the arrows 3), but not where the text of a row ends up: that was seen in a screenshot of Arabic. The group list and the question were drawn to PNG with a harness kept outside the project and looked at (English texts, mirrored).
- **Icon themes' right-to-left variants** (`icons_set_direction`): in a right-to-left language an icon name is first looked for with `-rtl` after it (the freedesktop icon naming: `go-next-rtl`, `go-previous-rtl`, `format-indent-more-rtl`; Adwaita Legacy has 430 files of them), and without it where the themes have none; a name that already ends in `-rtl` or `-ltr`, and a path, are left as they are. Tested with a theme made of PNGs of different colors (the variant is found, the plain icon is the fallback, alternatives, a path, and back); not tried on a real theme in a running menu.
- **Not done:** an icon of a theme that is directional and has no variant (a back arrow, when there is no Nerd Font) is not turned over; the picture of the user and of the apps are never turned over; the caret is not moved by keys (the field is edited at its end); right-to-left text that has not been tried by a person who reads it. Speech is unchanged.
- **When:** 2026-11-18

## 2026-11-18: input methods (text-input-v3), client side

- **Done:** pacommon (see its decisions.md) has `textinput.[ch]` (the events of an input method, applied in the order the protocol says, with what comes from outside checked: UTF-8, no control characters, a size), `textinput_wayland.[ch]` (the protocol; built only when `wayland-protocols` has the XML), `Field` can hold a preedit, and `textdraw` has `pac_font_preedit` and `pac_font_span` (underline, cursor). pacmenu (search), pacgreet (username, layout search) and paclock (layout search) use them. They are opt-in per file like the rest.
- **Decided (by me, as the default of the work; say if not):** the surrounding text is **never sent** (the username or search may be private, and the tools do not need it), and **no input method is enabled on a password field** (the field is not told about, and `purpose` is `normal` or `name` only). Version 1 of the protocol is bound.
- **Not done / open:** pacland has no `text-input` and `input-method` relay, so on it nothing happens: the fields work as before. paclock places the input method's window by the first card when there are several screens. Not tried with a real input method (fcitx5, ibus) or on a lock surface (`ext-session-lock`): only tests of the logic and of the drawing. The question that remains is whether a compositor sends text input to a lock surface.
- **Tests:** hostile input to the events, the order, resets, sizes (pacommon); the drawing and the cursor rectangle (pacmenu, pacgreet, paclock); `utf8_plain` shared by `Field` and `textinput`. Sanitizers clean.
- **When:** 2026-11-18

## 2026-11-20: the look of paconf

- **Done:** `ui.c` draws like paconf's windows (`kit.c`): a rounded panel (radius 14) on the dark `bg`, rounded cards (8) a little lighter than it, lighter again with a 2 px accent ring on the one with the focus, a rounded search box and scroll bar, and paconf's text, dim, rule and accent colors. High contrast keeps the shared palette. The scrim over the desktop and all the sizes are unchanged.
- **Tests:** `make test` and `make sanitize` pass; the caret test no longer counts the (now lighter) accent as text. Looked at with `--screenshot`: the first screen, and search results in high contrast (`-C`). Not looked at: a group, the question, right-to-left.
- **When:** 2026-11-20

### The working area (2026-12-01)

- **Decided:** the surface has an exclusive zone of 0 (it was -1, over the bars): it covers the working area, so a bar stays visible and usable. pacland (`layer_arrange`) places it in what is left of the output after the bars' zones; wlroots-based compositors do the same. Not tried with a real bar and pacmenu together; `--screenshot` does not use the compositor, so it does not show this.
