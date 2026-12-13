# build/modules.load.device

Точный список модулей, загружаемых MOG-1 в startup-порядке (204 шт.).

Снято с живого устройства 2026-12-13: `cat /lib/modules/*/modules.load`
(устройство Pixel 6 Pro, boot_a=/dev/sda13, MOG-1 fa3a742f).

Формат: одна строка = одно имя `.ko` (ровно как читает `init/mog1.c`).
Порядок — стоковый, не алфавитный: `acpm_flexpmu_dbg.ko` → … → `zsmalloc.ko`.
Это список, который читает `init/mog1.c` из initramfs (ramdisk boot_a) при старте
PID1, а НЕ полный дисковый набор Debian (в `/lib/modules/6.1.134-…/` там 428 .ko).
Файл — бит-в-бит копия `/lib/modules/modules.load` живого устройства (md5 `e492ad34…`).
