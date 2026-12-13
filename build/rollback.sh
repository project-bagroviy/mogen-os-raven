#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# rollback.sh — откат устройства к СТОКОВЫМ образам Google (Android 16 + KernelSU).
#
# Возвращает boot-разделы к заводскому Google (убирает MOG-1 с boot_a).
# Актуальное состояние (см. MOGEN-TRUE/RU/12-BACKUPS.md):
#   boot_a        = /dev/sda13, содержит МОГ-1 (md5 8b8890d6) — откатывается к стоку
#   стоковый boot = md5 785e52a6 (сейчас присутствует в boot_b = /dev/sda21)
#   vendor_boot_a (сток) = md5 a17cbe84
#   vbmeta_a     = СТОКОВЫЙ md5 требуется сверить на устройстве (раздел не в sda-нумерации)
#
# Скрипт БЛОКИРУЕТ прошивку при несовпадении md5 файла-образа с эталоном.
# Без --confirm ничего не прошивается.
#
# Использование:
#   ./build/rollback.sh --dry-run            # показать план, ничего не шить
#   ./build/rollback.sh --confirm            # реально прошить все разделы
#   ./build/rollback.sh --boot-only --confirm # только boot_a

set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DRY=1            # по умолчанию НЕ шьём
BOOT_CONFIRM=0
BOOT_ONLY=0

for a in "$@"; do
  case "$a" in
    --dry-run)   DRY=1 ;;
    --confirm)   DRY=0; BOOT_CONFIRM=1 ;;
    --boot-only) BOOT_ONLY=1 ;;
    -h|--help)   sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "неизвестный аргумент: $a" >&2; exit 1 ;;
  esac
done

die() { echo "ОШИБКА: $*" >&2; exit 1; }
step() { printf '\n=== %s\n' "$*"; }

BACKUPS_DIR="$REPO/raven/backup"
SPECS=(
  "boot_a|$BACKUPS_DIR/boot_a.img|785e52a6535416ba93e3ca2aaf472a58"
  "vendor_boot_a|$REPO/raven/backup/vendor_boot_a.img|a17cbe84aca2b419ca977497fd40b305"
  # vbmeta_a исключён: стоковый md5 не установлен (раздел не в sda-нумерации,
  # см. 12-BACKUPS.md §«Не определено»). Откат vbmeta — только после сверки md5.
)
[[ "$BOOT_ONLY" -eq 1 ]] && SPECS=("${SPECS[@]:0:1}")

step "проверка образов (БЕЗ прошивки)"
FOUND=()
FAILED=0
for spec in "${SPECS[@]}"; do
  IFS='|' read -r part file want <<< "$spec"
  if [[ ! -f "$file" ]]; then
    echo "  ОТСУТСТВУЕТ: $part -> $file"; FAILED=1; continue
  fi
  have=$(md5sum "$file" | cut -d' ' -f1)
  if [[ "$have" == "$want" ]]; then
    echo "  ok : $part  md5 $have"
    FOUND+=("$spec")
  else
    echo "  СТОП: $part  md5 $have != ожидаемый $want  -> НЕ шьём"
    FAILED=1
  fi
done

[[ "$FAILED" -eq 1 ]] && die "одно или более несовпадений md5. Прошивка заблокирована."

[[ ${#FOUND[@]} -gt 0 ]] || die "нет ни одного валидного образа для отката"
command -v fastboot >/dev/null || die "нет fastboot в PATH"

step "план"
for spec in "${FOUND[@]}"; do
  IFS='|' read -r part file _ <<< "$spec"
  echo "  fastboot flash $part $(basename "$file")"
done

if [[ "$DRY" -eq 1 ]] || [[ "$BOOT_CONFIRM" -eq 0 ]]; then
  echo
  echo "Сухой прогон: ничего не прошито. Для реальной прошивки добавь --confirm."
  exit 0
fi

step "прошивка (стоковые образы)"
for spec in "${FOUND[@]}"; do
  IFS='|' read -r part file _ <<< "$spec"
  echo "--- $part"
  fastboot flash "$part" "$file" 2>&1 | sed 's/^/  /'
done

step "после отката"
cat <<'EOF'
  fastboot reboot

  Это вернёт устройство к СТОКОВОМУ Android (KernelSU). MOG-1 перестанет
  управлять DEVICE на этом разделе. Для повторного запуска MOG-OS — см.
  MOGEN-TRUE/RU/12-BACKUPS.md и гайд сборки.
EOF
