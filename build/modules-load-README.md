# build/modules.load.device

Точный список модулей, загружаемых MOG-1 в startup-порядке (204 шт.).

Снято с живого устройства 2026-12-13: `cat /lib/modules/*/modules.load`
(устройство Pixel 6 Pro, boot_a=/dev/sda13, MOG-1 fa3a742f).

Формат: одна строка = одно имя `.ko` (ровно как читает `init/mog1.c`).
Порядок — стоковый, не алфавитный: `acpm_flexpmu_dbg.ko` → … → `zsmalloc.ko`.
Это список, который читает `init/mog1.c` из initramfs (ramdisk boot_a) при старте
PID1, а НЕ полный дисковый набор Debian (в `/lib/modules/6.1.134-…/` там 428 .ko).
Файл — бит-в-бит копия `/lib/modules/modules.load` живого устройства (md5 `e492ad34…`).

## Валидация (независимое переснятие)

2026-12-13 повторно снято с живого устройства и сверено независимо:

```
# ssh root@192.168.7.2  (kernel 6.1.134-android14-11-g66e758f7d0c0-ab13748739)
$ md5sum /lib/modules/modules.load
e492ad34971651c6ba9cda729482c608  /lib/modules/modules.load
$ wc -l /lib/modules/modules.load
204 /lib/modules/modules.load
```

Локальная копия `build/modules.load.device` — тот же md5 `e492ad34971651c6ba9cda729482c608`
(204 строк, `acpm_flexpmu_dbg.ko` → … → `zsmalloc.ko`). Совпадение бит-в-бит подтверждено,
не задекларировано.
