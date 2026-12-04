# The code shared by the pac tools (config_file, field, palette, ...)
# The code shared by the pac tools: the ./pacommon submodule, else a pacommon next to this tool.
PACOMMON ?= $(patsubst %/pac.mk,%,$(firstword $(wildcard pacommon/pac.mk ../pacommon/pac.mk)))
ifeq ($(wildcard $(PACOMMON)/pac.mk),)
$(error pacommon not found: run `git submodule update --init`, clone it next to this tool, or set PACOMMON=path/to/pacommon)
endif
include $(PACOMMON)/pac.mk

CC ?= gcc

PREFIX ?= /usr/local
SYSCONFDIR ?= /etc
BINDIR ?= $(PREFIX)/bin
DOCDIR ?= $(PREFIX)/share/doc/pacmenu
LOCALEDIR ?= $(PREFIX)/share/locale
# I18N=0 builds an English-only binary: no gettext calls and no catalogs.
I18N ?= 1

# HarfBuzz and FriBidi (shaping, right-to-left text: pacommon's textlayout.c) are for translated builds; I18N=0 has neither.
PKGS = wayland-client cairo freetype2 xkbcommon fontconfig $(PAC_SPEECH_PKGS) $(if $(filter 0,$(I18N)),,harfbuzz fribidi)
# CFLAGS, LDFLAGS and LDLIBS belong to the user (or the distro's packaging) and can be overridden
# freely; what the build itself needs is added separately below.
CFLAGS ?= -Os -fno-plt -Wall -Wextra -Wshadow -Wvla -Wformat-security
LDFLAGS ?= -s
# Hardening: fortified libc calls, stack protector, PIE, full RELRO and immediate binding.
# Control-flow protection only exists on x86 compilers, so ask the compiler.
CET_CFLAGS := $(shell echo 'int main(void){return 0;}' | $(CC) -x c - -fcf-protection=full \
                -o /dev/null 2>/dev/null && echo -fcf-protection=full)
ALL_CFLAGS := $(CFLAGS) -ffunction-sections -fdata-sections -std=gnu11 -D_GNU_SOURCE -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3 \
              -fstack-protector-strong -fstack-clash-protection $(CET_CFLAGS) -fPIE \
              -DSYSCONFDIR='"$(SYSCONFDIR)"' -DLOCALEDIR='"$(LOCALEDIR)"' $(if $(filter 0,$(I18N)),-DNO_I18N) -MMD -MP -Ibuild -I$(PACOMMON)/src $(PAC_SPEECH_CFLAGS) $(shell pkg-config --cflags $(PKGS))
ALL_LDFLAGS := $(LDFLAGS) -Wl,--as-needed -Wl,--gc-sections -pie -Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack
ALL_LIBS := $(LDLIBS) $(shell pkg-config --libs $(PKGS)) -lm

WL_PROTOCOLS = $(shell pkg-config --variable=pkgdatadir wayland-protocols)
PROTOCOLS = $(PACOMMON)/protocol/wlr-layer-shell-unstable-v1.xml \
            $(WL_PROTOCOLS)/stable/xdg-shell/xdg-shell.xml \
            $(WL_PROTOCOLS)/stable/viewporter/viewporter.xml \
            $(WL_PROTOCOLS)/staging/fractional-scale/fractional-scale-v1.xml \
            $(WL_PROTOCOLS)/staging/cursor-shape/cursor-shape-v1.xml \
            $(WL_PROTOCOLS)/stable/tablet/tablet-v2.xml \
            $(WL_PROTOCOLS)/unstable/text-input/text-input-unstable-v3.xml
PROTO_NAMES = $(basename $(notdir $(PROTOCOLS)))
PROTO_HEADERS = $(PROTO_NAMES:%=build/%-client-protocol.h)
PROTO_OBJS = $(PROTO_NAMES:%=build/%-client-protocol.o)

