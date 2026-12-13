# BOOT-MAP — карта запуска MOGEN OS с нуля (от заводского образа)

> Целевое состояние: привести Pixel 6 Pro (Raven) к ТЕКУЩЕМУ рабочему состоянию —
> Debian-root (sda27), MOG-1 как PID 1, терминал/Phosh поверх Vulkan.
> Критерий успеха: после `flash-all` заводской прошивки и полного сброса, выполнив
> эту карту, получить то же состояние (PID1=init=MOG-1, md5 `fa3a742f…`).
>
> **Статус:** карта покрывает весь путь. Источник initramfs с MOG-1 **установлен**
> (см. §7): MOG-1 в `boot_a` = `/dev/sda13` (LZ4-initramfs на `0xFC8000`).

---

## 0. Исходное «нулевое» состояние (что сейчас на устройстве)

Сверено dd + md5 (2026-12-13):

| Раздел | Устройство | md5 | Содержимое |
|---|---|---|---|
| boot_a | sda13 | `8b8890d6…` | **MOG-1** (LZ4-initramfs на 0xFC8000, init fa3a742f) |
| boot_b (запасной) | sda21 | `785e52a6…` | сток Google Android 16 + KernelSU (ksuinit) |
| vendor_boot_a | sda19 | `a17cbe84…` | сток VNDRBOOT v4 |
| vendor_boot_b | sda11 | сток | VNDRBOOT |
| dtbo_a/b | sda10/sda18 | `2874a82a…` | сток dtbo |
| boot_b | sda17 | `25fab419…` | 1 МБ, v3, без ramdisk |
| Debian root | sda27 | — | ext4, ~109 ГБ, текущий рут |
| boot_b (64МБ) | sda1 | `154143ab…` | стёрт (все нули) |

> **Про три «boot_b» (нумерация по РАЗМЕРУ, не по partlabel):** у Raven/GKI три
> раздела носят схожую партицию-роль, и partlabel путает — ориентируемся на размер
> и содержимое: `sda21` = 64 МБ KernelSU (ksuinit, живой запасной boot_b);
> `sda17` = 1 МБ header v3 без ramdisk (заголовочный boot_b); `sda1` = 64 МБ, стёрт
> (все нули). md5 в таблице относятся к каждой строке соответственно.

**Живой PID 1** = `/init` = MOG-1, md5 `fa3a742fc22bae87a4652cc87c307872` (663 712 Б),
BuildID `23ff79cf…`, тулчейн GCC 14.2.0-19. bootconfig: `mode=recovery`, `slot_a`,
`root=/dev/ram0`.

---

## 1. Исходники и сборка (воспроизводимо)

MOG-1 собирается из `init/mog1.c` бит-в-бит:

```bash
aarch64-linux-gnu-gcc -Os -static -s -o init/mog1 init/mog1.c
md5sum init/mog1   # => fa3a742fc22bae87a4652cc87c307872  (663712 байт)
```

Тулчейн: `aarch64-linux-gnu-gcc (Debian 14.2.0-19) 14.2.0`. Флаги ровно `-Os -static -s`.
НЕ менять: буфер `p2[128]`, метку `v42`, USB-MAC `a2:87:9b…/02` — иначе md5 сломается.

Прочие компоненты:
- `make wdt KDIR=<gki-6.1.134>` → `wdt_disable.ko` (маскировка watchdog через SMC 0x82000504).
- `make term` → `display/term` (нужен aarch64 `libdrm-dev`).
- `make keys` → `host-tools/mogen-keys`.

---

## 2. Debian root (sda27)

Это основная система. Содержимое кладётся через `rootfs-overlay/` + пакеты.
Раздел НЕ трогается прошивкой boot-образов (отдельный UFS-раздел 118 ГБ).

Физически: `mkfs.ext4` на sda27, распаковать rootfs, скопировать `/usr/local/bin/mogen-*`,
терминал, Phosh. См. `rootfs-overlay/` и `01-MANIFEST.md` §«Debian».

---

## 3. Boot-цепочка (что ИЗВЕСТНО и подтверждено)

```
bootloader (ABL, slot_a, recovery-режим)
  → ядро 6.1.134-android14-11-g66e758f7d0c0
  → initramfs: /init = MOG-1 (fa3a742f)
  → switch_root в Debian (/dev/sda27)
  → /sbin/init (systemd)
  → mogen-boot.sh (chroot/доводка Debian)
  → mogen-display boot (Vulkan/Phosh)
```

`root=/dev/ram0` в bootconfig; initramfs распаковывается ядром (CONFIG_BLK_DEV_INITRD=y),
НО CONFIG_INITRAMFS_SOURCE="" (не вшит в ядро).

