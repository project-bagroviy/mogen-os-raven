# MOGEN OS on Raven Powered by MOG-1
### Project Bagroviy. Pixel 6 Pro

> Документ подготовлен автономным агентом. Все факты подкреплены командами и
> их выводом, зафиксированными в `PROJECT_STATUS.md`. Утверждения, помеченные
> «гипотеза», требуют проверки.

---

# ПРОРЫВ: MOG-1 = PID 1 С DEBIAN. ЦЕЛЬ ДОСТИГНУТА

> **27 ноября 2026, 16:53.** Девять барьеров побеждено за одну сессию.
> MOG-1 (наш C init) исполняется как PID 1. Android отсутствует.
> Debian 12 — настоящий корень. SSH с root-доступом работает.

---

# Доказательство

```bash
ssh -i $SSH_KEY root@192.168.7.2
```

```
===SSH_OK===
Debian GNU/Linux 12 (bookworm)
PID 1 = init                              ← наш MOG-1
uid=0(root)  groups=0(root)
8 CPU · 11.2 ГБ RAM · 109 ГБ диск (sda27)
около 305 процессов
ядро 6.1.134-android14-11-g66e758f7d0c0-ab13748739
uptime 474+ секунд без сбросов
```

---

# Девять барьеров: полная карта решений

| # | Барьер | Симптом | Решение | Где |
|---|---|---|---|---|
| 1 | AVB-подпись | мгновенный fastboot | `avbtool add_hash_footer --partition_size 67108864` | `03-BYPASS.md` |
| 2 | `bootonce-bootloader` | загрузчик не грузит | `fastboot erase misc` | §2 |
| 3 | **APC Watchdog** | сброс через 60–247 с | **SMC `0x82000504`** | §3 |
| 4 | Модули не грузились | `finit_module` fail | CRC из `__versions` | §4 |
| 5 | **FMP panic** | `KP: FMP self test failed` | **4 патча `cbnz→NOP`** | §5 |
| 6 | UFS не поднимался | `sda` нет | патченный `ufs-exynos-gs.ko` | §5 |
| 7 | `/sbin/init` невидим | `access() = -1` | абсолютный симлинк → `/lib/systemd/systemd` | §6 |
| 8 | sshd падал | 1 соединение и всё | убрать флаг `-d` | §7 |
| 9 | `/proc` пуст | 0 процессов | mount ПОСЛЕ chroot | §8 |

---

# §1. AVB-подпись обязательна

`mkbootimg` создаёт образ без AVB-футера. Загрузчик его отвергает,
устройство мгновенно возвращается в fastboot. Это было принято за «init упал»
— отсюда 36 слепых версий.

**Решение:**
```bash
avbtool add_hash_footer --image boot.img --partition_name boot \
  --partition_size 67108864 --hash_algorithm sha256
```

Загрузчик разблокирован (`verifiedbootstate=orange`), подпись Google не нужна.
Ядро GKI принимает наш `boot.img` с собственным init.

---

# §2. Флаг `bootonce-bootloader` в misc

Раздел `misc` (sda3, 1 МБ) содержит Bootloader Control Block. Если там
остался флаг `bootonce-bootloader` — загрузчик уходит в fastboot, не пытаясь
грузиться.

**Решение:** `fastboot erase misc` перед каждой прошивкой.

**Побочная польза:** `misc` стал каналом наблюдения (см. §9).

---

# §3. APC Watchdog побеждён через EL3 SMC

## Проблема

```
reset message: APC Watchdog Early
RST_STAT: 0x1 - CLUSTER0_NONCPU_WDTRESET
Reboot reason: 0xcbea
```

Сторож кластера CPU взводится в BL31 (Trusted Firmware, EL3) до userspace.
Срабатывает через 60–247 секунд. 8 методов из userspace не помогли:
кормление `/dev/watchdog`, `watchdogd`, перебор major/minor, sysfs, патч модуля.

## Реверс: как устроен доступ

**Ключевой файл:** `exynos-pd_el3.ko`. Дизассемблер функции `rmw_priv_reg`:

```asm
rmw_priv_reg:
  234: mov  w0, #0x504
  254: movk w0, #0x8200, lsl #16   → x0 = 0x82000504   ← SMC FUNCTION ID
  258: mov  x1, x8                 → x1 = адрес регистра
  25c: mov  w2, #0x2               → x2 = 2 (read-modify-write)
  238: mov  w3, w1                 → x3 = маска
  23c: mov  w4, w2                 → x4 = значение
  bl   __arm_smccc_smc             → SMC в EL3/TrustZone
```

**Прямой `ioremap+writel` в PMU — тупик:** регистры закрыты TZASC,
доступ только через SMC.

## Реверс: регистры PMU

Из символов `drv_data_gs101_cl0` / `drv_data_gs101_cl1` в `s3c2410_wdt.ko`:

```
Полная структура (64 байта):
  offset  8: mask_bit       = 2        (оба кластера)
  offset 12: cnt_en_bit     = 8 (CL0) / 7 (CL1)   ← разные!
  offset 16: rst_stat_reg   = 0x3B44
  offset 24: mask_reset_reg = 0x1244 (CL0) / 0x1444 (CL1)
  offset 28: cnt_en_reg     = 0x1220 (CL0) / 0x1420 (CL1)
  offset 32: quirks         = 0x1F (все 5 PMU-квирков)
```

PMU база `0x17460000` — из Device Tree `/exynos-pmu` узел `reg`.

Значения сверены с pub-исходником `drivers/watchdog/s3c2410_wdt.c`:
`EXYNOS850_CLUSTER0_NONCPU_INT_EN = 0x1244`, `NONCPU_OUT = 0x1220` — совпадают.

## Решение: `wdt_disable.ko`

```c
#define SMC_RMW_PRIV_REG   0x82000504UL
#define PMU_BASE           0x17460000

arm_smccc_smc(SMC_RMW_PRIV_REG, PMU_BASE+0x1244, 2, BIT(2), BIT(2), ...);
arm_smccc_smc(SMC_RMW_PRIV_REG, PMU_BASE+0x1444, 2, BIT(2), BIT(2), ...);
arm_smccc_smc(SMC_RMW_PRIV_REG, PMU_BASE+0x1220, 2, BIT(8), 0, ...);
arm_smccc_smc(SMC_RMW_PRIV_REG, PMU_BASE+0x1420, 2, BIT(7), 0, ...);
```

`mask_reset_inv=true` для gs101 → запись `BIT(2)` в `NONCPU_INT_EN`
**маскирует WDT reset**. Сброс счётчика — через `NONCPU_OUT`.

**Результат:** MOG-1 живёт 11+ минут (678 секунд, замерено секундомером;
источник — `PROJECT_STATUS.md`).
Watchdog больше не сбрасывает систему.

---

# §4. Загрузка модулей: CRC из стоковых .ko

## Проблема

`finit_module` для собранного модуля возвращал ошибку. Причина:
стоковое GKI-ядро имеет **`CONFIG_MODVERSIONS=y`**. Модуль без CRC-таблицы
отвергается.

## Решение: извлечь CRC из стоковых модулей

CRC хранятся в секции `__versions` каждого `.ko`:

```
0xea759d7f  module_layout
0x92997ed8  _printk
0xf93aae46  __arm_smccc_smc
0xc2c193d2  __stack_chk_fail
0x40863ba1  ioremap_prot
0xedc03953  iounmap
0xf9a482f9  msleep
0xf1e046cc  panic
0xaf56600a  arm64_use_ng_mappings
0x6b722180  log_read_mmio
0x0c1a5ee3  log_post_read_mmio
0xc905402b  log_write_mmio
0xfa4d3c24  log_post_write_mmio
```

Записаны в `Module.symvers`. **Критический нюанс формата:** modpost требует
**5 полей** (последнее — namespace, может быть пустым):

```
0xea759d7f<TAB>module_layout<TAB>vmlinux<TAB>EXPORT_SYMBOL<TAB>
```

После этого модуль собран с корректной `__versions` и загружается.

---

# §5. FMP panic побеждён патчем

## Проблема

```
reset message: KP: FMP self test failed
Reboot reason: 0xbaba - Kernel PANIC
```

