#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# gen-modules-load.sh — сгенерировать /lib/modules/modules.load из каталога .ko.
#
# MOG-1 (init/mog1.c) читает /lib/modules/modules.load построчно, каждую строку
# воспринимает как имя модуля (basename с опциональным `.ko`), подставляет
# путь /lib/modules/<base>.ko и грузит через finit_module() в 6 проходов
# (порядок строк = порядок попыток). Файл НЕ хранится в git (берётся из
# стокового ramdisk устройства), поэтому восстанавливается этим скриптом.
#
# Вход:  каталог с распакованными стоковыми модулями (flat: *.ko в одном
#        каталоге, как /lib/modules/$(uname -r) в ramdisk; либо vendor_dlkm/
#        vendor из распаковки super — см. build/fetch-blobs.md).
# Выход: modules.load — по одному basename (без .ko) на строку, в
#        детерминированном порядке (LC_ALL=C sort), с заголовком-комментарием.
#
# Использование:
#   ./build/gen-modules-load.sh <каталог_с_ko> [выходной_файл]
#   MODDIR=/path/to/raven/out/lib/modules
#   ./build/gen-modules-load.sh "$MODDIR" "$MODDIR/modules.load"
#
# БЕЗ свалена — по умолчанию каталог ищется как
#   raven/out/lib/modules | raven/ramdisk_new/lib/modules  (как build-boot.sh)
#
# Примечание о ПОРЯДКЕ:
#   find+sort дают посимвольный (алфавитный) порядок, НЕ стоковый порядок
#   загрузки (rfkill -> cfg80211 -> bcmdhd4389 и т.п., см. fetch-blobs.md).
#   Скрипт выводит WARNING; для bit-identical .load берётся стоковый файл с
#   устройства (см. BUILD-GUIDE.md §4), этот скрипт — восстановление/заглушка
#   для случая, когда порядок не критичен (mog1.c делает 6 проходов).
#
# НЕ выдумывает список: если *.ko не найдены — падает с ошибкой, ничего не генерирует.

set -euo pipefail

die() { echo "ОШИБКА: $*" >&2; exit 1; }

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

MODDIR="${1:-}"
OUT="${2:-}"

# --- выбор каталога по умолчанию (как в build-boot.sh) ------------------------
if [[ -z "$MODDIR" ]]; then
  for cand in "$REPO/raven/out/lib/modules" "$REPO/raven/ramdisk_new/lib/modules"; do
    [[ -d "$cand" ]] && { MODDIR="$cand"; break; }
  done
fi
[[ -n "$MODDIR" && -d "$MODDIR" ]] || die "нет каталога модулей: ${MODDIR:-<укажите аргументом>}"

OUT="${OUT:-$MODDIR/modules.load}"

# --- собрать список .ko -------------------------------------------------------
# Поиск рекурсивный (vendor_dlkm кладёт .ko во вложенные lib/modules/*/),
# basename без суффикса .ko, детерминированный порядок.
mapfile -t NAMES < <(
  find "$MODDIR" -type f -name '*.ko' -printf '%f\n' \
    | sed 's/\.ko$//' \
    | LC_ALL=C sort -u
)

(( ${#NAMES[@]} > 0 )) || die "в $MODDIR не найдено ни одного .ko — ничего не сгенерировано"

echo "модулей найдено: ${#NAMES[@]}"

# --- записать modules.load ----------------------------------------------------
{
  echo "# modules.load — сгенерировано $(date -u +%Y-%m-%dT%H:%M:%SZ) скриптом build/gen-modules-load.sh"
  echo "# Каталог: $MODDIR"
  echo "# ВНИМАНИЕ: порядок посимвольный (LC_ALL=C sort), НЕ стоковый порядок загрузки."
  echo "# Для bit-identical восстановления возьмите стоковый modules.load с устройства"
  echo "# (см. BUILD-GUIDE.md §4 «Как восстановить modules.load»)."
  for n in "${NAMES[@]}"; do
    printf '%s\n' "$n"
  done
} > "$OUT"

echo "записано: $OUT ($(wc -l < "$OUT") строк, ${#NAMES[@]} модулей + заголовок)"

# Официально-подобный контроль: ожидаем 204 модуля на Raven (Android 16).
# Это НЕ жёсткая ошибка — каталог может быть частичным.
if (( ${#NAMES[@]} != 204 )); then
  echo "ВНИМАНИЕ: найдено ${#NAMES[@]} модулей, ожидалось 204 (стоковый Raven)"
  echo "         — список может быть неполным; сравните со стоковым modules.load."
fi
