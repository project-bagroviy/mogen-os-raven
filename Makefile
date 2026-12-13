# SPDX-License-Identifier: GPL-3.0-or-later
#
# MOGEN OS — сборка компонентов.
#
# Цели: init, wdt, term, phosh-tools, phosh2, boot-img, clean

CROSS   ?= aarch64-linux-gnu-
CC_INIT  = $(CROSS)gcc
CC_TERM  = $(CROSS)gcc

# MOG-1 собирается так: -Os -static -s. Даёт 663712 байт.
# ВОСПРОИЗВОДИМО: init/mog1.c (= метка v42, буфер p2[128], локальные USB-MAC)
# на GCC (Debian 14.2.0-19) 14.2.0 даёт md5
# fa3a742fc22bae87a4652cc87c307872 — бит-в-бит живой бинарь (см. init/MOG1-LIVE-README.md).
CFLAGS_INIT  ?= -Os -static -s -Wall
LDFLAGS_INIT ?= -static

# Терминал и прочее — обычная оптимизация.
CFLAGS  ?= -O2 -static -Wall -Wextra
LDFLAGS ?= -static

REPO := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

.PHONY: all init wdt term phosh-tools phosh2 boot-img clean help

all: init wdt term

help:
	@echo "make init        — MOG-1 (статический aarch64)"
	@echo "make wdt         — wdt_disable.ko (SMC 0x82000504)"
	@echo "make term        — терминал на экран (PTY + ANSI)"
	@echo "make phosh-tools — стек Phosh (grim → DRM)"
	@echo "make phosh2   — АЛЬТЕРНАТИВА mogen-phosh (wlr-screencopy → DRM)"
	@echo "make boot-img    — собрать boot.img (нужен kernel + модули)"
	@echo "make clean"

# --- MOG-1 -------------------------------------------------------------------
init: init/mog1

init/mog1: init/mog1.c
	$(CC_INIT) $(CFLAGS_INIT) $(LDFLAGS_INIT) -o $@ $<
	@echo "  init/mog1: $$(stat -c%s $@) байт"
	@echo "  md5:       $$(md5sum $@ | cut -d' ' -f1)"
	@echo "  md5:       FA3a742f… (воспроизводится бит-в-бит на GCC 14.2.0-19)"

# --- wdt_disable.ko ----------------------------------------------------------
# Сборка модуля требует дерева ядра GKI на коммите 3c6d0251e1fb (SUBLEVEL=134).
# Задайте KDIR при вызове Makefile, см. kernel-mods/wdt_disable/README.md.
wdt:
	$(MAKE) -C kernel-mods/wdt_disable

# --- терминал ----------------------------------------------------------------
# Канон терминала — rootfs-overlay/usr/local/bin/term_v8.c (полностью восстановлен
# из бинаря term_final, BuildID 27ecf869…: DRM-ioctl, spawn_bash, CSI/SGR, шрифт VGA).
# term_v8_recovered.c — предшествующая ~80% реконструкция, оставлена как история.
#
# term собирается КРОСС-компилятором (aarch64) и линкуется БЕЗ libdrm —
# term_v8.c обращается к DRM сырым ioctl() через ядерные UAPI-заголовки
# <drm/drm.h> + <drm/drm_mode.h>. В кросс-сисруте нужны только kernel-UAPI
# заголовки для aarch64 (пакет linux-libc-dev:arm64) — иначе компиляция
# упадёт с нечитаемой ошибкой. Проверяем ДО сборки.
TERM_SRC := rootfs-overlay/usr/local/bin/term_v8.c

DRM_H_OK := $(shell printf '#include <drm/drm.h>\n#include <drm/drm_mode.h>\n' | $(CC_TERM) -E - >/dev/null 2>&1 && echo 1)

term: display/term

display/term: $(TERM_SRC)
	@if [ "$(DRM_H_OK)" != "1" ]; then \
		echo "ОШИБКА: нет kernel-UAPI заголовков drm/drm.h (linux-libc-dev)." >&2; \
		echo "Установите: apt-get install -y linux-libc-dev:arm64  (Debian, multiarch)" >&2; \
		echo "или соберите с sysroot, где есть drm/drm.h + drm/drm_mode.h." >&2; \
		exit 1; \
	fi
	$(CC_TERM) $(CFLAGS) $(LDFLAGS) -o $@ $<
	@echo "  term собран из term_v8.c (полностью восстановлен из term_final)."

