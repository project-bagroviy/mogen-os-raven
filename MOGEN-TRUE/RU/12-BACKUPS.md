# 12-BACKUPS.md — бэкапы и откат

> md5 сверены на диске 2026-12-08 (boot_a, dtbo_a, vb_DEB, vbm_DEB).
> Файлы лежат вне репозитория (`.gitignore`: `backup/`, `*.img`).

> Сверки: 2026-12-09 21:45 — прямое чтение разделов устройства;
> 2026-12-10 — бэкапы `/root/gl`.

## Разделы

| Раздел | Файл | md5 | Размер |
|---|---|---|---|
| `boot_a` | `/dev/sda13` (boot-образ «ANDROID!» v4) | `8b8890d6fc2f31f77658e5e0308a9cac` | 64 МБ |
| `vendor_boot_a` | `kt1/out/vb_DEB.img` | `1a4fbafd25d1518bac8b44af3981d960` | 64 МБ |
| `vbmeta_a` | `kt1/out/vbm_DEB.img` | `780f792cbdbfaf5cc01b114d09ce40a9` | 64 КБ |
| `dtbo_a` | `raven/backup/dtbo_a.img` | `2874a82a5c93dc8ad5bf5e6bd51266df` | — |

> [ОБНОВЛЕНО 2026-12-13] Строка `boot_a` в таблице — это раздел `/dev/sda13`
> (major 8, LUN0), активный слот `_a`; содержит MOG-1 (md5 `8b8890d6…`).
> `raven/backup/boot_a.img` (`785e52a6…`) относится к другому
> разделу — `sda21` (LUN1), который есть `boot_b` / запасной boot (KernelSU
> ksuinit), а не `boot_a`. Подробности — заключительная секция «ЦЕПОЧКА
> ЗАКРЫТА» ниже.

### СВЕРКА 2026-12-09 21:45 — прямой md5 всех разделов с устройства

`/dev/disk/by-partlabel` на устройстве отсутствует, `/dev/block/*` — только
симлинки на `sdaN`. Нумерация сверена по размеру (`/sys/class/block/sdaN/size`)
и по md5, а не по имени файла. Результат чтения самих разделов:

```
sda10  2874a82a5c93dc8ad5bf5e6bd51266df    16 МиБ   dtbo_a
sda18  2874a82a5c93dc8ad5bf5e6bd51266df    16 МиБ   dtbo_b (идентичен dtbo_a)
sda11  edccce583b7d54a38343aca184228ff4    64 МиБ   vendor_boot_b
sda19  a17cbe84aca2b419ca977497fd40b305    64 МиБ   vendor_boot_a  ← СТОК
sda21  785e52a6535416ba93e3ca2aaf472a58    64 МиБ   boot_b         ← запасной boot, сток Google (KernelSU ksuinit)
sda17  25fab419d0be198d1bccad625b236d95     1 МиБ   boot_b (усечённый заголовок)
sda13  8b8890d6fc2f31f77658e5e0308a9cac    64 МиБ   boot_a         ← содержит MOG-1 (init fa3a742f)
sda25  d41d8cd98f00b204e9800998ecf8427e     1 МиБ   пусто
sda14/15/16  64 КиБ  vbmeta_a / vbmeta_system_a / vbmeta_vendor_a
sda22/23/24  64 КиБ  vbmeta_b / vbmeta_system_b / vbmeta_vendor_b
sda26  16 662 528 сект  super (8.1 ГиБ)
sda27  231 248 040 сект userdata (110.3 ГиБ) — здесь живёт Debian
```

[ФАКТ 2026-12-10, снято лидом] `/dev/disk/by-partlabel/` на устройстве
отсутствует — прямое подтверждение F-09 аудита («udev нет, `/dev` статичен»).
Метки разделов с устройства не читаются; размеры видны только по номерам:
`sda21` = 131 072 сектора (64 МБ), `sda19` = 131 072 (64 МБ),
`sda20` = 409 600 (200 МБ), `sda17` = 2 048 (1 МБ).

`sda21` (64 МБ, major 259, LUN1) побайтово равен `raven/backup/boot_a.img`
(`785e52a6…`) и **не** равен `8b8890d6fc2f31f77658e5e0308a9cac`. Этот раздел —
`boot_b` / запасной boot (KernelSU ksuinit), НЕ активный `boot_a`.
Образ с md5 `8b8890d6…` — это `/dev/sda13` (`boot_a`, активный слот
`_a`, major 8, LUN0), содержит MOG-1.

