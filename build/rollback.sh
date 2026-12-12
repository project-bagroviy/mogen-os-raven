#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# rollback.sh — откат устройства к СТОКОВЫМ образам Google (не к MOG-1).
#
# ВАЖНО: это НЕ восстановление MOG-OS-стек. Текущее состояние устройства —
# стоковая прошивка Google (Android 16 + KernelSU), поверх которой MOG-1
# стартует нештатным образом (см. MOGEN-TRUE/RU/12-BACKUPS.md, «СВЕРКА»).
# Этот скрипт возвращает разделы к стоковым md5, то есть к заводскому Android.
#
# md5 — сверены с /dev/sdaN 2026-12-12 (см. 12-BACKUPS.md):
#   boot_a       785e52a6535416ba93e3ca2aaf472a58  (сток Android+KernelSU)
#   vendor_boot  a17cbe84aca2b419ca977497fd40b305  (сток vendor_boot)
#   vbmeta       7d39f9714cbba3207cd83148eb8b5972  (сток vbmeta)
#
# Скрипт БЛОКИРУЕТ прошивку, если md5 файла-образа не совпадает с ожидаемым:
# никакого "шить даже при расхождении". Без --confirm ничего не прошивается.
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
  "vendor_boot_a|$REPO/kt1/out/vb_DEB.img|a17cbe84aca2b419ca977497fd40b305"
  "vbmeta_a|$REPO/kt1/out/vbm_DEB.img|7d39f9714cbba3207cd83148eb8b5972"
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
