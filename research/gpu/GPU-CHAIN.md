# GPU: цепочка зависимостей и самый быстрый путь к ускорению

> **Снято с устройства 07.12.2026**, Debian 12, ядро `6.1.134-android14-11-g66e758f7d0c0-ab13748739`.
> Каждое утверждение подкреплено командой. Схема: `mali-chain.drawio` (открыть в
> https://app.diagrams.net или в расширении для VS Code).

## Что найдено на устройстве

| Проверка | Команда | Результат |
|---|---|---|
| mali отложен | `ls /sys/kernel/debug/devices_deferred` | `1c500000.mali` |
| устройство ждёт | `cat /sys/devices/platform/1c500000.mali/supplier:*` | `waiting_for_supplier` |
| драйвера нет | `ls /sys/devices/platform/1c500000.mali/driver` | No such file |
| power-домены живы | `ls 17461e00.pd-g3d/driver` | → `exynos-pd` |
| devlink готов | `cat /sys/class/devlink/*mali*/status` | `available` |
| OPP в DT | `ls /proc/device-tree/mali@1C500000/operating-points-v2` | **нет** НЕТ |
| `gpu_opp.ko` на диске | `find /lib/modules -name 'gpu_opp*'` | **пусто** НЕТ |
| `mali_devices.ko` | `find /lib/modules -name 'mali_devices*'` | **пусто** НЕТ |
| `mali_pixel.ko` | `lsmod` | загружен |
| температура | `thermal_zone type=G3D` | 39 °C (порог 45 °C) |

## Ключевой вывод: ложный блокер снят

Ранее считалось, что отказ в power-domains. **Это не так.** Оба домена
(`pd-g3d`, `pd-embedded_g3d`) привязаны к `exynos-pd`, а `devlink` в состоянии
`available`. Значит цепочка рвётся **не на них**.

Реальных блокера два:

1. **OPP table отсутствует.** В DT есть `gpu_dvfs_table_v2` (вендорский формат),
   но нет стандартного `operating-points-v2`, который ищет `_find_opp_table()`.
   Отсюда `-19` (`ENODEV`), `-EPROBE_DEFER`, устройство в `devices_deferred`.
2. **`mali-mgm` не зарегистрирован.** В DT он есть как phandle `0x3f`, но
   platform device не создан — значит `platform_get_drvdata() == NULL`
   в `mali_kbase_mem.c:1471`.

## Почему это «самый быстрый путь»

Исходники обоих модулей **уже написаны** и лежат в `hw/` проекта:

```
hw/gpu_opp/gpu_opp.c          — dev_pm_opp_add() для pd-g3d/embedded_g3d
hw/mali_devices/mali_devices.c — регистрация mali-mgm, mali-pcm, mali-pma
```

Они **не были собраны**: на диске есть `.o`, но нет `.ko`. Дерево ядра на хосте
присутствует и совпадает по версии:

```
<local>/toolchain/kernel-common/  → VERSION=6 PATCHLEVEL=1 SUBLEVEL=134
                               Module.symvers есть (938 КБ, 7 mali-символов)
```

То есть работа сводится к **`make modules` + `insmod`**, без пересборки ядра
и без перепрошивки.

## Порядок действий

```bash
# 1. собрать (на хосте, не на телефоне)
cd <local>/MOGEN-OS/hw/mali_devices && make
cd <local>/MOGEN-OS/hw/gpu_opp     && make

# 2. залить на телефон
scp *.ko root@192.168.7.2:/tmp/

# 3. загрузить в правильном порядке
insmod /tmp/mali_devices.ko    # сначала устройства
insmod /tmp/gpu_opp.ko         # потом OPP-таблица

# 4. проверить
ls /sys/kernel/debug/devices_deferred   # mali должен исчезнуть
ls /dev/mali0                            # должен появиться
cat /sys/devices/platform/1c500000.mali/power/runtime_status
```

## Что дальше, когда `/dev/mali0` появится

Userspace-часть (блоб `libGLES_mali.so` 52 МБ, r48p0) уже извлечена
в `research/gpu/stage0/`. Нужен smoke-тест:

```
dlopen("libGLES_mali.so") → eglGetDisplay → eglInitialize → glGetString(GL_RENDERER)
```

Файл `blob_smoke.c` из `PLAN.md` **не сохранился** — его надо написать заново
(~60 строк). Если блоб стартует, следующий шаг — переключить `phoc`
с `WLR_RENDERER=pixman` на GLES.

## Что НЕ заработает и почему

| Путь | Почему тупик |
|---|---|
| **Panfrost** | `CONFIG_DRM_PANFROST=y`, но G78 (0x9000+) отсутствует в таблице моделей (максимум G57). Нужен порт `hw_features`/`hw_issues` — недели работы |
| **libhybris** | падает на ARM64 relocations в `tlsdesc_resolver.S`; без него vendor-блоб не подключить к glibc |
| **VT** | `CONFIG_VT` = 0 в ядре. Пока VT нет, phoc не возьмёт DRM напрямую и останется headless — но это **не мешает** GLES-рендеру, только транспорту кадров |

## Ограничение по времени

Всё это выполняется **без прошивки** — только `insmod`. Если модуль неправильный,
последствие — ошибка загрузки модуля или `Oops`, лечится перезагрузкой.
Ядро и `boot_a` не затрагиваются.