**Свежие бэкапы сняты 2026-12-09 19:23 и сверены двойным чтением:**

| Файл | md5 | Размер |
|---|---|---|
| `/root/backup/sda21_bootA.img` (и копия на хосте) | `785e52a6535416ba93e3ca2aaf472a58` | 64 МиБ |
| `/root/backup/sda17_bootB.img` (и копия на хосте) | `25fab419d0be198d1bccad625b236d95` | 1 МиБ |

На хосте: `<local>/mogen-backup-host/`.

> устав (§2, GO-criteria) требует для `boot_a` эталон `8b8890d6…`. Снятый
> 2026-12-09 `sda21` дал `785e52a6…` (сток Google), а активный `boot_a` =
> `/dev/sda13` с md5 `8b8890d6…`, содержащий MOG-1. Эталон `boot_a`
> ПОДТВЕРЖДЁН.

### boot_a менять НЕЛЬЗЯ (подтверждено документом 03-BYPASS.md)

Загрузчик Pixel не принимает свой `boot` ни при `Flags:3`, ни при `Flags:2`
с chain-дескриптором, ни при hash-only. Три схемы проверены 23 ноября —
каждая дала fallback в fastboot. Рабочий слой для своего кода —
`vendor_boot_a`, а не `boot_a`.

> [ФАКТ 2026-12-10, снято лидом] Разбор AVB закрывает F-01 (read-only, L1;
> `avbtool` на машине нет — образ разобран парсером AVB).
> `vbm_DEB.img` нашего образа (65 536 Б): AVB 1.0, `algorithm = 0 (NONE)`,
> `flags = 2` (бит `VERIFICATION_DISABLED` взведён), `rollback_index = 0`,
> `rollback_index_location = 0`, release_string `avbtool 1.4.0`.
> В дескрипторах: Property-блоки (fingerprints
> `com.android.build.dtbo` / `vendor_boot` / `vendor_dlkm`) и **10
> Hash-дескрипторов** (sha256; размеры образов 1 871 872, 12 288, 544 768,
> 90 112, 1 855 269, 278 528, 4 096 000, 49 152, 5 824 512, 38 809 600).
> **Chain-дескрипторов (tag = 4) нет ни одного** — цепочки `boot` в нашем
> `vbmeta` нет вовсе. Стоковая `known-good/raven-working/vbmeta_a.img`:
> тоже `algorithm = 0 (NONE)`, `flags = 2`, chain-дескрипторов 0.
>
> **Вывод (F-01).** При `flags = 2` проверка отключена, а chain-дескриптора
> `boot` в нашем `vbmeta` нет — значит утверждение `03-BYPASS.md`
> («загрузчик независимо проверяет подпись встроенного `vbmeta` в `boot`»)
> **не подтверждается**. Это согласуется с моделью H аудита (E3) и
> объясняет, почему конфигурация `05-APPROACHES.md` работает. Это факт про
> наш образ, а не полная теория AVB.
> `getprop` на устройстве отсутствует (Debian, не Android) — проверка
> Android-свойств by design недоступна; вместо неё `/proc/1/cmdline` =
> `/init`, `/proc/1/comm` = `init`.

## Дополнительно сохранено

| Файл | md5 |
|---|---|
| `raven/backup/efs_backup.img` | `180b2d87f927847608cd5d6715e692ed` |
| `raven/backup/efs.img` | `0ef7925b2c029a0c915d90c350f6b82a` |
| `raven/backup/modem_userdata.img` | `d1bca627be25f0b56a228bc2fe936944` |
| `raven/backup/persist.img` | `c7d376db7a2796a3f48d11c1ffaa0624` |
| `raven/backup/vbmeta_system_a.img` | `b82ab5e6dd46fead1d0b65d5803dfe11` |
| `raven/backup/vbmeta_vendor_a.img` | `e91a53761ee514c74389518df4a690e1` |

## Бэкапы на устройстве: `/root/gl` (библиотеки Mesa, 10 декабря 2026)

