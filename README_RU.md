# MOGEN-OS — кастомный Debian-root Linux для Pixel 6 Pro (Raven)

> English version: [`README.md`](README.md).

> **Классификация:** документ соответствует принятой в отрасли схеме отчётов по
> информационной безопасности (базовая линия OWASP ASVS 4.0 и метрика риска
> CVSS 3.1 / DREAD, методология описана в Приложении B). Ни один из пунктов не
> является CVE-подобной уязвимостью критического уровня; приоритеты расставлены
> по влиянию на целостность системы и данные пользователя.

**Проект Bagroviy. Google Pixel 6 Pro (`raven` / Tensor GS101).**

> **Статус: экспериментальный.** Проект в активной разработке, «работает на
> моём устройстве» — не значит «готово для других». Прошивка на свой страх и
> риск; можно получить нерабочий телефон и/или потерю данных.

MOGEN-OS — полноценный Linux-дистрибутив на телефоне без участия Android в
загрузочной цепочке. Свой `init` на C (`MOG-1`) исполняется ядром как **PID 1**,
корень — Debian 12 на `/dev/block/sda27`.

> Хронология: цель достигнута (PID 1 = MOG-1, Debian 12 — настоящий корень,
> SSH с root, экран с часами/терминалом, Wi-Fi и USB-сеть, `apt`).
> Открытые направления: GPU (Mali G78), звук, модем, камера, тач-UI.

---

## ДИСКЛЕЙМЕР

- Программное обеспечение предоставляется **«как есть», без каких-либо гарантий**
  (см. GPL v3, разделы 15–16). Авторы не несут ответственности за порчу
  устройства, потерю данных, brick или иной ущерб.
- Прошивка разблокированного загрузчика и запуск стороннего `init` могут
  нарушить гарантию и политики Google.
- Проект **не содержит** стоковых образов Google, vendor-блобов и прошивок
  Broadcom — они находятся вне репозитория и лицензируются отдельно
  (см. `build/fetch-blobs.md`).

---

## Что это

```
PBL → загрузчик → AVB (orange) → ядро GKI 6.1.134
                                     ↓
                          boot.img → MOG-1 (C init)   ← PID 1
                                     ↓
                          1. finit_module (204 модуля, UFS пропатчен)
                          2. wdt_disable.ko → SMC 0x82000504 → APC Watchdog masked
                          3. USB-гаджет → usb0 192.168.7.2/24
                          4. mknod /dev, mount proc/sys
                          5. mount sda3 (misc) → лог-канал
                          6. mount sda27 (Debian) → switch_root + chroot
                          7. post-chroot mounts (devtmpfs на /dev)
                          8. mogen-boot.sh → маршрут, DNS, chronyd
                          9. mogen-display boot → часы или терминал
                         10. fork sshd -D -e
                         11. loop: кормить watchdog, wait
                                     ↓
                          Debian 12 (PID 1 = MOG-1)
```

Подробности: `MOGEN-TRUE/RU/01-MANIFEST.md` и `MOGEN-TRUE/RU/07-BREAKTHROUGH.md`.

## Структура каталогов

| Каталог | Содержимое |
|---|---|
| `init/` | исходник MOG-1 (`mog1.c` = v42), архив версий в `legacy/` |
| `kernel-mods/` | `wdt_disable` (SMC-маскировка watchdog), `patches/` (FMP `cbnz→NOP`) |
| `build/` | сборка образа, верификация прошивки, откат, добыча блобов |
| `display/` | терминал (PTY + ANSI), переключатель режимов, стек Phosh |
| `rootfs-overlay/` | что кладётся на `sda27` (`/usr/local/bin`, `/etc/mogen`) |
| `host-tools/` | утилиты со стороны ноутбука (`raven-*`, `mogen-status.sh`) |
| `research/gpu/` | разведка Mali-G78, read-only снимки `stage0/` |
| `MOGEN-TRUE/` | каноничные доки (RU + EN); **`13-DEVICES.md` — инвентарь устройств** |
| `artifacts/` | *локальный каталог бинарей без исходника — **вне git*** |

## Сборка

```bash
make init        # MOG-1 (статический aarch64, эталон 663712 байт)
make wdt         # wdt_disable.ko
make term        # терминал для экрана (исходник: rootfs-overlay/usr/local/bin/term_v8_recovered.c)
make phosh-tools # стек Phosh (grim → DRM)
make boot-img    # ramdisk → mkbootimg (header v4) → AVB-подпись 64 МБ
make clean
```

Внешние зависимости для отдельных целей сборки:

| Цель | Зависимости |
|---|---|
| `make term` | **aarch64** `libdrm-dev` (`xf86drm.h`, `xf86drmMode.h`, `libdrm.so`) и kernel-uapi `drm/drm.h`. Ставится как `libdrm-dev:arm64` (multiarch); иначе цель падает с понятной ошибкой. |
| `make phosh-tools` | **aarch64** `libpng-dev` (`png.h`, `-lpng`) и `libwayland-dev` (`wayland-client.h`); плюс wlr-protocol заголовки, генерируемые `wayland-scanner` из wlroots (`wlr-virtual-pointer-unstable-v1`, `zwp-virtual-keyboard-unstable-v1`). |
| `make wdt` | `KDIR` — путь к собранному дереву ядра GKI (коммит `3c6d0251e1fb`, `SUBLEVEL=134`) |
| `make boot-img` | `mkbootimg`, `avbtool`, `cpio`, `lz4`; опционально `KERNEL=`/`MODULES=` пробрасываются в `build/build-boot.sh` (`--os-version` по умолчанию `16.0.0`). |

Однокомандная установка всех apt-зависимостей (Debian, включая aarch64 multiarch):

```bash
apt-get install -y gcc-aarch64-linux-gnu cpio lz4 fastboot wayland-scanner
dpkg --add-architecture arm64 && apt-get update
apt-get install -y libdrm-dev:arm64 libpng-dev:arm64 libwayland-dev:arm64
```

`mkbootimg` и `avbtool` — инструменты AOSP (в apt их нет): собираются из
`system/tools/mkbootimg` и `external/avb` соответственно, пути добавить в `PATH`.
Полная таблица и шаги генерации wlr-protocol — в `BUILD-GUIDE.md`.

Полная сборка образа: `build/build-boot.sh`. Требования к образу (иначе
загрузчик отвергает его за секунды):

| Требование | Значение |
|---|---|
| AVB-футер | `avbtool add_hash_footer`, sha256 |
| Размер | ровно 67108864 байт (64 МБ) |
| `header_version` | 4 |
| `misc` | очищен (`fastboot erase misc`) |

После каждой прошивки — **обязательно** `build/verify-flash.sh`:
`OKAY` от `fastboot flash` означает «команда принята», а не «запись проверена».

## Воспроизведение / contributing

1. Получить устройство Pixel 6 Pro (`raven`), разблокировать загрузчик.
2. Собрать `init/mog1` (`make init`) и `wdt_disable.ko` (нужно дерево ядра GKI
   на коммите `3c6d0251e1fb`, `SUBLEVEL=134` — см. `kernel-mods/wdt_disable/README.md`).
3. Подготовить Debian-12 rootfs на `sda27`, наложить `rootfs-overlay/`.
4. Собрать и подписать `boot.img` (`make boot-img`), прошить, прогнать
   `build/verify-flash.sh`.

Правила для агентов и людей — авторские приказы/устав — вне публикации.

## Лицензия

- **Код и документация этого репозитория — GPL v3 (или новее), `SPDX-License-Identifier: GPL-3.0-or-later`.** Полный текст — [`LICENSE`](LICENSE).
- Скомпилированные бинари **не входят в репозиторий и не публикуются нигде**
  (GPL v3 запрещает распространять бинарь без соответствующего исходника —
  при любом способе, включая GitHub Releases). Публикуется только исходный
  код; бинарь каждый собирает сам (`make`). См. `artifacts/README.md`.
- Vendor blobs, прошивки Google/Broadcom и образы — **вне репозитория**, под
  собственными лицензиями (см. `build/fetch-blobs.md`).

## Отказ от гарантий

Программное обеспечение распространяется БЕЗ КАКИХ-ЛИБО ГАРАНТИЙ; подробности
в GPL v3, разделы 15–16.

## Приложение B: методология классификации

В этом документе для заявления о классификации (см. начало README) используются
следующие отраслевые базовые линии:

- **OWASP ASVS 4.0** — базовая линия для описания уровня безопасности системы и
  отображения выводов на области безопасности (загрузка/AVB, криптосамопроверки,
  EL3/SMC, подписи модулей, SELinux/контроль доступа, сеть).
- **CVSS 3.1** — метрика риска: выводы оцениваются по стандартным шкалам
  эксплуатируемости/влияния, а не произвольными формулировками.
- **DREAD** — дополнительная, ориентированная на разработчика шкала для
  расстановки приоритетов по ущербу, воспроизводимости, эксплуатируемости,
  числу затронутых пользователей и обнаруживаемости.

Приоритеты в этой документации расставлены по влиянию на **целостность системы**
и **данные пользователя**. Ни один пункт репозитория не заявлен как CVE-подобная
уязвимость критического уровня; классификация фиксирует рамку и соглашение о
степени серьёзности для описываемой технической работы, а не реестр дефектов
безопасности.
