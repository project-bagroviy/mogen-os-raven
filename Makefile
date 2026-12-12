# SPDX-License-Identifier: GPL-3.0-or-later
#
# MOGEN OS — сборка компонентов.
#
# Цели: init, wdt, term, phosh-tools, boot-img, clean

CROSS   ?= aarch64-linux-gnu-
CC_INIT  = $(CROSS)gcc
CC_TERM  = $(CROSS)gcc

# MOG-1 собирается так: -Os -static -s. Даёт 663712 байт.
# ВАЖНО: md5 НЕ-детерминирован между сборками (из-за embedded-путей/времени).
# Сборка текущего init/mog1.c = 7eaa38f2c514e4c51c317f149a0d7074, тогда как
# на устройстве работает ДРУГОЙ бинарь fa3a742fc22bae87a4652cc87c307872
# (снапшот /proc/1/exe, см. init/MOG1-LIVE-README.md). Точная битовая
# воспроизводимость НЕ верифицирована — см. MOGEN-TRUE/RU/01-MANIFEST.md §"MOG-1".
CFLAGS_INIT  ?= -Os -static -s -Wall
LDFLAGS_INIT ?= -static

# Терминал и прочее — обычная оптимизация.
CFLAGS  ?= -O2 -static -Wall -Wextra
LDFLAGS ?= -static

REPO := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

.PHONY: all init wdt term phosh-tools boot-img clean help

all: init wdt term

help:
	@echo "make init        — MOG-1 (статический aarch64)"
	@echo "make wdt         — wdt_disable.ko (SMC 0x82000504)"
	@echo "make term        — терминал на экран (PTY + ANSI)"
	@echo "make phosh-tools — стек Phosh (grim → DRM)"
	@echo "make boot-img    — собрать boot.img (нужен kernel + модули)"
	@echo "make clean"

# --- MOG-1 -------------------------------------------------------------------
init: init/mog1

init/mog1: init/mog1.c
	$(CC_INIT) $(CFLAGS_INIT) $(LDFLAGS_INIT) -o $@ $<
	@echo "  init/mog1: $$(stat -c%s $@) байт"
	@echo "  md5:       $$(md5sum $@ | cut -d' ' -f1)"
	@echo "  размер:    663712 байт (md5 зависит от сборки — см. комментарий выше)"

# --- wdt_disable.ko ----------------------------------------------------------
# Сборка модуля требует дерева ядра GKI на коммите 3c6d0251e1fb (SUBLEVEL=134).
# Задайте KDIR при вызове Makefile, см. kernel-mods/wdt_disable/README.md.
wdt:
	$(MAKE) -C kernel-mods/wdt_disable

# --- терминал ----------------------------------------------------------------
# Исходник term_v8.c был утрачен (жил в /tmp), восстановлен из бинаря term_final
# реверсом (~80% логики) — см. rootfs-overlay/usr/local/bin/term_v8_recovered.c
# и MOGEN-TRUE/RU/08-CONSOLE.md.
TERM_SRC := rootfs-overlay/usr/local/bin/term_v8_recovered.c

term: display/term

display/term: $(TERM_SRC)
	$(CC_TERM) $(CFLAGS) $(LDFLAGS) -o $@ $< -ldrm
	@echo "  term собран из восстановленного term_v8_recovered.c (НЕ дословно)."

# --- host-tools (утилиты управления) ----------------------------------------
# Исходники в host-tools/*.c. Собравший любую утилиту получает бинарь легально.
host-tools/%: host-tools/%.c
	$(CC_TERM) $(CFLAGS) $(LDFLAGS) -o $@ $< -ldrm

keys: host-tools/mogen-keys
hw:   host-tools/mogen-hw
touch: host-tools/mogen-touch
reboot-tool: host-tools/mogen-reboot
rb2:   host-tools/rb2

# --- стек Phosh --------------------------------------------------------------
phosh-tools: display/phosh/mogen-phosh display/phosh/mogen-inject

display/phosh/mogen-phosh: display/phosh/mogen-phosh.c
	$(CC_TERM) $(CFLAGS) -o $@ $< -lpng -ldrm

display/phosh/mogen-inject: display/phosh/mogen-inject.c
	$(CC_TERM) $(CFLAGS) $(LDFLAGS) -o $@ $<

# --- образ -------------------------------------------------------------------
boot-img:
	./build/build-boot.sh

clean:
	rm -f init/mog1 display/term display/phosh/mogen-phosh display/phosh/mogen-inject
	$(MAKE) -C kernel-mods/wdt_disable clean 2>/dev/null || true