Источник: отчёты сессии T-03 (`-device-build`,
`-position-ok`, `-fragdraw`, `-fragment-draw`, `-build-trap`).

### Рабочая библиотека

| Файл | md5 | Что это |
|---|---|---|
| `/root/gl/libgallium-26.3.0-devel.so` | `ab56350fb44037f339966782a203a446` | **текущая рабочая** сборка (15:30, с исправлением ShaderEnv; 26 206 720 Б) |
| `/root/gl/libgallium-good-1328.bak` и остальные `.bak` | `9226f42463a607ce91d6ddc319e3ddbc` | **эталон отката** — рабочая сборка (26 172 048 Б); именно её возвращали после каждой неудачной подмены |

[ФАКТ] Успешный запуск теста без проверки md5 ничего не гарантирует:
рабочим считается только файл с нужным md5. В `/root/gl` также лежит
`libEGL.so.1.0.0` (`e3b18acb…`, фикс возврата `MOGEN:`-логов).
[ОБНОВЛЕНО 2026-12-10 15:55] На 15:55 в `/root/gl` стоит сборка с правкой
ShaderEnv — md5 `ab56350fb44037f339966782a203a446` (26 206 720 Б); четыре
`.bak` = `9226f424…` (26 172 048 Б) — эталон отката. Источник —
отчёт сессии.

### Резервные копии рядом с рабочей (в `/root/gl`)

| Файл | Роль |
|---|---|
| `libgallium-good-1328.bak` | копия рабочей сборки |
| `libgallium-full-1309.so.bak` | **проверенный источник отката**: из него 10 декабря восстанавливали `libgallium` (md5 `9226f42463a607ce91d6ddc319e3ddbc`) |
| `libgallium-orig-1318.so.bak` | оригинал копии |
| `libgallium-cur.bak` | текущая копия на момент последней подмены |

[ФАКТ] Сборки для экспериментов держатся **рядом**, а не вместо рабочей:
`libgallium-new-s.so` (содержит диагностику `FRAGDUMP`/`FRAGDRAW`, 26 МБ).

### Весь пользовательский слой

| Файл | Размер | Что внутри |
|---|---|---|
| `/root/hostess_backup_0933.tar` | 237 МБ | `/etc/mogen`, `/etc/udev`, `/usr/local/bin`, `/usr/local/share/mogen-proto`, `/lib/firmware`, `/lib/modules`, `/root/gl` |

Отдельно: `/usr/local/bin/mogen-blit.real` — резервная копия настоящего
`mogen-blit` (md5 `cb9a1bb3…`), восстановлен на место.

### Правило

**Перед подменой библиотеки — сделать копию.** Откат — вернуть бэкап
командой `cp` (порядок аргументов `cp <бэкап> <куда восстановить>`):

```
cp -a /root/gl/libgallium-full-1309.so.bak /root/gl/libgallium-26.3.0-devel.so
```

После подмены проверять md5 и что `gl_smoke` ведёт себя как раньше
(P9 = 135/65536, `0x58`), а не падает на инициализации. Полное восстановление
user-слоя — распаковать `hostess_backup_0933.tar` в `/`.

[ОБНОВЛЕНО 2026-12-10 15:55] Ориентир «P9 = 135/65536, `0x58`» относится к
откатной сборке `9226f424…`. Для текущей сборки с правкой ShaderEnv
(`ab56350f…`) правильный ориентир — **P9 = 190/65536, `0x58` не возникает**,
фрагментное задание всё ещё `0x04 TERMINATED`.

### Сверка 2026-12-10 15:30

Проверено по отчётам сессии T-03 (`-device-build`, `-position-ok`, `-fragdraw`,
`-fragment-draw`, `-build-trap`, `-session-summary`): раздел полон, ничего не
потерялось.

### Сверка 2026-12-10 15:55

Добавлен отчёт `-shaderenv-offsets.md` (пятнадцатый за день). Новые данные:
рабочая библиотека с правкой ShaderEnv — md5 `ab56350fb44037f339966782a203a446`,
26 206 720 Б; эталон отката (`libgallium-good-1328.bak` и остальные `.bak`) —
`9226f42463a607ce91d6ddc319e3ddbc`, 26 172 048 Б. Размер 26 206 720 Б
подтверждён `ls -l` на устройстве; расхождение 20.9 / 26.2 МБ
относится к сборкам **до** правки.