`ufs-exynos-gs.ko` при probe вызывает `panic("FMP self test failed")`.
Это антитампер Google: метаданные FIPS привязаны к верифицированной загрузке.
Параметр `use_hw_keys=false` **не помогает** — проверка всё равно падает.

## Два места паники

Дизассемблер нашёл **четыре** условных перехода к panic:

```asm
exynos_ufs_swkeys_fips_self_test:
  a008: bl   ufs_pixel_fips_verify
  a00c: cbnz w0, a01c        ← патч 1
  a01c: ... bl panic

pixel_ufs_ise_self_test:
  29d0: cbnz x8, 2a48        ← патч 2
  29d8: bl   ufs_pixel_fips_verify
  29dc: cbnz w0, 2a54        ← патч 3 (это и есть FMP!)
  2a14: bl   __arm_smccc_smc
  2a1c: cbnz x8, 2a60        ← патч 4
```

## Решение: заменить `cbnz` на `NOP`

```
0xa00c: 0x35000080 → 0xd503201f
0x29d0: 0xb50003c8 → 0xd503201f
0x29dc: 0x350003c0 → 0xd503201f
0x2a1c: 0xb5000228 → 0xd503201f
```

**Критически важно:** патчить именно `cbnz`, а НЕ инструкции `bl panic`
(0x2a50, 0x2a5c, 0x2a68). У `cbnz` нет релокаций — замена безопасна.
Если тронуть `bl panic`, ядро применит релокацию `R_AARCH64_CALL26` поверх
`NOP` и превратит его в `BRK` → Oops — Undefined instruction.

**Результат:** модули UFS грузятся чисто, `sda` появляется.

---

# §6. `/sbin/init` — ловушка абсолютного симлинка

## Проблема

```
DIAG: sbin=0  init=-1  systemd=0  etc=0
```

`/sbin/init` существует, но `access("/newroot/sbin/init")` возвращает -1.

**Причина:** `/sbin/init` — абсолютный симлинк на `/lib/systemd/systemd`.
До `chroot` он резолвится в корень initramfs, а не в `/newroot`.

## Решение

Проверять наличие по реальному пути внутри `/newroot`:
```c
int a3 = access("/newroot/lib/systemd/systemd", F_OK);   // диагностика
if (a3 == 0) {
    /* Debian смонтирован — можно switch_root */
}
```

> **Уточнение.** В исходной редакции документа здесь стоял
> `execve("/lib/systemd/systemd", ...)`. **Этого вызова в коде нет.**
> `mog1.c` вызывает `execve` только для `/bin/sh` (mogen-boot.sh,
> mogen-display) и `/usr/sbin/sshd`. Проверка `access()` — это признак
> «Debian на месте», а не путь запуска. PID 1 остаётся MOG-1 навсегда;
> `systemd` не исполняется вообще. См. `06-PID1-PATH.md`, тот же барьер.

---

# §7. sshd: флаг `-d` обрабатывает ОДНО соединение

## Симптом

SSH работал ровно один раз, потом `Connection refused`.

## Причина

`sshd -D -e -d` — флаг `-d` (debug mode) заставляет sshd обработать
одно соединение и завершиться.

## Решение

```
ExecStart=/usr/sbin/sshd -D -e     ← без -d
```

---

# §8. `/proc` надо монтировать ПОСЛЕ chroot

## Симптом

SSH работает, но `/proc` пуст: 0 процессов, нет `/proc/1/comm`, `ps` не работает.

## Причина

Монтирование `/newroot/proc` до `MS_MOVE` не сохраняется после `switch_root`.

## Решение

Монтировать заново внутри chroot:

```c
chroot(".");
mount("proc",  "/proc",  "proc",  0, NULL);
mount("sysfs", "/sys",   "sysfs", 0, NULL);
mount("tmpfs", "/run",   "tmpfs", 0, "mode=755");
mount("devpts","/dev/pts","devpts",0, "mode=620,ptmxmode=666");
mount("tmpfs", "/dev/shm","tmpfs", 0, "mode=1777");
mount("cgroup2","/sys/fs/cgroup","cgroup2",0,NULL);
```

**Результат:** около 305 процессов, `/proc/1/comm = init`, полная функциональность.

---

# §9. Канал наблюдения: misc (sda3)

