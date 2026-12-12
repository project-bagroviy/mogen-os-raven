#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# build-boot.sh — собрать boot.img для MOG-1.
#
# ramdisk (MOG-1 + wdt_disable.ko + term + модули) → mkbootimg (header v4)
# → avbtool add_hash_footer (ровно 64 МБ).
#
# Использование:
#   ./build/build-boot.sh --kernel <path/to/kernel> --modules <dir> \
#                         [--out <path>] [--os-version <A.B.C>]
#
# По умолчанию берёт:
#   kernel  raven/unpacked/boot/kernel (распакованный стоковый)
#   модули  raven/out/lib/modules или raven/ramdisk_new/lib/modules
#
# НЕ прошивает ничего. Прошивка — отдельно, затем verify-flash.sh.

set -euo pipefail

PARTITION_SIZE=67108864   # ровно размер раздела boot
HEADER_VERSION=4
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

KERNEL=""
MODULES=""
OUT=""
WORK=""
# Android 16 (Raven стоковый) — значение по умолчанию; переопределяется
# --os-version. Формат A.B.C (mkbootimg --os_version принимает a.b.c, где
# a=major<<14 | b=minor<<7 | c=patch — передаём строкой "16.0.0").
OS_VERSION="16.0.0"

usage() { sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit "${1:-0}"; }

while [[ $# -gt 0 ]]; do
  case "$1" in
    --kernel)     KERNEL="$2";     shift 2 ;;
    --modules)    MODULES="$2";    shift 2 ;;
    --out)        OUT="$2";        shift 2 ;;
    --os-version) OS_VERSION="$2"; shift 2 ;;
    -h|--help)    usage 0 ;;
    *) echo "неизвестный аргумент: $1" >&2; usage 1 ;;
  esac
done

die() { echo "ОШИБКА: $*" >&2; exit 1; }
step() { printf '\n=== %s\n' "$*"; }

# --- инструменты -------------------------------------------------------------
step "проверка инструментов"
for tool in mkbootimg avbtool cpio lz4 md5sum; do
  command -v "$tool" >/dev/null 2>&1 || die "нет $tool в PATH"
  echo "  ok: $tool"
done

# --- входные данные ----------------------------------------------------------
KERNEL="${KERNEL:-$REPO/raven/unpacked/boot/kernel}"
if [[ -z "$MODULES" ]]; then
  for cand in "$REPO/raven/out/lib/modules" "$REPO/raven/ramdisk_new/lib/modules"; do
    [[ -d "$cand" ]] && { MODULES="$cand"; break; }
  done
fi
[[ -f "$KERNEL" ]] || die "нет ядра: $KERNEL"
[[ -d "$MODULES" ]] || die "нет каталога модулей: ${MODULES:-<не найден>}"

OUT="${OUT:-$REPO/out/mog1.img}"
mkdir -p "$(dirname "$OUT")"

step "входные данные"
echo "  ядро:    $KERNEL ($(stat -c%s "$KERNEL") байт)"
echo "  модули:  $MODULES ($(find "$MODULES" -name '*.ko' | wc -l) шт)"
echo "  выход:   $OUT"

# --- init --------------------------------------------------------------------
step "сборка MOG-1"
BIN="$REPO/init/mog1"
if [[ ! -x "$BIN" ]] || [[ "$REPO/init/mog1.c" -nt "$BIN" ]]; then
  make -C "$REPO" init || die "сборка init не удалась"
fi
[[ -x "$BIN" ]] || die "нет бинаря $BIN"

# --- ramdisk -----------------------------------------------------------------
step "сборка initramfs"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
RD="$WORK/ramdisk"
mkdir -p "$RD/lib/modules"

cp "$BIN" "$RD/init"
# терминал на экране: собранный term, иначе готовый из ramdisk_new
if [[ -x "$REPO/display/term" ]]; then
  cp "$REPO/display/term" "$RD/term_final"
elif [[ -f "$REPO/raven/ramdisk_new/term_final" ]]; then
  cp "$REPO/raven/ramdisk_new/term_final" "$RD/term_final"
else
  echo "  ВНИМАНИЕ: term_final не найден — образ будет без терминала" >&2
fi

# wdt_disable.ko — обязателен, иначе watchdog сбросит систему через 60-247 с
WDT="$REPO/kernel-mods/wdt_disable/wdt_disable.ko"
[[ -f "$WDT" ]] || die "нет $WDT — соберите: make wdt"
cp "$WDT" "$RD/wdt_disable.ko"

cp -a "$MODULES/." "$RD/lib/modules/"
[[ -f "$RD/lib/modules/modules.load" ]] || die "нет modules.load в модулях"

echo "  /init              $(stat -c%s "$RD/init") байт"
echo "  /wdt_disable.ko    $(stat -c%s "$RD/wdt_disable.ko") байт"
echo "  модулей            $(find "$RD/lib/modules" -name '*.ko' | wc -l)"

# --- упаковка ----------------------------------------------------------------
step "cpio + lz4"
CPIO="$WORK/ramdisk.cpio"
( cd "$RD" && find . -print0 | cpio --null -o -H newc --quiet ) > "$CPIO"
lz4 -l -12 --favor-decSpeed "$CPIO" "$WORK/ramdisk.lz4" >/dev/null
echo "  ramdisk.lz4        $(stat -c%s "$WORK/ramdisk.lz4") байт"

# --- boot.img ----------------------------------------------------------------
step "mkbootimg (header v$HEADER_VERSION)"
IMG="$WORK/boot.img"
mkbootimg \
  --kernel "$KERNEL" \
  --ramdisk "$WORK/ramdisk.lz4" \
  --header_version "$HEADER_VERSION" \
  --pagesize 4096 \
  --os_version "$OS_VERSION" \
  --os_patch_level 2025-01 \
  --output "$IMG"

# --- AVB ---------------------------------------------------------------------
step "AVB-подпись (add_hash_footer, 64 МБ)"
# Раздуть до ровно PARTITION_SIZE: avbtool допишет футер, но образ должен
# занимать ровно размер раздела.
SIZE=$(stat -c%s "$IMG")
if (( SIZE > PARTITION_SIZE )); then
  die "образ $SIZE больше раздела $PARTITION_SIZE"
fi
truncate -s "$PARTITION_SIZE" "$IMG"

avbtool add_hash_footer \
  --image "$IMG" \
  --partition_name boot \
  --partition_size "$PARTITION_SIZE" \
  --hash_algorithm sha256

cp "$IMG" "$OUT"

# --- проверка ----------------------------------------------------------------
step "проверка результата"
ACTUAL=$(stat -c%s "$OUT")
[[ "$ACTUAL" -eq "$PARTITION_SIZE" ]] || die "размер $ACTUAL != $PARTITION_SIZE"
avbtool verify_image --image "$OUT" >/dev/null || die "AVB verify не прошёл"
echo "  размер:  $ACTUAL (ожидалось $PARTITION_SIZE)  ok"
echo "  AVB:     verify_image ok"
echo "  md5:     $(md5sum "$OUT" | cut -d' ' -f1)"
echo "  путь:    $OUT"

cat <<'EOF'

Дальше:
  1. fastboot erase misc            # иначе bootonce-bootloader уведёт в fastboot
  2. fastboot flash boot_a <образ>
  3. build/verify-flash.sh boot_a <образ>   # ОБЯЗАТЕЛЬНО
EOF