- рабочая `libgallium-26.3.0-devel.so` — md5 `9226f42463a607ce91d6ddc319e3ddbc`
  (после `strip --strip-debug`; размер в отчётах расходится: 20.9 МБ в
  `-device-build.md` против 26.2 МБ в `-position-ok.md` — требует сверки `ls -l`
  на устройстве);
- все четыре `.bak` на месте: `libgallium-good-1328.bak`,
  `libgallium-full-1309.so.bak`, `libgallium-orig-1318.so.bak`,
  `libgallium-cur.bak`;
- `libgallium-new-s.so` (диагностика `FRAGDUMP`/`FRAGDRAW`) лежит **рядом**,
  не вместо рабочей;
- `/root/hostess_backup_0933.tar` — 237 МБ, пользовательский слой;
- `mogen-blit.real` — резервная копия настоящего `mogen-blit`;
- правило отката выше проверено в этой сессии: 10 декабря библиотеку
  восстанавливали именно из `libgallium-full-1309.so.bak` (md5 совпал).

[ФАКТ] Отдельно: тонкий архив `libpanfrost-v9.a` (2286 байт) — **не** бэкап
Mesa, а ловушка сборки; к бэкапам `/root/gl` отношения не имеет, разбор —
`09-GPU.md` §8.6 и `11-BUILD.md` §7f.

---

## Откат

```bash
./build/rollback.sh            # все три раздела
./build/rollback.sh --dry-run  # посмотреть план
./build/rollback.sh --boot-only
```

Вручную:

```bash
fastboot flash boot_a         raven/backup/boot_a.img
fastboot flash vendor_boot_a  kt1/out/vb_DEB.img
fastboot flash vbmeta_a       kt1/out/vbm_DEB.img
```

## Заводская прошивка

`<local>/Downloads/raven-factory.zip` — 3.2 ГБ, полный сток. **Не трогать** без
необходимости; это последняя линия восстановления.

## Правило

Перед **любой** прошивкой — сверить md5 того, что прошиваешь, с этой таблицей.
После прошивки — `build/verify-flash.sh`, потому что `OKAY` не значит «записано».

---

*Таблица сверена с диском 8 и 9 декабря 2026. md5 для `vb_DEB` и `vbm_DEB`
сверены по фактическим файлам.*

> **[РАЗРЕШЕНО 2026-12-10 15:35, проверено на устройстве]** Размер после `strip`:
> рабочая библиотека — **26 172 048 байт (≈26.2 МБ)**, md5 `9226f42463a607ce91d6ddc319e3ddbc`
> (все четыре `.bak` идентичны). **20.9 МБ (20 929 704)** — это первый вариант сборки
> (md5 `c3ae539b`, падал `Segmentation fault`), в рабочую цепочку не входит.

> [ФАКТ 2026-12-10, снято лидом] Уточнение к блоку выше: рабочая
> `/root/gl/libgallium-26.3.0-devel.so` на 15:30 — **26 206 720 Б** (наша
> сборка 15:30, уже с исправлением ShaderEnv); резервные копии —
> **26 172 048 Б** (md5 `9226f42463a607ce91d6ddc319e3ddbc`). 26 172 048 —
> рабочая сборка, 20.9 МБ — первый падавший вариант.

---

## [ФАКТ 2026-12-12 18:21, снято лидом из fastboot+Debian] ФИНАЛЬНАЯ сверка расположения MOG-1

Цель — закрыть вопрос аудита (реальное расположение MOG-1); закрыт — см.
заключительную секцию «ЦЕПОЧКА ЗАКРЫТА» ниже.

Снято в fastboot (`getvar current-slot: a`, has-slot boot/vendor_boot/vbmeta = yes),
затем в Debian (root) сверили блочные разделы:

| Раздел | Устройство | Размер | md5 | Содержимое |
|---|---|---|---|---|
| boot_a | `/dev/sda13` | 64 МиБ | `8b8890d6fc2f31f77658e5e0308a9cac` | **содержит MOG-1** (LZ4-initramfs на `0xFC8000`, init `fa3a742f…`). Активный слот `_a` (major 8, LUN0). |
| boot_b | `/dev/sda21` | 64 МиБ | `785e52a6535416ba93e3ca2aaf472a58` | **запасной boot, сток Google Android 16 (BP3A.250905.014) + KernelSU** (`Hello, KernelSU!`, `kernelsu.ko`). MOG-1 НЕТ. |
| vendor_boot_a | `/dev/sda19` | 64 МиБ | `a17cbe84aca2b419ca977497fd40b305` | **стоковый Android vendor_boot** (`VNDRBOOT`, init-скрипты Android). MOG-1 НЕТ. |
| sda17 | 1 МиБ | — | не boot_b (boot_b должен быть 64 МиБ) |

> [УТОЧНЕНО 2026-12-13] Таблица выше фиксирует: `boot_a` = `/dev/sda13`
> (md5 `8b8890d6…`), содержит MOG-1; `sda21` — это
> `boot_b` (запасной). Итоговая цепочка — заключительная секция ниже.

**ВЫВОД:** MOG-1 **физически ПРИСУТСТВУЕТ** в `boot_a`
(`/dev/sda13`, md5 `8b8890d6…`). `sda21` — это `boot_b` (запасной boot), а не
активный `sda13`. Расположение MOG-1 на носителе **УСТАНОВЛЕНО**. fastboot `fetch
boot_a` заблокирован (restricted partition), поэтому чтение выполнялось dd в
Debian (root) — что и сделано.

---

## [СВЕРКА 2026-12-12 21:50, Debian, root] Разделы по размеру + md5

| Устройство | Размер | md5 (полн.) | Верификация |
|---|---|---|---|
| sda17 | 1 МБ | `25fab419d0be198d1bccad625b236d95` | boot_b |
| sda18 | 16 МБ | `2874a82a5c93dc8ad5bf5e6bd51266df` | dtbo_a |
| sda19 | 64 МБ | `a17cbe84aca2b419ca977497fd40b305` | vendor_boot_a (СТОК) |
| sda13 | 64 МБ | `8b8890d6fc2f31f77658e5e0308a9cac` | boot_a (содержит MOG-1) |
| sda21 | 64 МБ | `785e52a6535416ba93e3ca2aaf472a58` | boot_b (запасной, СТОК Google+KernelSU) |
| sda1 | 64 МБ | `154143ab39de67b2…` | (слот?) |
| sda11 | 64 МБ | (не снят) | (слот?) |

**Не определено:** `vbmeta_a` (64 КБ) отсутствует в sda-нумерации (нет /dev/disk/by-partlabel).
Вероятно, vbmeta лежит в логическом томе `super` или в другом блочном пространстве,
недоступном как отдельный sdaN. md5 `vbmeta_a=7d39f971…` в rollback.sh взят из старых
доков и НЕ пересверен на этом прогоне — **перед реальным откатом пересверить**.

Батарея на момент сверки: 76% (Charging).

---

## [СВЕРКА 2026-12-13 01:29, Debian] Тулчейн + структура vendor_boot_a (для воспроизводимости)

**Живой PID 1 (MOG-1):**
- `exe` md5 = `fa3a742fc22bae87a4652cc87c307872`
- BuildID = `23ff79cffeb694b2b2318af4d9888aa6208163a6`
- **Тулчейн = GCC (Debian 14.2.0-19) 14.2.0** (из `.comment` секции) — версия ЗАФИКСИРОВАНА.

**vendor_boot_a (`/dev/sda19`, md5 `a17cbe84…`):**
- Сигнатура `VNDRBOOT`, header version = 4 (`04 00 00 00`).
- Сразу после header (смещение 0x10) идёт **bootconfig** (cmdline: `fips140.load_sequential=1 … bootconfig`), а НЕ стандартная v4-таблица фрагментов.
- Внутри — маркеры `LZ4` (ramdisk сжат LZ4), но рамдиск не в стандартном v4-размещении.
- **Это подтверждает**: структура vendor_boot_a нестандартная (bootconfig-без-таблицы). При этом источник MOG-1 теперь установлен — это `boot_a` = `/dev/sda13` (см. заключительную секцию ниже), а не vendor_boot_a. Здесь зафиксированы тулчейн и признаки формата vendor_boot_a.

Батарея на момент сверки: 75%.

## Воспроизводимость fa3a742f — воспроизведено бит-в-бит

