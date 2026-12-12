# wdt_disable — маскировка APC Watchdog через EL3 SMC

Модуль ядра, который отключает сторожевой таймер Tensor GS101, взведённый в
BL31 (Trusted Firmware, EL3) ещё до userspace.

## Зачем

Без него система живёт 60–247 секунд и сбрасывается. Тихо: ни паники, ни
pstore, ни строки лога.

```
reset message: APC Watchdog Early
RST_STAT: 0x1 - CLUSTER0_NONCPU_WDTRESET
```

Восемь методов из userspace не помогли: кормление `/dev/watchdog`, `watchdogd`,
перебор major/minor, sysfs, патч модуля, `soft_noboot=1`.

**Причина:** регистры PMU закрыты TZASC. Стоковый драйвер пишет в них не через
`writel`, а через SMC в EL3.

## Как найден SMC ID

Дизассемблер `exynos-pd_el3.ko`, функция `rmw_priv_reg`:

```asm
mov  w0, #0x504
movk w0, #0x8200, lsl #16   → x0 = 0x82000504   ← SMC FUNCTION ID
mov  x1, <адрес регистра>
mov  w2, #2                 → read-modify-write
mov  w3, <маска>
mov  w4, <значение>
bl   __arm_smccc_smc
```

Регистры PMU — из символов `drv_data_gs101_cl0` / `drv_data_gs101_cl1`
в `s3c2410_wdt.ko`. PMU база `0x17460000`.

## Что делает модуль

Четыре SMC-вызова: маскировка reset для обоих кластеров и остановка счётчиков.

```c
arm_smccc_smc(0x82000504, 0x17461244, 2, BIT(2), BIT(2), ...);  // CL0 reset masked
arm_smccc_smc(0x82000504, 0x17461444, 2, BIT(2), BIT(2), ...);  // CL1 reset masked
arm_smccc_smc(0x82000504, 0x17461220, 2, BIT(8), 0, ...);       // CL0 counter off
arm_smccc_smc(0x82000504, 0x17461420, 2, BIT(7), 0, ...);       // CL1 counter off
```

`mask_reset_inv = true` для gs101: запись `BIT(2)` в `NONCPU_INT_EN`
**маскирует** WDT reset.

## Сборка

Модуль собирается против дерева ядра GKI на коммите `3c6d0251e1fb`
(`SUBLEVEL=134`), совпадающем со стоковым `UTS_RELEASE` символ-в-символ.

```bash
make wdt KDIR=/path/to/kernel-gki-6.1.134
```

Или из каталога:

```bash
cd kernel-mods/wdt_disable
make KDIR=/path/to/kernel-gki-6.1.134
```

### `Module.symvers`

В репозитории лежит `Module.symvers` с **13 CRC** из секции `__versions`
стоковых `.ko`. Это необходимо: стоковое GKI имеет `CONFIG_MODVERSIONS=y`,
и модуль без корректной CRC-таблицы отвергается на `finit_module`.

**Критический нюанс формата:** modpost требует **5 полей**, последнее
(namespace) может быть пустым:

```
0xea759d7f<TAB>module_layout<TAB>vmlinux<TAB>EXPORT_SYMBOL<TAB>
```

## Проверка

```bash
# md5 готового модуля
md5sum wdt_disable.ko
# 916148be1fcc599435450abe158e3db0

# на устройстве — система должна жить дольше 247 секунд
uptime
cat /proc/1/comm
```

## Документация

- `docs/current/07-BREAKTHROUGH.md` §3 — полный разбор реверса
- `docs/history/03-BYPASS.md` — ветка recovery, тот же SMC