SRCS = $(wildcard src/*.c)
COMMON_SRCS = $(addprefix $(PACOMMON)/src/,atomic_file.c config_file.c field.c fontfind.c language.c palette.c speech.c textdraw.c textinput.c textinput_wayland.c textlayout.c utf8.c fcfont.c icon_theme.c paths.c)
COMMON_OBJS = $(COMMON_SRCS:$(PACOMMON)/src/%.c=build/pacommon_%.o)
OBJS = $(SRCS:src/%.c=build/%.o) $(PROTO_OBJS) $(COMMON_OBJS)
TARGET = pacmenu

# Translations (gettext): po/LANG.po, compiled to LOCALEDIR/LANG/LC_MESSAGES/pacmenu.mo.
# `make pot` rewrites po/pacmenu.pot from the sources and merges it into every po/*.po.
POS = $(if $(filter 0,$(I18N)),,$(wildcard po/*.po))
MOS = $(POS:po/%.po=build/locale/%/LC_MESSAGES/pacmenu.mo)

all: $(TARGET) $(MOS)

$(TARGET): $(OBJS)
	$(CC) $(ALL_LDFLAGS) $^ -o $@ $(ALL_LIBS)

build/pacommon_%.o: $(PACOMMON)/src/%.c | $(PROTO_HEADERS)
	$(CC) $(ALL_CFLAGS) -Isrc -DPACOMMON_I18N='"i18n.h"' -c $< -o $@

build/%.o: src/%.c | $(PROTO_HEADERS)
	$(CC) $(ALL_CFLAGS) -c $< -o $@

build/%.o: build/%.c | $(PROTO_HEADERS)
	$(CC) $(ALL_CFLAGS) -c $< -o $@

vpath %.xml $(sort $(dir $(PROTOCOLS)))

build/%-client-protocol.h: %.xml | build
	wayland-scanner client-header $< $@

build/%-client-protocol.c: %.xml | build
	wayland-scanner private-code $< $@

build:
	mkdir -p build

# Unit tests for what needs no Wayland connection.
TEST_SRCS = tests/test.c $(filter-out src/main.c src/display.c,$(SRCS)) $(filter-out %/textinput_wayland.c,$(COMMON_SRCS))

build/test: $(TEST_SRCS) $(wildcard src/*.h) | build
	$(CC) $(ALL_CFLAGS) -Isrc -DPACOMMON_I18N='"i18n.h"' $(TEST_SRCS) -o $@ $(ALL_LDFLAGS) $(ALL_LIBS)

test: build/test $(MOS)
	build/test

build/locale/%/LC_MESSAGES/pacmenu.mo: po/%.po
	@mkdir -p $(dir $@)
	msgfmt --check -o $@ $<

mo: $(MOS)

pot:
	xgettext --from-code=UTF-8 --language=C --keyword=_ --keyword=N_ --add-comments=TRANSLATORS: \
	    --package-name=pacmenu --copyright-holder='the pacmenu authors' -o po/pacmenu.pot \
	    src/*.c $(PACOMMON)/src/config_file.c $(PACOMMON)/src/icon_theme.c $(PACOMMON)/src/speech.c
	for po in $(POS); do msgmerge --update --backup=none $$po po/pacmenu.pot; done

# The tests again under AddressSanitizer and UBSan.
sanitize:
	$(MAKE) clean
	$(MAKE) test CFLAGS="-g -O1 -fsanitize=address,undefined $(CFLAGS)" LDFLAGS="-fsanitize=address,undefined $(LDFLAGS)"

clean:
	rm -rf build $(TARGET)

install: $(TARGET) $(MOS)
	install -Dm755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)
	install -Dm644 pacmenu.conf $(DESTDIR)$(DOCDIR)/pacmenu.conf.example
	$(call pac_install_keep,pacmenu.conf,$(DESTDIR)$(SYSCONFDIR)/pac/pacmenu.conf,644)
	$(pac_install_shared_conf)
	for mo in $(MOS); do \
	    lang=$${mo#build/locale/}; lang=$${lang%%/*}; \
	    install -Dm644 $$mo $(DESTDIR)$(LOCALEDIR)/$$lang/LC_MESSAGES/pacmenu.mo; \
	done

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(TARGET)
	$(call pac_uninstall_keep,pacmenu.conf,$(DESTDIR)$(SYSCONFDIR)/pac/pacmenu.conf)
	rm -rf $(DESTDIR)$(DOCDIR)
	rm -f $(DESTDIR)$(LOCALEDIR)/*/LC_MESSAGES/pacmenu.mo

-include $(wildcard build/*.d)

.PHONY: all clean install uninstall test sanitize mo pot
