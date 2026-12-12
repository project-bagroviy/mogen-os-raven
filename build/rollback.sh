#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# rollback.sh — вернуть устройство в рабочее состояние тремя разделами.
#
# Порядок и md5 из docs/current/12-BACKUPS.md и MANIFEST:
#   boot_a       785e52a6535416ba93e3ca2aaf472a58
#   vendor_boot  a17cbe84aca2b419ca977497fd40b305
#   vbmeta       7d39f9714cbba3207cd83148eb8b5972
#
# Использование:
#   ./build/rollback.sh              # все три раздела
#   ./build/rollback.sh --dry-run    # показать, что будет сделано
#   ./build/rollback.sh --boot-only  # только boot_a

set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DRY=0
BOOT_ONLY=0

for a in "$@"; do
  case "$a" in
    --dry-run)   DRY=1 ;;
    --boot-only) BOOT_ONLY=1 ;;
    -h|--help)   sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "неизвестный аргумент: $a" >&2; exit 1 ;;
  esac
done

die() { echo "ОШИБКА: $*" >&2; exit 1; }
step() { printf '\n=== %s\n' "$*"; }

# Раздел → файл → ожидаемый md5
BACKUPS_DIR="$REPO/raven/backup"
SPECS=(
  "boot_a|$BACKUPS_DIR/boot_a.img|785e52a6535416ba93e3ca2aaf472a58"
  "vendor_boot_a|$REPO/kt1/out/vb_DEB.img|a17cbe84aca2b419ca977497fd40b305"
  "vbmeta_a|$REPO/kt1/out/vbm_DEB.img|7d39f9714cbba3207cd83148eb8b5972"
)
[[ "$BOOT_ONLY" -eq 1 ]] && SPECS=("${SPECS[@]:0:1}")

step "проверка бэкапов"
FOUND=()
for spec in "${SPECS[@]}"; do
  IFS='|' read -r part file want <<< "$spec"
  if [[ ! -f "$file" ]]; then
    echo "  ОТСУТСТВУЕТ: $part → $file"
    continue
  fi
  have=$(md5sum "$file" | cut -d' ' -f1)
  if [[ "$have" == "$want" ]]; then
    echo "  ok: $part  md5 $have"
    FOUND+=("$spec")
  else
    echo "  ВНИМАНИЕ: $part md5 $have != ожидаемый $want"
    FOUND+=("$spec")
  fi
done

[[ ${#FOUND[@]} -gt 0 ]] || die "нет ни одного файла для отката"
command -v fastboot >/dev/null || die "нет fastboot в PATH"

step "план"
for spec in "${FOUND[@]}"; do
  IFS='|' read -r part file _ <<< "$spec"
  echo "  fastboot flash $part $(basename "$file")"
done

if [[ "$DRY" -eq 1 ]]; then
  echo
  echo "dry-run: ничего не прошито."
  exit 0
fi

step "прошивка"
for spec in "${FOUND[@]}"; do
  IFS='|' read -r part file _ <<< "$spec"
  echo "--- $part"
  fastboot flash "$part" "$file" 2>&1 | sed 's/^/  /'
done

step "после отката"
cat <<'EOF'
  fastboot reboot

  Проверка:
    cat /proc/1/comm        → должно вернуться штатное поведение
                              (после отката boot_a — не 'init' от MOG-1)
    Проверить, что раздел прошился, а не только «OKAY»:
      build/verify-flash.sh boot_a raven/backup/boot_a.img

  Если откат не помог — заводская прошивка:
    <local>/Downloads/raven-factory.zip (3.2 ГБ, не трогать)
EOF
