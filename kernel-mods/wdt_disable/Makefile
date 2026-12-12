# SPDX-License-Identifier: GPL-2.0-or-later
obj-m := wdt_disable.o

# KDIR — путь к собранному дереву ядра GKI (коммит 3c6d0251e1fb, SUBLEVEL=134).
# Задать при вызове:  make KDIR=/path/to/kernel-tree
KDIR ?=

PWD := $(shell pwd)

all:
ifndef KDIR
	$(error "Задайте KDIR — путь к дереву ядра GKI (см. README.md)")
endif
	$(MAKE) -C $(KDIR) M=$(PWD) modules
