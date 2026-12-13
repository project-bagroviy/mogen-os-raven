# BUILD-GUIDE — как собрать MOGEN OS из стокового образа (путь Б)

> **Статус воспроизводимости (first-class).**
> [ok] **MOG-1 `fa3a742f…` воспроизводится бит-в-бит**: `init/mog1.c` (метка `v42`,
> буфер `p2[128]`, локальные USB-MAC `a2:87:9b:…`) на **GCC 14.2.0-19** с флагами
> `-Os -static -s` даёт ровно `fa3a742fc22bae87a4652cc87c307872`.
> [!] **Остаётся открытым (физика, не скрыто):**
> 1. Реальное расположение MOG-1 на носителе **УСТАНОВЛЕНО**: MOG-1 в `boot_a` =
>    `/dev/sda13` (md5 `8b8890d6…`), LZ4-initramfs на `0xFC8000`, init побайтово
>    равен живому `/proc/1/exe` (см. `MOGEN-TRUE/RU/12-BACKUPS.md`, заключительная
>    секция). `sda21` = `boot_b`, запасной boot.
> 2. `term_v8.c` утрачен; `term_v8_recovered.c` — реконструкция (~80%), канон.

> Этот репозиторий — **исходники и документация**, а НЕ самособираемый образ.
> Google-блобы (ядро, прошивки, модули) — проприетарные, в git их нет. Ниже —
> пошагово, от стокового factory-образа до нашего `boot.img`, со ссылками на
> документы и пометками «подтверждено железом» / «требует уточнения».

---

## 0. Что у вас должно быть

- Устройство Pixel 6 Pro (Raven), разблокированный загрузчик.
- Хост с `fastboot`, `mkbootimg`, `avbtool`, `cpio`, `lz4`, `aarch64-linux-gnu-gcc`.
- Стоковый factory-образ `raven-factory.zip` (developers.google.com, Android 16).
- Кросстулчейн aarch64 (напр. `aarch64-linux-gnu-gcc`).
- Дерево ядра GKI на коммите `3c6d0251e1fb` (SUBLEVEL=134) — для `make wdt`.

### Полный список внешних зависимостей (одна команда на Debian)

```bash
# --- инструменты сборки/упаковки (native host) ---
apt-get install -y gcc-aarch64-linux-gnu cpio lz4 fastboot wayland-scanner

# --- aarch64 dev-заголовки/библиотеки (multiarch :arm64) ---
dpkg --add-architecture arm64 && apt-get update
apt-get install -y libdrm-dev:arm64 libpng-dev:arm64 libwayland-dev:arm64
```

> `mkbootimg` и `avbtool` — части AOSP, в apt их нет. Ставятся из исходников
> AOSP: `mkbootimg` → `system/tools/mkbootimg`, `avbtool` → `external/avb`
> (Python-скрипт). Пути к уже собранным `mkbootimg`/`avbtool` добавить в `PATH`.

| Инструмент | Зачем | Как установить (Debian/APT) |
|---|---|---|
| `mkbootimg` | собрать boot.img (header v4) | AOSP `system/tools/mkbootimg` (сборка из исходников) |
| `avbtool` | AVB-подпись `add_hash_footer` | AOSP `external/avb` (Python, из исходников) |
| `cpio` | упаковка ramdisk | `apt-get install -y cpio` |
| `lz4` | сжатие ramdisk | `apt-get install -y lz4` |
| `fastboot` | прошивка/верификация | `apt-get install -y fastboot` |
| `gcc-aarch64-linux-gnu` | кросс-компиляция aarch64 | `apt-get install -y gcc-aarch64-linux-gnu` |
| `libdrm-dev:arm64` | `make term` (`xf86drm.h`, `libdrm.so`) | `dpkg --add-architecture arm64; apt-get install -y libdrm-dev:arm64` |
| `libpng-dev:arm64` | `make phosh-tools` (`png.h`, `-lpng`) | `apt-get install -y libpng-dev:arm64` |
| `libwayland-dev:arm64` | `make phosh-tools` (`wayland-client.h`) | `apt-get install -y libwayland-dev:arm64` |
| `wayland-scanner` | генерация wlr-protocol заголовков | `apt-get install -y wayland-scanner` |
| `wlr-protocols` | XML-протоколы wlroots для `mogen-inject` | собрать из `wlroots` (`protocol/wlr-*-protocol.xml`) |

### Генерация wlr-protocol заголовков (для `make phosh-tools`)

