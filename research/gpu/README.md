# research/gpu/ — разведка Mali-G78 MP20

Исследовательский каталог. Здесь только **чтение и снимки**, не сборка.

## Рамка

| Параметр | Значение |
|---|---|
| GPU | Mali-G78 MP20 (Valhall, r48p0) |
| Платформа | Tensor GS101, Pixel 6 Pro (raven) |
| Ядро | GKI 6.1.134, `CONFIG_DRM_PANFROST=y`, `CONFIG_MODVERSIONS=y` |
| Прошивка вендора | `libGLES_mali.so` (52 МБ, r48p0 Valhall JM), `vulkan.mali.so`, `gralloc.default.so` |

**Важно:** имена «Exynos 2100» и «GS101» часто путают. GS101 — это Tensor,
и ветки драйверов у них разные. Всё в этом каталоге относится к **GS101**.

## Текущее состояние

Mali-G78 обнаружен, `mali_kbase` загружен, но инициализация **отложена**:

```
OPP table not found (-19)
       ↓
Memory group manager is not ready
       ↓
Device initialization Deferred
```

`1c500000.mali` в `devices_deferred`. Причина: `platform_get_drvdata(pdev) == NULL`
в `mali_kbase_mem.c:1471` — драйвер MGM не привязан к устройству.

**Важно (из отчёта G-A, 2026-12-04):** премиса «ABI модулей не совпадает с ядром»
**не подтвердилась** — сверка `__versions` стокового `mali_pixel.ko` дала
DIFF 0 из 59. Пересборка модулей не нужна; отказ в probe-цепочке.

## Дорожки (PLAN §5)

| | Содержание | Статус |
|---|---|---|
| **A** | Mesa Panfrost с бэкендом kbase | НЕТ невозможно: G78 нет в таблице моделей Panfrost (max G57) |
| **B** | `libGLES_mali.so` + libhybris | возможно, но сборка libhybris падает на ARM64 relocations |
| **C** | Panfrost (ядерный DRM) + Mesa | НЕТ блокировано: нужен порт таблицы моделей (недели) |
| **D** | Порт `mali_kbase`-интерфейса в userspace | НЕТ бессмысленно без A |

## stage0/ — read-only снимки

Снимки состояния с устройства на момент разведки:

```
01_dmesg_boot.txt      02_deferred.txt      04_modules.txt
01_dmesg_full.txt      02_dmesg_gpu.txt     05_kbase.txt
01_dmesg_mali.txt      03_deferred.txt      06_dt_gpu.txt
01_state.txt           07_platform_details.txt
09_clk.txt  09_pd.txt  10_kernel_config.txt  11_dma_heap.txt
12_thermal.txt  13_version.txt  T1_1_dmesg_order.txt
STAGE_REPORT.md  gpu-recon/
```

`symvers-g66e.txt` (эталон 8108 строк) и скрипты разбора — в `stage2/`
исходного проекта, сюда не переносились.

### Два прогона recon (дубли снимков)

`stage0/` содержит снимки **двух независимых прогонов** разведки; файлы одного
и того же источника продублированы в двух именованиях:

| Прогон | Расположение | Именование | Полнота |
|---|---|---|---|
| 1 | `stage0/` (корень) | `NN_<snake_case>.txt` | базовый набор (01–13) |
| 2 | `stage0/gpu-recon/` | `NN-<kebab-case>.txt` | расширенный: добавлены `08-devlink.txt`, `14-vendor-modules.txt`, `15-mog1-load-order.txt`, `live.dtb`, `live.dts`, каталоги `kbase-uapi/` и `vendor/` |

Актуальным считайте **`gpu-recon/`** (прогон 2): он содержит надмножество
снимков прогона 1. Файлы прогона 1 (`NN_*.txt` в корне `stage0/`) сохранены как
исходные research-данные и **не удаляются**; при расхождении одноимённых снимков
ориентируйтесь на версию из `gpu-recon/`.

## Что дальше

Актуальные документы каталога:

| Файл | Что |
|---|---|
| `GPU-CHAIN.md` | точная цепочка отказа и команды сборки (07.12.2026) |
| `mali-chain.drawio` / `mali-chain-ru.drawio` | схема для draw.io (EN / RU) |
| `mali-chain.png` / `mali-chain-ru.png` | те же схемы картинкой (RU — 3840×2160) |
| `Module.symvers.device` | таблица CRC со стоковых `.ko` с устройства (3239 символов) |
| `09-GPU.md` | **устаревший** документ от 27.11.2026, содержит ошибки |
| `09-GPU-REVIEW.md` | разбор: что в 09 правда, что ложь |

**Приоритет на 07.12.2026:** модули `mali_devices.ko` и `gpu_opp.ko` собраны
с правильными CRC и vermagic. Следующий шаг — загрузить их на устройстве
(`insmod mali_devices.ko`, затем `gpu_opp.ko`) и проверить, выходит ли
`1c500000.mali` из `devices_deferred`. Загрузка пока не подтверждена:
телефон разрядился до проверки.
