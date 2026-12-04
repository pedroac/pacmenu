# AGENTS.md

For AI agents and people working in pacmenu. The rules for all the pac tools are in
[../pacommon/AGENTS.md](../pacommon/AGENTS.md); read it first, then [the principles](../pacommon/PRINCIPLES.md).

```
make          # build; there must be no warnings
make test     # unit tests, no display needed
make sanitize # the same under AddressSanitizer and UBSan
./pacmenu --screenshot menu.png [--size 1920x1080] [--query internet]   # draws the menu, no compositor needed
```

- Before writing code against a library or protocol, read [../pacommon/docs/apis.md](../pacommon/docs/apis.md)
  and the headers of the installed version.
- Shared code is in `../pacommon`; change it there, and run this tool's tests afterwards with
  `make PACOMMON=../pacommon test` (after `make clean`): by default the `./pacommon` submodule is built.
- `ui.c` has no Wayland in it: look at what you changed with `--screenshot`, and say you did.
- Keep README.md lean and true: update it, the example `pacmenu.conf` and `docs/` with the change.
  `make test` fails if `pacmenu.conf` and `settings.c` disagree about an option.
- Say what you tested and where. Do not commit or push unless asked.
