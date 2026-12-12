# MOGEN OS on Raven Powered by MOG-1

### Project Bagroviy. Pixel 6 Pro

> **Дисклеймер.** Документы подготовлены с использованием агентных ИИ-систем
> (DeepSeek Harness; модели `deepseek-v4-pro` и `deepseek-flash`). ИИ выполнял
> анализ логов, генерацию кода, сборку образов и прошивку под управлением
> оператора. Технические утверждения проверены на живом устройстве и подтверждены
> цитатами команд. Документ не является независимо рецензированной публикацией;
> авторство ИИ влияет на стиль и структуру изложения. Архитектурные решения
> и решения о прошивке принимал оператор.

---

---

> ### АКТУАЛЬНЫЙ СТАТУС: ЦЕЛЬ ДОСТИГНУТА (27 ноября 2026, 16:53)
>
> **MOG-1 = PID 1. Android отсутствует. Debian 12 — корень. SSH работает.**
>
> | Достижение | Статус |
> |---|---|
> | MOG-1 = PID 1 | работает, Android отсутствует |
> | Debian 12 = корень | `PID1=init`, около 305 процессов, 109 ГБ |
> | SSH root | `ssh root@192.168.7.2` |
> | APC Watchdog | побеждён: SMC `0x82000504` (EL3) |
> | FMP panic | побеждён: 4 патча `cbnz→NOP` |
> | Экран | Phosh (headless phoc) + `mogen-blit`, 30–90 fps, scale 2 |
> | Сеть | Wi-Fi основной, USB-NAT резерв |
>
> Полный разбор: **`07-BREAKTHROUGH.md`**
> Экран и Phosh: **`08-CONSOLE.md`**

---

# Подходы: что работает, что нет (27 ноября 2026)

Три способа получить контроль над устройством. Работает **только один**, и
именно он сейчас в системе.

| Подход | Статус | PID 1 | Android в пути |
|---|---|---|---|
| **A: MOG-1 в `boot.img`** | **работает** | наш `init` | нет |
| B: обёртка recovery | резервный | Android init | да |
| C: сеть по USB | входит в A | — | — |

---

# Подход A: MOG-1 в boot.img — ЭТО РАБОТАЕТ

## Суть

Ядро исполняет `/init` из ramdisk-а `boot.img`. Это PID 1. Заменяем файл
на свой бинарь, пересобираем образ с AVB-подписью, прошиваем в `boot_a`.

```
Ядро → boot.img ramdisk → /init = MOG-1 → PID 1
                                          ↓
                        Debian sda27 → switch_root → sshd
```

## Что прошивается

Один раздел `boot_a`, 64 МБ:
```
kernel:  стоковое GKI 6.1.134 (не меняем)
ramdisk: наш initramfs
  /init                 664 КБ, статический aarch64
  /wdt_disable.ko       11.4 КБ, SMC-маскировка watchdog
  /lib/modules/*.ko     204 стоковых модуля
  UFS пропатчен от FMP panic (4 NOP)
AVB footer: sha256, partition_size=67108864
```

> [ФАКТ 2026-12-10, снято лидом] Разбор AVB закрывает F-01 по нашему образу
> (L1, read-only): `vbm_DEB.img` (65 536 Б) — AVB 1.0, `algorithm = 0 (NONE)`,
> `flags = 2` (бит `VERIFICATION_DISABLED` взведён), `rollback_index = 0`,
> release_string `avbtool 1.4.0`; в дескрипторах 10 Hash (sha256) и
> Property-блоки, **chain-дескрипторов (tag = 4) нет ни одного** — цепочки
> `boot` в нашем `vbmeta` нет. У стоковой `known-good/raven-working/vbmeta_a.img`
> то же: `algorithm 0`, `flags 2`, chain-дескрипторов 0.
> Значит утверждение `03-BYPASS.md` «загрузчик независимо проверяет подпись
> встроенного `vbmeta` в `boot`» **не подтверждается**, и описанная здесь
> конфигурация с проектом в `boot` не требует обхода подписи. Это факт про
> наш образ, а не полная теория AVB. Подробности — `12-BACKUPS.md`,
> раздел «boot_a менять НЕЛЬЗЯ». `getprop` на устройстве отсутствует
> (Debian, не Android) — проверка Android-свойств недоступна by design.
> Где именно размещён MOG-1, эти проверки не устанавливают — вопрос открыт
> (см. `12-BACKUPS.md`, раздел «СВЕРКА 2026-12-09 21:45»).

## Что решено на этом пути

| # | Барьер | Решение |
|---|---|---|
| 1 | AVB отвергает образ | `avbtool add_hash_footer` |
| 2 | `bootonce-bootloader` | `fastboot erase misc` |
| 3 | APC Watchdog сбрасывает | SMC `0x82000504` — маскировка reset |
| 4 | Модули не грузятся | CRC из `__versions` стоковых `.ko` |
| 5 | FMP panic | 4 патча `cbnz→NOP` в `ufs-exynos-gs.ko` |
| 6 | UFS не поднимается | патченный модуль |
| 7 | `/sbin/init` невидим | абсолютный симлинк резолвится в корень initramfs, а не в `/newroot` |
| 8 | sshd: 1 соединение | убрать флаг `-d` |
| 9 | `/proc` пуст | mount после chroot |