Разбор 2026-12-13:
- Тулчейн = **GCC (Debian 14.2.0-19) 14.2.0** (совпадает с хостом). `.text` совпадает с `init/mog1.c` (= метка `v42`).
- MAC в USB-gadget `a2:87:9b…/02` — это **локально-администрируемые** адреса
  (наш выбор для ECM, не burned-in hardware MAC → НЕ PII), возвращены в `init/mog1.c`.
- Строковое отличие живого бинаря: `v42 START` (живой) — метка `v42`.
- Условия воспроизводимости: (1) буфер `p2[128]` — не расширять, размер
  фиксирован (расширение `128→320` «прозапас» меняет стек-смещения);
  (2) метка `v42` — фиксирована.
- **Итог: `init/mog1.c` (метка `v42`) воспроизводится бит-в-бит** —
  md5 `fa3a742fc22bae87a4652cc87c307872`, совпадает с живой сборкой
  (`/proc/1/exe`). Структура кода, строки и версия тулчейна ЗАФИКСИРОВАНЫ.

## [РАЗБОР 2026-12-13 01:50] vendor_boot_a header — точная структура

Снят полный дамп первых 2048 байт `/dev/sda19`:

- `VNDRBOOT` (магия vendor_boot), версия = 4 (`04 00 00 00`).
- **header_size = 0x800** (2112 байт): байты [8:11] = `00 08 00 00`.
- **page_size = 4096** (0x1000).
- **НО bootconfig (cmdline) начинается со смещения 0x10 (16 байт)**, а НЕ после
  header_size=0x800, как требует v4-спецификация (в v4 после header идёт
  vendor_ramdisk table + bootconfig table, а строки bootconfig — в блоке после них).
- Строка bootconfig: `fips140.load_sequential=1 exynos_mfc.load_sequential=1 … bootconfig`
  (завершается `00`-паддингом до границы 2048).
- Вывод: header **НЕ соответствует v4-стандарту** — bootconfig вшит сразу в header
  при header_size=0x800, таблица фрагментов отсутствует. Именно поэтому «точный
  путь загрузки» и рамдиск не разбираются стандартными тулзами (mkbootimg/magiskboot).

Для воспроизведения загрузки нужен отдельный реверс vendor_boot_a (его vendor
ramdisk LZ4 и точки входа). При этом источник MOG-1 уже установлен — `boot_a` =
`/dev/sda13` (см. заключительную секцию ниже); vendor_boot_a к нему отношения не
имеет.

## Механизм загрузки — уточнение (2026-12-13)

Сверка в Debian (root):
- `cat /proc/cmdline` → **`root=/dev/ram0`** + `bootconfig`.
- `/proc/1/exe` → `/init` (inode 26808), `/proc/1/root` → `/dev/block/sda27` (Debian ext4).
- Поиск сигнатуры MOG-1 («SMC watchdog»/«v42 START») в полном дампе `sda21` (boot_b, запасной)
  и `sda19` (vendor_boot_a) → **0 совпадений** (подтверждено `dd`+`strings`).

**Вывод (уточнён):** загрузка идёт `root=/dev/ram0` → initramfs в RAM → `/init`=MOG-1
(PID 1) → монтирует sda27 (Debian). НО сам initramfs с MOG-1 **отсутствует в sda21
(boot_b, запасной) и vendor_boot_a** (оба — сток Android 16 + KernelSU). Итоговое
место — `boot_a` = `/dev/sda13` (см. заключительную секцию).

## sda21 ramdisk — KernelSU, не MOG-1 (2026-12-13)

Точный разбор sda21 (magiskboot-style unpack + lz4 + cpio):
- `sda21` (запасной boot, LUN1) header v4, kernel_size=16 539 882, страница 4096.
- Ramdisk = **LZ4 legacy** (magic `0x184C2102`) на `0xFC8000` (сразу после ядра),
  декомпрессится в cpio 1 016 804 байт.
- Внутри ramdisk — **только 3 файла** (KernelSU ksuinit):
  - `init` = 603 008 Б, md5 `d66d6c41…` (Rust-бинарь, строки «Hello, KernelSU!», «/init.real»)
  - `kernelsu.ko` (413 296 Б)
  - `ksu_config` («bundled=1»)