---

## 4. Что делает MOG-1 (после старта PID 1)

Из `init/mog1.c` (v42) и строк живого бинаря:
1. SMC-маскирует APC watchdog (`0x82000504`) — без этого сброс за 60–247 с.
2. Монтирует sda27 (Debian) в `/newroot`.
3. `switch_root` → запускает `/sbin/init` (systemd) в Debian.
4. Запускает `/usr/local/bin/mogen-boot.sh` → `mogen-display boot` (терминал/Phosh).
5. Поднимает USB-gadget ECM (`18d1:4ee7`, IP 192.168.7.2), ssH.

---

## 5. Полный путь восстановления с нуля

### Шаг A — полный сброс через заводской `flash-all.sh`
```bash
# Google factory-image raven (Android 16 BP3A.250905.014), распаковать и:
./flash-all.sh          # ПОЛНАЯ заводская прошивка: bootloader/radio + все разделы.
                        # Переводит устройство к стоковому Android. Стирает ВСЁ,
                        # включая Debian root (sda27). Восстановление sda27 — шаг B.
```
> Это и есть контрольная «нулевая точка»: после `flash-all.sh` устройство = 100 %
> заводской Google. Вся карта ниже — путь от этого нуля к текущему рабочему MOGEN.

### Шаг B — подготовить Debian root (sda27)
- Создать/записать ext4-раздел sda27 (~118 ГБ), залить Debian rootfs + overlay + модены.

### Шаг C — собрать и разместить MOG-1
- Собрать `init/mog1` (md5 fa3a742f), `wdt_disable.ko`, `term`.
- Разместить их в initramfs (см. §6).

### Шаг D — собрать boot-образ и прошить
По `build/build-boot.sh`: ramdisk(init + wdt + term + 204 модуля) → cpio+lz4 → mkbootimg
(header v4) → avbtool → `fastboot flash boot_a`.

> **Источник initramfs установлен:** §D описывает канон упаковки. На живом устройстве MOG-1
> грузится из `boot_a` = `/dev/sda13` (LZ4-initramfs на `0xFC8000`), что совпадает
> с каноном §6. Собранный здесь boot_a воспроизводит рабочую конфигурацию.

### Шаг E — проверить критерий успеха
```bash
md5sum /proc/1/exe   # => fa3a742fc22bae87a4652cc87c307872
cat /proc/1/comm     # => init
mount | grep sda27   # => ext4 rw
```

---

## 6. Сборка initramfs (детально)

По `build/build-boot.sh`:
1. `/init` = собранный `init/mog1` (fa3a742f).
2. `/wdt_disable.ko` — обязателен.
3. `/term_final` — терминал (или пропустить).
4. `lib/modules/*.ko` (204 шт) + `modules.load` — из vendor_dlkm + vendor.
5. `cpio -H newc` → `lz4 -l -12` → ramdisk.lz4.
6. `mkbootimg --header_version 4 --pagesize 4096 --os_version 16.0.0`.
7. `avbtool add_hash_footer --partition_name boot --hash sha256`.

---

## 7. Источник initramfs (boot_a = /dev/sda13)

Все boot-образы вскрыты; источник MOG-1 установлен и подтверждён побайтово
(cmp = IDENTICAL): **`boot_a` = `/dev/sda13`** (64 МБ, major 8, LUN0) — boot-образ
«ANDROID!» header v4, md5 `8b8890d6…`, LZ4-сжатый initramfs на `0xFC8000`.
Распакованный init побайтово равен живому `/proc/1/exe` (MOG-1, `fa3a742f…`).

`sda21` — это `boot_b` / запасной boot (KernelSU ksuinit, md5 `785e52a6…`),
а не активный `boot_a`.

**Факт на 2026-12-13:** §5 (восстановление с нуля) даёт boot-образ с MOG-1, который
соответствует живому механизму загрузки из `sda13` (`boot_a`). Цепочка восстановления
полная и воспроизводимая.

---

## 8. Критерий «вернули то же состояние» (для валидации)

| Пункт | Ожидание |
|---|---|
| PID1 | `/init`, md5 `fa3a742f…` |
| Root | `/dev/sda27` ext4 rw |
| Ядро | `6.1.134-android14` |
| bootconfig | `root=/dev/ram0`, `mode=recovery` |
| USB | `18d1:4ee7`, IP 192.168.7.2 |
| Терминал/Phosh | `mogen-display boot`, рендер Vulkan |

---

*Карта — полная, состояние на 2026-12-13. Источник initramfs (§7) закрыт:
MOG-1 в `boot_a` = `/dev/sda13`.*

*обновлено 2026-12-13*