Подробный разбор: **`07-BREAKTHROUGH.md`**.

## Результат

```
PID 1 = init (наш код), Android отсутствует
Debian 12 (bookworm), 109 ГБ
SSH root@192.168.7.2
около 305 процессов · 8 CPU · 11.2 ГБ RAM
uptime 755+ секунд без сбросов
```

## Чего это стоит

- Один раздел (`boot_a`), обратимо тремя командами
- Загрузчик не тронут
- Ядро не тронуто (стоковое GKI)
- dlkm-модули стоковые (один патчен)

---

# Подход B: обёртка recovery — резервный

## Суть

Android-init загружается штатно (это снимает watchdog), затем наш скрипт
в `vendor_boot` делает `chroot` в Debian и запускает `sshd`.

```
Android init → recovery → наш скрипт → chroot Debian → sshd
```

## Когда полезен

- Как запасной канал, если `boot.img` не прошит
- Когда нужен доступ через `adb`
- Для отладки (recovery даёт `dmesg`, `adb shell`)

## Ограничения

- PID 1 = Android init (не наш)
- Android загружается целиком
- Нет `misc`-лога до подъёма UFS Android

## Артефакты

```
kt1/out/vb_DEB.img   — vendor_boot с автозапуском Debian
kt1/out/vbm_DEB.img  — vbmeta
```

Пути — от корня исходного рабочего дерева. В текущем репозитории эти образы
не хранятся (`.gitignore`); они лежат в `MOGEN-OS/kt1/out/` и используются
как бэкап-цели в `build/rollback.sh`.

---

# Подход C: сеть по USB — работает, включая интернет

Не отдельный подход, а часть A. MOG-1 создаёт gadget через configfs:

```
idVendor=0x18d1  idProduct=0x4ee7
functions/ecm.usb0 → dev_addr <MAC>
usb0: 192.168.7.2/24
```

Хост видит `MOG-1 Debian` / `MOGEN`, интерфейс `enx...`, ping 0.4–1.9 мс.

## Интернет через NAT ноутбука

На хосте соединение переведено в режим `shared`:

```bash
nmcli connection modify mogged-usb ipv4.method shared ipv4.addresses 192.168.7.1/24
nmcli connection up mogged-usb
```

NetworkManager поднимает `dnsmasq` и NAT (`nftables`). На телефоне
`/usr/local/bin/mogen-boot.sh` при каждой загрузке ставит маршрут, DNS
и синхронизирует часы (`chronyd -q`, чистый C).

Проверено после чистой загрузки:

```
ping 1.1.1.1         → 0% потерь, 15–49 мс
curl deb.debian.org  → http=200 за 0.6 с
apt-get update       → Hit:1 ... bookworm InRelease
apt-get install      → работает
```

Wi-Fi самого телефона тоже работает: `bcmdhd4389.ko` и прошивка взяты из
`vendor_dlkm`/`vendor` внутри `super` (`sda26`) — см. `08-CONSOLE.md` §7.4.
Он основной маршрут (metric 100), USB — резерв (metric 600).

---

# Что сейчас в системе

```
boot_a       = mog1_v72.img  (MOG-1 + term_final + 204 модуля + AVB)
vendor_boot  = vb_DEB.img    (Debian recovery — резерв)
vbmeta       = vbm_DEB.img
misc         = очищен (BCB)
Debian       = sda27, ext4, 109 ГБ
  /usr/local/bin/term_final      — терминал (режим term)
  /usr/local/bin/mogen-display   — phosh ↔ term
  /usr/local/bin/mogen-boot.sh   — сеть, DNS, яркость, часы
  /usr/local/bin/mogen-supervisor — самовосстановление
  /usr/local/bin/mogen-stats     — статистика на диск
  /usr/local/bin/mogen-keys      — кнопки
  /usr/local/bin/mogen-touch     — тач-жесты
  /usr/local/bin/mogen-phosh     — кадры Phosh → DRM
  /usr/local/bin/mogen-inject    — виртуальный ввод
  /usr/local/bin/rb2             — reboot в fastboot
  /root/.bashrc                  — цвета, guard для scp/ssh, алиасы
```

Режим по умолчанию — **Phosh** (`/etc/mogen/display` = `phosh`); часы удалены
28 ноября, бэкап в `/root/mogen-clock-backup.tar.gz`.

Откат:
```bash
fastboot flash boot_a raven/backup/boot_a.img
fastboot flash vendor_boot_a kt1/out/vb_DEB.img
fastboot flash vbmeta_a kt1/out/vbm_DEB.img
```

---

*Создан 27 ноября 2026, сверен с устройством 7 декабря 2026, уточнён 8 декабря 2026.
[ОБНОВЛЕНО 2026-12-10] Добавлены: разбор AVB (F-01 закрыт по нашему образу) и
ссылки на состояние T-03 (`09-GPU.md` §8.6). Описывает рабочее состояние, а не
историю попыток.*