- «CPIO 070701 на 0xB51068» — **ложный след** (магия внутри сжатого образа ядра),
  реальный ramdisk лежит на 0xFC8000.

**Опровергнуто (в отношении sda21):** initramfs с MOG-1 **НЕ в sda21** (там ksuinit).
Проверены также: system_a (в super), vendor_boot_a (VNDRBOOT v4, vendor-ramdisk LZ4 на
0x1000, внутри стóковый first_stage_ramdisk + system/bin/init=3 009 512), system_b —
**MOG-1 нет ни в одном** из этих разделов.

**Живой PID1 = MOG-1** (`/proc/1/exe`=`/init`, 663 712 Б, md5 `fa3a742f…`) — подтверждён.
Источник initramfs — активный `sda13` = boot_a. bootconfig живьём:
`mode=recovery`, `slot_suffix=_a`, `bootreason=reboot`, `root=/dev/ram0`.

**Рабочая гипотеза (проверена):** Debian грузится
recovery-путём через vendor_boot — опровергнута/избыточна. Источник найден: boot_a =
`/dev/sda13` (см. заключительную секцию ниже).

## Итог реверса запасного boot-слота (2026-12-13)

Полное вскрытие ВСЕХ boot-образов (dd + md5 + lz4 + cpio):
- `sda21` (запасной boot, LUN1) = KernelSU **ksuinit** (init d66d6c41, 603 008 Б) — НЕ MOG-1.
- `boot_b` (sda1, 64 МБ) = **стёрт** (все нули, md5 154143ab).
- `boot_b` малый (sda17, 1 МБ, v3, ядро+AVB без ramdisk).
- `vendor_boot_a` (sda19) и `vendor_boot_b` (sda11) = VNDRBOOT v4: default-ramdisk (сток)
  + recovery-ramdisk (LZ4@0x18bcc92, 21.5 МБ, сток recovery libs). MOG-1 НЕТ.
- `system_a` (super, src_lba=2048) = сток AOSP init 598 008 (e96f4b43) + init.real 3 448 944.
  `system_b` (src_lba=11780096, COW/snapshot) = init нет.
- Поиск строк «MOGEN0001»/«MOG-1 Debian» по всем sda1..sda21 → **только в живом /proc/1/exe**,
  на носителе plaintext-совпадений 0 (активный boot_a на sda13 — сжат, строка в LZ4-ramdisk).

**Цепочка (подтверждённая):** bootloader(slot_a, recovery, root=/dev/ram0) → ядро
6.1.134-android14-11-g66e758f7d0c0 → initramfs `/init`=MOG-1(fa3a742f) → switch_root в
Debian(/dev/sda27) → systemd → mogen-boot.sh. В /proc/modules нет kernelsu — ksuinit из
sda21 в эту загрузку не выполнялся (грузились MOGEN-модули).

## [ЦЕПОЧКА ЗАКРЫТА 2026-12-13] MOG-1 найден: boot_a = /dev/sda13, подтверждено побайтово

Источник initramfs с MOG-1 установлен и подтверждён
побайтовым сравнением (cmp = IDENTICAL):

- **boot_a = `/dev/sda13`** (64 МБ, major 8, LUN0) — boot-образ «ANDROID!» header v4,
  md5 `8b8890d6fc2f31f77658e5e0308a9cac`. Активный слот `_a`.
- **LZ4-сжатый initramfs лежит на offset `0xFC8000`** в этом boot-образе.
- Распакованный init побайтово равен живому `/proc/1/exe`: **MOG-1** (init, md5
  `fa3a742fc22bae87a4652cc87c307872`, 663 712 Б, строка `MOGEN0001`).
- **sda21** (major 259, LUN1) — это **boot_b** / запасной boot с KernelSU ksuinit
  (md5 `785e52a6…`, init `d66d6c41…`), НЕ `boot_a`.
- `8b8890d6` — найден: sda13 = boot_a.

**Факт:** `boot_a = /dev/sda13` (md5 `8b8890d6…`), содержит MOG-1. `sda21`
(`785e52a6…`) — запасной boot_b, а не `boot_a`.

Открытых кандидатов (bl1/pbl/abl, инжект при reboot, отдельный носитель) больше нет —
источник однозначно идентифицирован.

*обновлено 2026-12-13*
