#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# verify-flash.sh — проверить, что прошивка РЕАЛЬНО состоялась.
#
# Извлечено из MOGEN-TRUE/history/04-BOOTLOADER-BUG.md. Урок оттуда стоит дорого:
# `OKAY` от fastboot flash означает «команда принята», а не «запись проверена».
# Без этой проверки был потерян образ и час диагностики не той причины.
#
# Использование:
#   ./build/verify-flash.sh <раздел> <образ>
#   ./build/verify-flash.sh boot_a out/mog1.img

set -euo pipefail

PART="${1:-}"
IMG="${2:-}"

die() { echo "ОШИБКА: $*" >&2; exit 1; }
step() { printf '\n=== %s\n' "$*"; }

[[ -n "$PART" ]] || die "укажите раздел: verify-flash.sh <раздел> <образ>"
[[ -n "$IMG" ]]   || die "укажите образ:   verify-flash.sh <раздел> <образ>"
[[ -f "$IMG" ]]   || die "нет файла $IMG"
command -v fastboot >/dev/null || die "нет fastboot в PATH"

IMG_MD5=$(md5sum "$IMG" | cut -d' ' -f1)
IMG_SIZE=$(stat -c%s "$IMG")

step "что прошиваем"
echo "  раздел: $PART"
echo "  образ:  $IMG"
echo "  размер: $IMG_SIZE байт"
echo "  md5:    $IMG_MD5"

step "состояние до"
fastboot getvar current-slot 2>&1 | sed 's/^/  /' || true
fastboot getvar "$PART:size" 2>&1 | sed 's/^/  /' || true

step "проверка размера против раздела"
PART_SIZE=$(fastboot getvar "partition-size:$PART" 2>&1 | awk -F': *' '/partition-size/{print $2; exit}' | tr -d '\r')
if [[ -n "${PART_SIZE:-}" && "$PART_SIZE" =~ ^[0-9]+$ ]]; then
  echo "  раздел: $PART_SIZE байт"
  if (( IMG_SIZE > PART_SIZE )); then
    die "образ больше раздела: $IMG_SIZE > $PART_SIZE"
  fi
  if (( IMG_SIZE < PART_SIZE )); then
    echo "  ВНИМАНИЕ: образ меньше раздела на $(( PART_SIZE - IMG_SIZE )) байт"
    echo "            для boot это нормально только после add_hash_footer"
  fi
else
  echo "  размер раздела не получен — пропускаю сравнение"
fi

step "быстрая проверка «не пустой ли ramdisk»"
# Пустой/битый ramdisk — частая причина «прошилось, но не грузится».
if [[ "$IMG" == *boot* ]]; then
  if command -v unpack_bootimg >/dev/null 2>&1; then
    TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
    unpack_bootimg --boot_img "$IMG" --out "$TMP" >/dev/null 2>&1 || die "unpack_bootimg не смог разобрать образ"
    RD_SIZE=$(stat -c%s "$TMP/ramdisk" 2>/dev/null || echo 0)
    echo "  ramdisk распакован: $RD_SIZE байт"
    (( RD_SIZE > 100000 )) || die "ramdisk подозрительно мал ($RD_SIZE) — образ, похоже, битый"
  else
    echo "  unpack_bootimg не найден — пропускаю (установите android-tools / mkbootimg)"
  fi
fi

step "прошивка"
fastboot flash "$PART" "$IMG" 2>&1 | sed 's/^/  /'

step "проверка после прошивки"
echo "  ВАЖНО: сравнивать md5 надо ПОСЛЕ завершения записи, а не сразу по OKAY."

# Перечитать раздел и сравнить. Для boot-подобных разделов делаем это через
# unpack_bootimg по дампу, если доступен fastboot fetch.
if fastboot fetch "$PART" /tmp/verify_$PART.bin >/dev/null 2>&1; then
  FETCHED_MD5=$(md5sum /tmp/verify_$PART.bin | cut -d' ' -f1)
  echo "  прочитано:  $FETCHED_MD5"
  echo "  ожидалось:  $IMG_MD5"
  if [[ "$FETCHED_MD5" == "$IMG_MD5" ]]; then
    echo "  СОВПАДАЕТ — прошивка состоялась"
  else
    echo "  НЕ СОВПАДАЕТ — разбор по 04-BOOTLOADER-BUG.md:"
    echo "    1) fetch не проверяет, что запись состоялась"
    echo "    2) сравнение по md5 без учёта момента записи"
    echo "    3) сравнение образов разной раскладки по одинаковым смещениям"
    echo "    4) контрольный опыт с другой методикой (другой раздел, другой размер)"
    die "прошивка не подтверждена"
  fi
  rm -f "/tmp/verify_$PART.bin"
else
  echo "  fetch недоступен — сверьте вручную:"
  echo "    fastboot getvar $PART:size"
  echo "    после загрузки: cat /proc/1/comm  → должен быть 'init'"
  echo "  и дополнительно: unpack_bootimg --boot_img <дамп> --out /tmp/chk"
fi

cat <<'EOF'

Дальше:
  cat /proc/1/comm        → init        (наш MOG-1)
  cat /proc/1/exe         → /init
  dmesg | grep -i watchdog
  raven-console --status  → DRM, sshd, диск
EOF