`mogen-inject` подключает `wlr-virtual-pointer-unstable-v1-client-protocol.h` и
`zwp-virtual-keyboard-unstable-v1-client-protocol.h`. Эти заголовки в git не
лежат (генерируются), их нужно получить из исходников wlroots:

```bash
# в каталоге исходников wlroots есть protocol/*.xml
WLR=/path/to/wlroots/protocol          # напр. <local>/wlroots/protocol
OUT=display/phosh
wayland-scanner client-header "$WLR/wlr-virtual-pointer-unstable-v1.xml" \
  "$OUT/wlr-virtual-pointer-unstable-v1-client-protocol.h"
wayland-scanner private-code "$WLR/wlr-virtual-pointer-unstable-v1.xml" \
  "$OUT/wlr-virtual-pointer-unstable-v1-protocol.c"
wayland-scanner client-header "$WLR/zwp-virtual-keyboard-unstable-v1.xml" \
  "$OUT/zwp-virtual-keyboard-unstable-v1-client-protocol.h"
wayland-scanner private-code "$WLR/zwp-virtual-keyboard-unstable-v1.xml" \
  "$OUT/zwp-virtual-keyboard-unstable-v1-protocol.c"
```

`zwp-virtual-keyboard-unstable-v1.xml` лежит в `wayland-protocols`
(`unstable/`), пакет `wayland-protocols` ставится как зависимость.
Без этих заголовков `make phosh-tools` останавливается с понятной ошибкой.

---

## 1. Собрать MOG-1 (PID 1)

```bash
make init          # -> init/mog1 (663712 байт, статический aarch64)
```

Из исходника `init/mog1.c` (= метка `v42`; архивная `v76` — в `legacy/`).

> [ok] Бинарь **воспроизводится бит-в-бит**: `init/mog1.c` (метка `v42`) на
> **GCC (Debian 14.2.0-19) 14.2.0** с флагами `-Os -static -s` даёт ровно
> `fa3a742fc22bae87a4652cc87c307872` — совпадает с живой сборкой
> (`/proc/1/exe`). См. `init/MOG1-LIVE-README.md`.

---

## 2. Собрать wdt_disable.ko (обязателен)

```bash
make wdt KDIR=/path/to/gki-kernel-tree   # kernel-mods/wdt_disable/wdt_disable.ko
```

Требует дерево ядра GKI на коммите `3c6d0251e1fb` (SUBLEVEL=134). Модуль
отключает APC-watchdog через EL3 SMC `0x82000504` — без него система
сбрасывается за 60–247 с.

> [!] **CRC / Module.symvers**: на чистом дереве модуль может собраться без
> корректной CRC-таблицы и не загрузиться при `CONFIG_MODVERSIONS=y`. Полный
> `Module.symvers` (3239 строк) лежит в дереве ядра (не в git). Статус этого
> артефакта: **требует уточнения** — см. `kernel-mods/wdt_disable/README.md`.

---

## 3. Собрать терминал (опционально)

```bash
make term          # -> display/term (из term_v8_recovered.c, ~80% логики)
```

Требует **aarch64** `libdrm-dev` (`xf86drm.h`, `xf86drmMode.h`, `libdrm.so`) —
ставить как `libdrm-dev:arm64` (multiarch). Без него `make term` падает с
понятной ошибкой «нет aarch64 libdrm-dev», а не «undefined reference».
**`term_v8_recovered.c` — единственный канон терминала.** Исходник `term_v8.c`
(жил в /tmp) утрачен, но рабочие бинари сохранены на устройстве: `term_final`
(BuildID `27ecf869…`) и `term_v2` (BuildID `8f4dbb84…`) — они остаются источником
для будущего полного восстановления источника; `make term` собирает доступный
канон.

---

## 4. Собрать boot.img

> [!] **Ограничение (честно):** Этот раздел собирает `boot_a`-образ для
> воспроизведения механизма (ramdisk + init + AVB). Расположение MOG-1 на носителе
> **установлено**: `boot_a` = `/dev/sda13` (md5 `8b8890d6…`), LZ4-initramfs на
> `0xFC8000` (см. `MOGEN-TRUE/RU/12-BACKUPS.md` и `06-PID1-PATH.md`); `sda21` —
> это `boot_b` (запасной).

```bash
make boot-img \
  KERNEL=/path/to/raven/unpacked/boot/kernel \
  MODULES=/path/to/raven/out/lib/modules
```

Либо напрямую:
`./build/build-boot.sh --kernel <kernel> --modules <moddir> [--os-version <A.B.C>]`.

