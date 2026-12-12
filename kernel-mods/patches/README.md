# patches/ — патч `ufs-exynos-gs.ko` (обход FMP panic)

## Зачем

`ufs-exynos-gs.ko` при probe вызывает `panic("FMP self test failed")` —
антитампер Google: метаданные FIPS привязаны к верифицированной загрузке.
Параметр `use_hw_keys=false` **не помогает**.

```
reset message: KP: FMP self test failed
Reboot reason: 0xbaba - Kernel PANIC
```

Без этого патча UFS не поднимается, `sda*` не появляется, Debian не монтируется.

## Что патчится

Четыре условных перехода к panic заменяются на `NOP` (`0xd503201f`):

| Смещение | Было | Стало | Функция |
|---|---|---|---|
| `0xa00c` | `cbnz w0, <fail>` | `NOP` | `exynos_ufs_swkeys_fips_self_test` |
| `0x29d0` | `cbnz x8, 2a48` | `NOP` | `pixel_ufs_ise_self_test` |
| `0x29dc` | `cbnz w0, 2a54` | `NOP` | `pixel_ufs_ise_self_test` (это и есть FMP) |
| `0x2a1c` | `cbnz x8, 2a60` | `NOP` | `pixel_ufs_ise_self_test` |

## Критически важно

Патчить именно `cbnz`, а **НЕ** `bl panic` (смещения `0x2a50`, `0x2a5c`, `0x2a68`).

У `cbnz` нет релокаций — замена безопасна. Если тронуть `bl panic`, ядро
применит релокацию `R_AARCH64_CALL26` поверх `NOP` и превратит его в `BRK`:

```
(NOP & ~0x03ffffff) | imm26 = 0xd4000000 | imm26 = 0xd4c006db
```

Результат — `Oops - Undefined instruction`.

## Ожидаемый результат

```
md5 4eff58aefdc46054e90c033925515f7f   ufs-exynos-gs.ko (патченный)
```

## Статус: скрипт отсутствует в репозитории

Структура предусматривает `patch_ufs_fmp.py`, но **на хосте его нет** —
поиск по `MOGEN-OS/` и `raven/` не нашёл ни скрипта, ни кода патчинга.
Готовый патченный `.ko` существует только внутри образа/архивов.

Восстановить из отчётов (`docs/history/02-CHRONOLOGY.md`, §15 ноября) или
написать заново по таблице выше. Пока `boot-img` полагается на **готовый**
`ufs-exynos-gs.ko` из `raven/out/lib/modules/`.

## Расхождение в документации

`01-MANIFEST.md` и `07-BREAKTHROUGH.md` §5 описывают один и тот же патч,
но формулировки про `.rela.text` расходятся:

- `07-BREAKTHROUGH.md` §5: «переписать записи `.rela.text` на тип `R_AARCH64_NONE`»
- `01-MANIFEST.md`: «патч требует фикспоинта…», без упоминания типа релокации

Уточнить при вычитке документации.