# --- host-tools (утилиты управления) ----------------------------------------
# Исходники в host-tools/*.c. Собравший любую утилиту получает бинарь легально.
# Утилиты (mogen-keys/mogen-hw/…) обращаются к DRM только сырыми ioctl —
# libdrm им не нужен, поэтому -ldrm здесь НЕ используется.
host-tools/%: host-tools/%.c
	$(CC_TERM) $(CFLAGS) $(LDFLAGS) -o $@ $<

keys: host-tools/mogen-keys
hw:   host-tools/mogen-hw
touch: host-tools/mogen-touch
reboot-tool: host-tools/mogen-reboot
rb2:   host-tools/rb2

# --- стек Phosh --------------------------------------------------------------
# mogen-phosh линкуется с libpng (-lpng) — нужны aarch64 libpng-dev.
# mogen-inject линкуется с wayland-client и wlr-протоколами
# (wlr-virtual-pointer-unstable-v1, zwp-virtual-keyboard-unstable-v1) — нужны
# aarch64 libwayland-dev и сгенерированные wlr-protocols. Проверяем ДО сборки.
PNG_H_OK := $(shell echo '#include <png.h>' | $(CC_TERM) -E - >/dev/null 2>&1 && echo 1)

phosh-tools: display/phosh/mogen-phosh display/phosh/mogen-inject

display/phosh/mogen-phosh: display/phosh/mogen-phosh.c
	@if [ "$(PNG_H_OK)" != "1" ]; then \
		echo "ОШИБКА: нет aarch64 libpng-dev в кросс-сисруте (png.h не найден)." >&2; \
		echo "Установите: apt-get install -y libpng-dev:arm64  (Debian, multiarch)" >&2; \
		exit 1; \
	fi
	$(CC_TERM) $(CFLAGS) -o $@ $< -lpng -ldrm

display/phosh/mogen-inject: display/phosh/mogen-inject.c
	@if [ ! -f display/phosh/wlr-virtual-pointer-unstable-v1-client-protocol.h ] || \
	    [ ! -f display/phosh/zwp-virtual-keyboard-unstable-v1-client-protocol.h ]; then \
		echo "ОШИБКА: нет сгенерированных wlr-protocol заголовков (*-client-protocol.h)." >&2; \
		echo "Сгенерируйте через wayland-scanner из wlr-protocols/xdg (см. BUILD-GUIDE §depswlr)." >&2; \
		exit 1; \
	fi
	$(CC_TERM) $(CFLAGS) $(LDFLAGS) -o $@ $< -lwayland-client

# --- mogen-phosh2 (АЛЬТЕРНАТИВНЫЙ вариант mogen-phosh) -----------------------
# Захват кадра напрямую через wlr-screencopy (без grim + libpng). Нужны
# aarch64 libwayland-dev и сгенерированный wlr-screencopy-протокол
# (wlr-screencopy-unstable-v1-client-protocol.h). Это НЕ дубль mogen-phosh.c —
# другой механизм захвата; сборка отдельной целью, не входит в phosh-tools.
SC_H_OK := $(shell test -f display/phosh/wlr-screencopy-unstable-v1-client-protocol.h && echo 1)

phosh2: display/phosh/mogen-phosh2

display/phosh/mogen-phosh2: display/phosh/mogen-phosh2.c
	@if [ "$(SC_H_OK)" != "1" ]; then \
		echo "ОШИБКА: нет display/phosh/wlr-screencopy-unstable-v1-client-protocol.h." >&2; \
		echo "Сгенерируйте через wayland-scanner из wlr-protocols (см. BUILD-GUIDE §depswlr)." >&2; \
		exit 1; \
	fi
	$(CC_TERM) $(CFLAGS) $(LDFLAGS) -o $@ $< -lwayland-client

# --- образ -------------------------------------------------------------------
# Принимает KERNEL= и MODULES=, пробрасывает в build-boot.sh как
# --kernel/--modules. Без них скрипт берёт значения по умолчанию (raven/...).
boot-img:
	./build/build-boot.sh $(if $(KERNEL),--kernel "$(KERNEL)") $(if $(MODULES),--modules "$(MODULES)")

clean:
	rm -f init/mog1 display/term display/phosh/mogen-phosh display/phosh/mogen-phosh2 display/phosh/mogen-inject
	$(MAKE) -C kernel-mods/wdt_disable clean 2>/dev/null || true