`make boot-img` пробрасывает `KERNEL=`/`MODULES=` в скрипт как
`--kernel`/`--modules`. Значение по умолчанию `--os-version` — `16.0.0`
(Android 16, стоковый Raven); переопределяется флагом `--os-version`.

Скрипт делает: ramdisk (init + wdt_disable.ko + term + модули) → cpio+lz4 →
`mkbootimg` (header v4, страница 4096) → `avbtool add_hash_footer` (sha256, ровно
64 МБ).

**Что нужно добыть заранее (это Google-блобы, в git их нет):**
- `kernel` — распакованный стоковый (из factory-образа).
- `lib/modules/` — 204 модуля + `modules.load` (из vendor_dlkm + vendor;
  `modules.load` восстанавливается по §4.1: с устройства или
  `./build/gen-modules-load.sh`).
- `wdt_disable.ko` — п. 2 (наш модуль).

Процедура добычи модулей/прошивок из `super` — см. `build/fetch-blobs.md`.
Процедура распаковки factory-образа (payload.bin) — стандартная `payload-dumper`.

> **`modules.load` (204 модуля) — снят с устройства и лежит в git**
> (`build/modules.load.device`, снято 2026-12-13 с живого boot_a=sda13).
> Это текстовый список имён (по одному basename на строку, `mog1.c` читает
> как `/lib/modules/<имя>.ko`, грузит через `finit_module()` в 6 проходов).
> Если нужен альтернативный источник — §4.1 (генератор/съём с устройства).

### 4.1. Как восстановить `modules.load` (204 модуля)

Два способа — **желательно с живого устройства (точный порядок)**, иначе —
генератор (алфавитный порядок, порядок загрузки не сохраняется).

**A. С живого устройства (точный, bit-identical):**

```bash
# устройство достижимо по SSH (usb0 192.168.7.2), ключ ~/.ssh/mogged_key
ssh -i ~/.ssh/mogged_key root@192.168.7.2 \
  'cat /lib/modules/*/modules.load' > raven/out/lib/modules/modules.load
wc -l raven/out/lib/modules/modules.load   # ожидаемо 204
```

**B. Из стокового ramdisk / vendor_dlkm (без сети):**

1. Распаковать стоковый factory-образ (`payload-dumper`) и/или `super`
   (`build/fetch-blobs.md`) — получить каталог `.ko` (328 модулей в
   `vendor_dlkm` + прочие из `vendor`).
2. Сгенерировать список из каталога `.ko`:

   ```bash
   ./build/gen-modules-load.sh raven/out/lib/modules \
        raven/out/lib/modules/modules.load
   ```

3. Проверить счётчик: скрипт ожидает `204` модуля (стоковый Raven) и печатает
   `ВНИМАНИЕ`, если их иное число. При несовпадении — сравнить со стоковым
   `modules.load` (способ A), не досочинять.

> [!] **Ограничение порядка (честно):** `modules.load` задаёт порядок загрузки
> (`mog1.c` пытается модули в порядке строк). Скрипт даёт посимвольный
> (алфавитный) порядок и НЕ воспроизводит стоковую последовательность
> (`rfkill → cfg80211 → bcmdhd4389` и т.п.). Для полного bit-identical
> воспроизведения boot.img берите стоковый `modules.load` с устройства (способ A);
> генератор — запасной путь, когда порядок не критичен
> (`mog1.c` делает 6 проходов и переживает смену порядка).
> См. также `init/README.md` (таблица «Модули») и `build/fetch-blobs.md`.

---

## 5. Прошивка и верификация

```bash
fastboot flash boot_a <образ>            # слот A
./build/verify-flash.sh boot_a <образ>   # НЕ доверять "OKAY"
```

Откат к стоку — `./build/rollback.sh --confirm` (блокирует при несовпадении md5).

---

## 6. Что в git НЕ входит (и почему)

| Артефакт | Причина |
|---|---|
| Ядро Google (`kernel`), прошивки, 204 модуля | проприетарные (Google/Broadcom) |
| `init/mog1-live-fa3a742f` (бинарь) | бинарь — распространяется с исходником `init/mog1.c` (GPL) |
| `term_final`, `mogen-*` готовые ELF | исходники есть/восстанавливаются; бинари в git не кладутся |
| `raven/` (распакованный factory) | артефакт распаковки, локально |

---

## 7. Соответствие документов

Полная техническая документация — `MOGEN-TRUE/RU/` (рус.) и `MOGEN-TRUE/EN/` (англ.). Ключевые: `01-MANIFEST` (обзор),
`09-GPU` (GPU-стек), `12-BACKUPS` (разделы и md5), `08-CONSOLE` (терминал).
