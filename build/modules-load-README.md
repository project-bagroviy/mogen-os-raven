# build/modules.load.device

Точный список модулей, загружаемых MOG-1 в startup-порядке (204 шт.).

Снято с живого устройства 2026-12-13: `cat /lib/modules/*/modules.load`
(устройство Pixel 6 Pro, boot_a=/dev/sda13, MOG-1 fa3a742f).

Формат: одна строка = одно имя `.ko` (ровно как читает `init/mog1.c`).
Порядок — стоковый (fips140 → … → touch_offload), НЕ алфавитный:
`build/gen-modules-load.sh` генерирует алфавитный вариант; этот файл —
бит-в-бит оригинал с устройства (для полной воспроизводимости boot.img).
