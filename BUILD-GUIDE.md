# BUILD-GUIDE — как собрать MOGEN OS из стокового образа (путь Б)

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

Установка тулов (Debian):

```bash
apt-get install -y gcc-aarch64-linux-gnu cpio lz4 fastboot
# mkbootimg и avbtool — из AOSP (system/tools/mkbootimg, external/avb)
```

---

## 1. Собрать MOG-1 (PID 1)

```bash
make init          # -> init/mog1 (663712 байт, статический aarch64)
```

Из исходника `init/mog1.c` (= `init/legacy/mog1_v76.c`).

> ⚠️ **md5 НЕ воспроизводится** между сборками (встраиваются пути/время). Размер
> стабилен (663 712 Б), но биты различаются от одного тулчейна к другому. Если
> нужен бит-в-бит эталон — брать снапшот `init/mog1-live-fa3a742f` (снят с
> `/proc/1/exe` рабочего устройства), но в git он не входит (см. ниже §6).

---

## 2. Собрать wdt_disable.ko (обязателен)

```bash
make wdt KDIR=/path/to/gki-kernel-tree   # kernel-mods/wdt_disable/wdt_disable.ko
```

Требует дерево ядра GKI на коммите `3c6d0251e1fb` (SUBLEVEL=134). Модуль
отключает APC-watchdog через EL3 SMC `0x82000504` — без него система
сбрасывается за 60–247 с.

> ⚠️ **CRC / Module.symvers**: на чистом дереве модуль может собраться без
> корректной CRC-таблицы и не загрузиться при `CONFIG_MODVERSIONS=y`. Полный
> `Module.symvers` (3239 строк) лежит в дереве ядра (не в git). Статус этого
> артефакта: **требует уточнения** — см. `kernel-mods/wdt_disable/README.md`.

---

## 3. Собрать терминал (опционально)

```bash
make term          # -> display/term (из term_v8_recovered.c, ~80% логики)
```

Требует `libdrm-dev` (заголовки `xf86drm.h`, `drm/drm.h`). Исходник `term_v8.c`
утрачен (жил в /tmp); `term_v8_recovered.c` — реконструкция ~80% функционала.
Точный «эталонный» бинарь не воспроизводится — используйте реконструкцию.

---

## 4. Собрать boot.img

```bash
make boot-img \
  KERNEL=/path/to/raven/unpacked/boot/kernel \
  MODULES=/path/to/raven/out/lib/modules
```

Либо напрямую: `./build/build-boot.sh --kernel <kernel> --modules <moddir>`.

Скрипт делает: ramdisk (init + wdt_disable.ko + term + модули) → cpio+lz4 →
`mkbootimg` (header v4, страница 4096) → `avbtool add_hash_footer` (sha256, ровно
64 МБ).

**Что нужно добыть заранее (это Google-блобы, в git их нет):**
- `kernel` — распакованный стоковый (из factory-образа).
- `lib/modules/` — 204 модуля + `modules.load` (из vendor_dlkm + vendor).
- `wdt_disable.ko` — п. 2 (наш модуль).

Процедура добычи модулей/прошивок из `super` — см. `build/fetch-blobs.md`.
Процедура распаковки factory-образа (payload.bin) — стандартная `payload-dumper`.

> ⚠️ **НЕ подтверждено железом**: полный список `modules.load` (204 модуля) в
> git отсутствует; он берётся из стокового ramdisk. Точную процедуру
> восстановления этого файла уточнить (см. `docs/current/RU/01-MANIFEST.md` §модули).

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

Полная техническая история — `MOGEN-TRUE/RU/` и `docs/current/RU/` (рус.) /
`MOGEN-TRUE/EN/` и `docs/current/EN/` (англ.). Ключевые: `01-MANIFEST` (обзор),
`09-GPU` (GPU-стек), `12-BACKUPS` (разделы и md5), `08-CONSOLE` (терминал).