36 версий провалились из-за **слепоты**. Каналы:

| Канал | Статус |
|---|---|
| pstore/ramoops | НЕТ пуст (hardware reset стирает RAM) |
| `fastboot oem dmesg` | только LK-лог, не kernel |
| reboot reason | НЕТ не доходит без BCB/UFS |
| `/dev/kmsg` | теряется при сбросе |
| **misc (sda3, 8:3)** | **работает, если UFS поднят** |

**Ключевая деталь:** `sda1–sda13` имеют major **8**, а `sda26–sda27` — major **259**.
`mknod("/dev/block/sda3", S_IFBLK, makedev(8,3))`.

**Лог пишется в хвост misc** (offset 960 КБ), читается из recovery:
```bash
dd if=/dev/block/sda3 bs=512 skip=1920 count=200 | strings
```

Это дало точные диагнозы для §5–§8.

---

# Итоговая архитектура

```
PBL → загрузчик → AVB (orange) → ядро GKI 6.1.134
                                     ↓
                          boot.img → MOG-1 (C init)
                                     ↓ PID 1
                          1. mknod /dev, mount proc/sys, configfs
                          2. wdt_disable.ko → SMC 0x82000504 → watchdog masked
                             ↑ ПЕРВЫМ: иначе сброс раньше, чем поднят UFS
                          3. USB-гаджет → usb0 192.168.7.2/24
                          4. finit_module (модули, среди них патченный ufs-exynos-gs)
                          5. mount sda3 → лог в misc
                          6. mount sda27 → Debian
                          7. копирование term_final в Debian
                          8. switch_root + chroot
                          9. post-chroot mounts (+ devtmpfs на /dev)
                         10. mogen-boot.sh → маршрут, DNS, chronyd (время)
                         11. mogen-display boot → ЧАСЫ или ТЕРМИНАЛ на экране
                         12. fork sshd -D -e
                         13. loop: кормить watchdog, ждать
                                     ↓
                          Debian 12 (PID 1 = MOG-1)
                                     ↓
        экран телефона: Phosh (30-90 fps, mogen-blit) или терминал bash  +  SSH root@192.168.7.2
                                     ↓
                        интернет через NAT ноутбука
```

**Android отсутствует полностью.** Никаких прослоек.

---

# Артефакты

```
mog1_v72.img       AVB подписан, 64 МБ, md5 d42f566518c0e67ee31804d8044acb8b
mog1_v71           md5 7eaa38f2c514e4c51c317f149a0d7074
                   (сборка из mog1.c; на устройстве 2026-12-10 работала
                    ДРУГАЯ сборка — md5 fa3a742fc22bae87a4652cc87c307872,
                    снята с /proc/1/exe, лежит в init/mog1-live-fa3a742f)
clock              md5 не сверен: заявленный af3db7bb... не найден ни в одном
                   файле, в ramdisk лежит сборка e86c425552fd84b5bf1bb4941fece84b
                   (часы удалены 28 ноября, бэкап в /root/mogen-clock-backup.tar.gz)
term_final         md5 cdfeb55a891c97987ac24a50a812c9c5 (терминал, PTY + ANSI)
wdt_disable.ko     md5 916148be1fcc599435450abe158e3db0
ufs-exynos-gs.ko   md5 4eff58aefdc46054e90c033925515f7f (патченный)
```

Восстановление: `raven/backup/boot_a.img` + `kt1/out/vb_DEB.img` + `vbm_DEB.img`.

> [ПРОТИВОРЕЧИЕ 2026-12-10] `raven/backup/boot_a.img` по содержимому —
> **слот B** (md5 `785e52a6…`), а не наша система: восстановление из него
> вернёт Android/KernelSU, а не MOG-1. См. `12-BACKUPS.md`, раздел «СВЕРКА
> 2026-12-09 21:45».

---

*Документ описывает прорыв 27 ноября 2026 (MOG-1 = PID 1). Исторические
md5 артефактов сверены 8 декабря 2026: `mog1_v72.img`, `term_final`,
`wdt_disable.ko`, `ufs-exynos-gs.ko` совпали; md5 `clock` сверить не
удалось (сборка пересобрана, файла с заявленной суммой нет).*
