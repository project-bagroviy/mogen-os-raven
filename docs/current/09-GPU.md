# MOGEN OS on Raven Powered by MOG-1

### Project Bagroviy. Pixel 6 Pro

> **Дисклеймер.** Документы подготовлены с использованием агентных ИИ-систем
> (DeepSeek Harness; модели `deepseek-v4-pro` и `deepseek-flash`). ИИ выполнял
> анализ логов, генерацию кода, сборку образов и прошивку под управлением
> оператора. Технические утверждения проверены на живом устройстве и подтверждены
> цитатами команд. Документ не является независимо рецензированной публикацией;
> авторство ИИ влияет на стиль и структуру изложения. Архитектурные решения
> и решения о прошивке принимал оператор.

---

> ### СТАТУС: ПРОТОКОЛ PROBE ПРОЙДЕН ДО P5, ДРАЙВЕР MESA СОБРАН С KBASE (9 декабря 2026)
>
> Два прорыва за сессию 8-9 декабря. Первый: протокол `kbase` проверен на живом
> устройстве до шага `P5 JOB_SUBMIT` включительно. Второй: драйвер
> `libvulkan_panfrost.so` собран под ARM с поддержкой `kbase`, тогда как
> предыдущая сборка шла без неё и не увидела бы GPU вообще.
>
> | Уровень | Состояние |
> |---|---|
> | Модуль `mali_kbase` | загружается |
> | Модуль `mali_pixel` | загружается |
> | Драйвер `mali-mgm` привязан | да, через `drivers_probe` в `gpu-init` |
> | Probe `mali_kbase` | завершён; имя в dmesg (`mali0`/`mali1`) меняется между загрузками (см. 8.1) |
> | `/dev/maliN` | имя и номер минора НЕСТАБИЛЬНЫ между загрузками (см. 8.1) |
> | Правильная проверка | только `ioctl VERSION_CHECK`; `open()` настоящий узел от пустышки не отличает |
> | Протокол `open`..`JOB_SUBMIT` | проходит: `kernel=11.0`, 749 байт свойств |
> | `P6 wait event` | не подтверждён: отправлен пустой атом `jc=0` |
> | `libGLES_mali.so` | требует Android-рантайм, путь закрыт |
> | Mesa + Gallium с `kbase` | **проверен на железе**: GL-контекст создаётся, `GL_RENDERER=Mali-G68 MC20`, ES 3.1; отрисовки нет (см. 8.5) |
> | `PRODUCT_ID` | `RAW_GPU_ID=0x92020010` -> `PAN_PROD_ID(9,2,2)=0x090202`; запись добавлена, GPU опознан (см. 8.3) |
> | Phosh на GPU | нет, работает через pixman |
>
> Мощность: батарея 1%, напряжение падало до 3.03 В, ток разряда 1.31 А.
> После остановки оболочки разряд упал до 0.11 А, затем пошёл заряд +443 мА.

> ### УТОЧНЕНИЕ 10 декабря 2026
>
> Блок «СТАТУС» выше описывает состояние на 9 декабря. На 10 декабря
> `kbase_open` после штатной перезагрузки снова **работает** (`VERSION_CHECK`
> `11.49`), `gl_smoke` **доходит до draw**, но fragment job падает
> `0x58 DATA_INVALID_FAULT` (`Page fault AS0 VA 0`, `source 0x2270/0x270,
> Shader core, fsdc`); кадра нет (P9 = 135/65536). Подробности и следующий
> шаг — §8.6 «Состояние T-03 на 2026-12-10».
> [ОБНОВЛЕНО 2026-12-10 15:55] Причина `0x58` найдена и исправлена
> (смещения ShaderEnv); `0x58` относился к заданию slot 1 (вершина/тилер),
> фрагментное задание — `0x04 TERMINATED`, кадра нет, P9 = 190/65536.
> См. §8.6, «Уточнение 15:55».

---

# Документ 09: GPU (Mali-G78 MP20) — рабочее состояние

**Ревизия 07.12.2026.** Документ описывает текущее рабочее состояние подсистемы
GPU. Предыдущая версия от 27.11.2026 содержала ложные утверждения и заменена;
её разбор сохранён в `research/gpu/09-GPU-REVIEW.md`.

## Устройство и версии

| Параметр | Значение |
|---|---|
| Модель | Pixel 6 Pro (`raven`), Tensor GS101 |
| GPU | Mali-G78 MP20, архитектура 9.2.0 r0p1 |
| Ядро | `6.1.134-android14-11-g66e758f7d0c0-ab13748739` |
| Корень | Debian 12, aarch64 |
| DDK | `r51p0-00eac0` |
| Драйверы | `mali_kbase.ko` + `mali_pixel.ko` из `vendor_dlkm` |
| Образ | `out/vb_GPU5.img`, md5 `edccce583b7d54a38343aca184228ff4` |

---

## 1. Что было не так

GPU отказывался запускаться по трём независимым причинам, которые проявились
последовательно. Первые две маскировали третью.

### 1.1 Порядок загрузки модулей

`modules.load` грузил `mali_pixel.ko` поздно, а `pixel_stat_sysfs.ko` — рано.
В результате `mali_pixel_init_pixel_stats()` падал на конфликте kobject:

```
sysfs: cannot create duplicate filename '/kernel/pixel_stat/gpu'
```

Модуль не загружался целиком, и драйвер `mali-mgm` не регистрировался вообще.

### 1.2 Отсутствие таблицы OPP

В DT есть вендорская таблица `gpu_dvfs_table_v2` в нестандартном формате.
Стандартного узла `operating-points-v2` не было, поэтому probe сообщал:

```
mali 1c500000.mali: OPP table not found (-19)
```

### 1.3 Потеря свойства `pt_id`

Отдельная проблема, найденная при сравнении с оригинальным образом. Узел
`physical-memory-group-manager` в собранном ранее `vendor_boot` содержал
`status = "okay"` вместо оригинального `pt_id = "gpu_write_alloc"`. Свойство
было заменено, а не дополнено.

---

## 2. Рабочий путь: по шагам

### Шаг 1. Порядок модулей

Рабочий порядок в `modules.load`:

```
 61: slc_pt.ko
 62: mali_pixel.ko
 63: mali_kbase.ko
 64: slc_dummy.ko
 65: slc_acpm.ko
 66: slc_pmon.ko
 76: pixel_stat_sysfs.ko
 77: pixel_stat_mm.ko
```

Правило: `mali_pixel.ko` до `mali_kbase.ko`, `pixel_stat_sysfs.ko` после
`mali_pixel.ko`. Резервная копия: `modules.load.bak`.

### Шаг 2. Таблица OPP в DT

Вендорская `gpu_dvfs_table_v2` содержит 12 строк (частота кГц / напряжение мкВ):

| Частота | Напряжение |
|---|---|
| 996000 | 848000 |
| 996000 | 762000 |
| 885000 | 701000 |
| 750000 | 572000 |
| 750000 | 510000 |
| 603000 | 471000 |
| 603000 | 400000 |
| 603000 | 351000 |
| 434000 | 302000 |
| 434000 | 251000 |
| 302000 | 202000 |
| 302000 | 151000 |

Строки с одинаковой частотой свёрнуты в одну, берётся максимальное напряжение
(запас по стабильности). Итог: 6 OPP на 302, 434, 603, 750, 885 и 996 МГц.

Вставленный узел:

```dts
gpu_opp_table: opp-table {
    compatible = "operating-points-v2";
    opp-302000000 { opp-hz = /bits/ 64 <302000000>; opp-microvolt = <202000>; };
    opp-434000000 { opp-hz = /bits/ 64 <434000000>; opp-microvolt = <302000>; };
    opp-603000000 { opp-hz = /bits/ 64 <603000000>; opp-microvolt = <471000>; };
    opp-750000000 { opp-hz = /bits/ 64 <750000000>; opp-microvolt = <572000>; };
    opp-885000000 { opp-hz = /bits/ 64 <885000000>; opp-microvolt = <701000>; };
    opp-996000000 { opp-hz = /bits/ 64 <996000000>; opp-microvolt = <848000>; };
};
```

Ссылка из узла `mali@1C500000`:

```dts
operating-points-v2 = <&gpu_opp_table>;
```

После этого сообщение `OPP table not found` из dmesg исчезло.

### Шаг 3. Восстановление `pt_id`

Оригинальный узел:

```dts
physical-memory-group-manager {
    compatible = "arm,physical-memory-group-manager";
    pt_id = "gpu_write_alloc";
    phandle = <0x3f>;
};
```

Свойство критично. В `memory_group_manager_probe()` вызывается
`mgm_initialize_data()`, где:

```c
const int ngroups = of_property_count_strings(dev->of_node, "groups") + 1;
mgm_data->npartitions = of_property_count_strings(dev->of_node, "pt_id");
mgm_data->pt_stats = kzalloc(mgm_data->npartitions * sizeof(struct partition_stats), ...);
```

Без `pt_id` вызов возвращает `-EINVAL` (`-22`), `kzalloc` получает отрицательный
размер и возвращает `NULL`, probe выходит по `-ENOMEM` **без единой строки в
лог**. Отсюда молчаливый отказ.

Допустимое значение должно совпадать с дочерним узлом `slc-acpm`. Для GPU это
`gpu_write_alloc` (`id=0x28`, `size=0xffffffff`, `priority=0`).

Проверка на устройстве:

```
# ls /sys/firmware/devicetree/base/physical-memory-group-manager/
compatible  name  phandle  pt_id
```

### Шаг 4. Принудительный re-probe

Самая важная часть. После шагов 1-3 драйвер `mali-mgm` всё равно не
привязывался, хотя совпадали `compatible`, `phandle`, `modalias` и порядок
модулей.

Причина в порядке инициализации. `mali_pixel_init()` регистрирует драйверы так:

```c
platform_driver_register(&memory_group_manager_driver);     /* mali-mgm, первым */
platform_driver_register(&priority_control_manager_driver); /* mali-pcm, вторым */
```

Шина platform пытается сопоставить драйвер с устройством один раз, в момент
регистрации. К этому моменту platform-устройство `physical-memory-group-manager`
ещё не готово к probe. Отказ фиксируется, повторной попытки шина не делает.
Драйвер `mali-pcm` успевает, потому что регистрируется вторым.

Дальше `mali_kbase` при своём probe ищет memory group manager:

```c
pdev = of_find_device_by_node(mgm_node);
kbdev->mgm_dev = platform_get_drvdata(pdev);
if (!kbdev->mgm_dev) {
    dev_info(kbdev->dev, "Memory group manager is not ready\n");
    err = -EPROBE_DEFER;
}
```

Драйвер не привязан, `platform_get_drvdata()` возвращает `NULL`, kbase уходит в
`-EPROBE_DEFER` и повторяет probe бесконечно.

Решение — заставить шину повторить попытку:

```sh
echo physical-memory-group-manager > /sys/bus/platform/drivers_probe
```

Результат в dmesg:

```
mali-mgm physical-memory-group-manager: Memory group manager probed successfully
```

Затем нужно заново привязать kbase, потому что предыдущий deferred-цикл уже
отработал:

```sh
echo 1c500000.mali > /sys/bus/platform/drivers/mali/unbind
echo 1c500000.mali > /sys/bus/platform/drivers/mali/bind
```

Итог:

```
mali 1c500000.mali: Memory group manager successfully loaded
mali 1c500000.mali: Probed as mali0
```

### Шаг 5. Узел `/dev/mali0`

`devtmpfs` в системе не смонтирован, устройство не появляется автоматически.

```sh
cat /sys/class/misc/mali0/dev        # 10 89
mknod /dev/mali0 c 10 89
chmod 666 /dev/mali0
```

Проверка открытия:

```
# python3 -c "import os; fd=os.open('/dev/mali0', os.O_RDWR); print('OK', fd)"
OK 3
```

### Шаг 6. Автоматизация при загрузке

Скрипт `/usr/local/bin/gpu-init` выполняет шаги 4-5. Подключён в
`/usr/local/bin/mogen-boot.sh` **до** запуска композитора:

```sh
if [ -x /usr/local/bin/gpu-init ]; then
    /usr/local/bin/gpu-init
fi
```

Порядок важен: если Phoc стартует раньше, он выбирает программный рендерер и
остаётся на нём до перезапуска. Лог работы: `/run/mogen-gpu.log`.

---

## 3. Команды проверки

```sh
# драйвер привязан
ls /sys/bus/platform/drivers/mali-mgm/

# probe прошёл
dmesg | grep -E 'Probed as mali|Memory group manager successfully'

# устройство существует и открывается
ls -la /dev/mali0

# частоты
cat /sys/class/devfreq/*mali*/cur_freq
cat /sys/class/devfreq/*mali*/available_frequencies
```

---

## 4. Что работает

| Элемент | Подтверждение |
|---|---|
| `mali_pixel.ko` загружается | `lsmod` |
| `mali_kbase.ko` загружается | `lsmod` |
| `pt_id` читается из DT | `/sys/firmware/devicetree/base/physical-memory-group-manager/pt_id` |
| Таблица OPP в DT | 6 точек, `OPP table not found` в dmesg отсутствует |
| Частота инициализируется | `GPU max frequency initialized to 848000 KHz` |
| Драйвер `mali-mgm` регистрируется | `/sys/bus/platform/drivers/mali-mgm/` |
| `mali-mgm` привязывается через `drivers_probe` | `Memory group manager probed successfully` |
| `mali_pcm` привязывается автоматически | `Priority control manager successfully loaded` |
| Probe `mali_kbase` завершён | `Probed as mali0` |
| `/dev/mali0` открывается | `os.open` возвращает дескриптор |
| Принудительная перепривязка kbase | `unbind` / `bind` работают |
| Автозапуск при загрузке | `/usr/local/bin/gpu-init` |
| Автозапуск проверен на чистой перезагрузке | `mgm bound OK`, `mali0 ready (10 89)` |
| Библиотека DDK найдена в заводском образе | `r51p0-00eac0`, совпадает с ядром |
| Прослойка символов | **статически** 488/488 замкнуты (отчёт `reports/mali-gles-reverse.md`); рабочей загрузки нет — см. `reports/mali-gles-evidence.md`, блоб отклонён |

---

## 5. Что не работает и почему

### 5.1 `libGLES_mali.so` под Android требует Android-рантайм

**История вопроса.** Сначала библиотеки не было на диске вообще: раздел с
Android (`sda26`) стёрт, монтирование невозможно. Затем она найдена в
заводском образе `raven-bp3a.250905.014`, извлечена из `vendor.img`:
52 400 608 байт, DDK `r51p0-00eac0` — совпадает с ядром.

**Проверено на устройстве.** Библиотека залита в `/opt/mali`, собраны все
32 зависимости рекурсивным обходом NEEDED, развёрнута прослойка на 488
символов. Загрузка упирается в архитектурное ограничение.

**Причина.** Библиотека собрана под bionic libc. bionic при инициализации
вызывает `__libc_preinit_impl`, который обращается к `rtld_db_dlactivity` —
точке, обрабатываемой только bionic-линкером. Под glibc-линкером происходит
SIGTRAP. Backtrace:

```
#0  rtld_db_dlactivity () from bionic/ld-android.so
#1  __libc_preinit_impl () from bionic/libc.so
#2  call_init ()
```

Символы при этом разрешаются все, отказ происходит до вызова пользовательского
кода.

**Второе препятствие.** bionic-линкер на Debian запускается, но требует
конфигурацию `ld.config.txt`. В Android 14 (API 36) она переведена на
protobuf `linker.config.pb` и генерируется на устройстве через `linkerconfig`,
которому нужно полное APEX-окружение. Генератор под bionic падает SIGABRT.

**Следствие.** Для использования библиотеки требуется развернуть полный
Android-рантайм: bionic-линкер, bionic libc, программы собранные против
bionic, и сгенерированный конфиг. Это не минимальная прослойка, а контейнер.
Оценка: не менее полного рабочего дня без гарантии результата.
Подробности: `reports/mali-gles-reverse.md`, `reports/mali-gles-evidence.md`.

### 5.2 Mesa Panfrost не подходит

**Причина.** `panfrost_dri.so` в Debian 12 присутствует, но работает через DRM
render node (`DRM_IOCTL_PANFROST_*`). Наш GPU обслуживается интерфейсом
`mali_kbase` через `/dev/mali0`, а не через DRM. Единственное DRM-устройство
`renderD128` принадлежит `exynos-drm` (дисплей), не Mali.

**Следствие.** `eglinfo` находит EGL, но рендерер — `kms_swrast`, программный.

### 5.3 Panfrost как DRM-драйвер

**Причина.** Требует привязки Mali к DRM-подсистеме (`panfrost_drm`), а не к
kbase. В ядре телефона Panfrost отсутствует: в `Image_mod2.lz4` ноль совпадений
по строке `panfrost`. G78 отсутствует в таблице моделей: в
`panfrost_gpu.c` последняя запись `GPU_MODEL(g57, 0x9001)`.

**Что нужно.** Пересборка ядра с `CONFIG_DRM_PANFROST=y`, добавление
`GPU_MODEL(g78, 0x9000)`, `hw_features_g78` и `hw_issues_g78` в
`panfrost_features.h` / `panfrost_issues.h`, затем пересборка всех вендорских
модулей под новое ядро и перепрошивка `boot.img`.

**Следствие.** Часы работы с риском. Поддержка Valhall в mainline 6.1 неполная.

### 5.4 Композитор Phosh на GPU

**Причина.** Следствие отсутствия GLES. Phoc запускается с
`WLR_RENDERER=pixman`.

**Следствие (обновлено 2026-12-09).** Прежняя схема grim+PNG давала
1.7-2.1 fps. Заменена на `mogen-blit` (прямой screencopy → PAGE_FLIP) →
**30-90 fps**. Рендеринг по-прежнему программный, но узкое место
«снять-и-переложить кадр» снято.

### 5.5 Vulkan

**Причина.** Нет `vulkan.mali.so` и ICD.

**Следствие.** `vulkaninfo` не работает.

---

## 6. Отброшенные гипотезы

Проверены и не подтвердились. Оставлены, чтобы не проверять повторно.

| Гипотеза | Результат проверки |
|---|---|
| Отказ из-за power-domains | Неверно. `pd-g3d` и `pd-embedded_g3d` привязаны к `exynos-pd`, devlink `available` |
| Не хватает экспорта символов OPP | Неверно. Все символы экспортированы, ошибка из probe |
| Нужны `gpu_opp.ko` / `mali_devices.ko` | Неверно. Таких файлов нет на диске, OPP задаётся в DT |
| Устройство ждёт поставщика | Неверно. `waiting_for_supplier` равен 0 |
| Блокирует дубликат `pixel_stat/gpu` | Неверно. При правильном порядке модулей конфликта нет |
| `driver_override` залип на `(null)` | Неверно. `(null)` — ядро печатает NULL-указатель, у всех устройств одинаково |
| Блокирует ненастроенный `debugfs` | Неверно. Монтируется, на результат не влияет |
| Нужна пересборка `mali_pixel.ko` | Неверно. ABI совпадает, `__versions` сходится, `DIFF 0 из 59` |
| Пересборка ядра обязательна | Не требуется. Задача решена на уровне DT и порядка модулей |

---

## 7. Сборка модулей, если понадобится

Модули собраны и работают. Если потребуется пересобрать, обязательные условия:

| Условие | Что будет без него |
|---|---|
| `-DMODULE` | `.modinfo` получит префикс `<мод>.vermagic` вместо `vermagic` |
| `-DCONFIG_MODVERSIONS=1` | в vermagic не будет `modversions` |
| CRC из `Module.symvers.device` устройства | `disagrees about version of symbol module_layout` |

Эталонный `module_layout` на устройстве: `0xea759d7f`. В хостовом дереве другое
значение, использовать нельзя.

```sh
KDIR=<local>/toolchain/kernel-common
make -C $KDIR M=$PWD ARCH=arm64 CC=clang LLVM=1 modules
$KDIR/scripts/mod/modpost -m -a -o Module.symvers -e \
    -i $KDIR/Module.symvers.device <mod>.o
clang --target=aarch64-linux-gnu ... -D__KERNEL__ -DMODULE \
    -DKBUILD_MODNAME='"<mod>"' -DCONFIG_MODVERSIONS=1
ld.lld -r -m aarch64elf -z norelro -T $KDIR/scripts/module.lds --build-id=sha1
```

---

## 8.0. Почему 10 декабря не удалось дойти до отрисовки (кратко для следующей сессии)

**Симптом:** в сборке 9 дек 14:46 `eglInitialize` на устройстве сразу падает:
`MOGEN: no usable kbase node in /dev/mali0..7`, `eglInitialize failed (0x3001)`.
До GPU дело не доходит. `kbase_open` **успешен**, но контекст не создаётся:
`VERSION_CHECK` → `ENOTTY`, `mmap(tracking)` → `ENODEV`. Устройство в
`/sys/class/misc/mali1`, драйвер привязан, kbase-логи dmesg по открытию не пишет.

**Что проверено и снято в этой сессии:**
- фикс EGL/gallium (`--whole-archive` для объекта panfrost): сообщение
  `MOGEN: no usable kbase node` теперь видно — без фикса оно молча терялось;
- `dynamic_debug` не содержит kbase-записей, ftrace не пишет ни одного события
  (проверено на всей системе и на kprobe), `regs_history` синхронизируется
  с `regs_history_enabled` (прежний вывод «хэширует адреса» — устарел);
- теоретический путь — пересобранный `mali_kbase` **отдельным модулем**
  (в `/root` уже лежит чужой `g3d_power_on.ko`, значит модули на этом ядре
  в принципе грузятся);
- прямой LKM-замены встроенного `kbase` на 6.1 не получается: `__ksymtab`
  после перелинковки содержит релокации, а часть `kbase_*` символов в
  `__versions` и в `kbase.mod.o` не генерируется (подробно:
  `reports/2026-12-10-lead-T03-kbase-open.md`).

**Что делать в следующей сессии:**
1. Перед любым модульным вмешательством — сверять заряд и ток (при работающей
   оболочке разряд до −0.4 А, USB даёт только 0.1 А), снимать бэкап user-space
   (`/root/hostess_backup_*.tar` уже есть, 237 МБ).
2. Шаг с **перезагрузкой** в ту же Debian (не прошивка): читать ранний лог
   `kbase` из `/proc/1/fd/3` (init держит `/dev/kmsg`) — это единственный
   незакрытый вопрос: на каком шаге `kbase_device_init`/первого контекста
   происходит отказ.
3. Модульный `kbase` собирать не из изменённой копии встроенного, а как
   самостоятельный модуль из тех же исходников (`CONFIG_OF`, `KBUILD_EXTMOD`),
   иначе `__ksymtab`/`__crc` снова упрётся в KMI.

---
## 8.1. Имя узла: `mali0` против `mali1` — ПРОТИВОРЕЧИЕ

Сессия 8 декабря выявила расхождение, которое нужно зафиксировать отдельно.

В документах и в скриптах (`build/mogen-gpu-install.sh`, строка 29) устройство
называется `/dev/mali0` с номерами `10 89`. В этой загрузке ядро сказало иначе:

```
[    6.668769] mali 1c500000.mali: Probed as mali1
```

Что было на устройстве:

| Проверка | Результат |
|---|---|
| `/dev/mali0` | существует, мажор 10, минор **89**, дата Jan 1 2020 |
| `/sys/class/misc/mali1/dev` | `10:90` |
| `/sys/class/misc/mali0/dev` | узла нет |
| `ioctl VERSION_CHECK` на `mali0` | **ENOTTY** (errno 25) — на 8 декабря |
| `ioctl VERSION_CHECK` на `mali1` | **ok**, `kernel=11.0` |

Вывод [ФАКТ] на 8 декабря 2026: `/dev/mali0` с номерами `10 89` был привязан
не к Mali — это узел, оставшийся от прошлой загрузки либо созданный вручную
по неверным номерам.

**Уточнение на 9 декабря 2026.** В следующей загрузке ситуация обратная, и
это опровергает вывод «`mali0` всегда пустышка». Лог `eglfinal.log`:

```
MOGEN: gallium attached to kbase node /dev/mali0 (gpu_id=0x92020010)
```

Драйвер успешно подключился именно к `/dev/mali0` и прочитал
`gpu_id = 0x92020010`. То есть **номер `mali0`/`mali1` нестабилен между
загрузками**: пустышкой может оказаться любой из них. Проверять надо не по
номеру и не по успеху `open()`, а по `ioctl VERSION_CHECK`.
`open()` на нём проходит, поэтому первая проверка «устройство открывается»
не выявляла проблему. Настоящий узел — `mali1`, `10:90`.

Практическое следствие: проверка `open()` не является проверкой работоспособности.
Правильная проверка — `ioctl VERSION_CHECK`, он отличает настоящий узел от
пустышки (`ENOTTY`). Номер узла между загрузками меняется: 8 декабря рабочим
был `mali1`, а `mali0` давал `ENOTTY`; 9 декабря драйвер штатно подключился
к `mali0`.

Порядок действий для восстановления:

```sh
cat /sys/class/misc/mali1/dev       # 10:90  (имя может быть mali0 или mali1)
mknod /dev/mali1 c 10 90
chmod 666 /dev/mali1
/root/kbase_native_probe /dev/mali1
```

Номер берётся из `dmesg`, строки `Probed as maliN`, а не из документа. Причина,
по которой номер сменился, документально не установлена [ГИПОТЕЗА]: на номер
влияет порядок регистрации misc-устройств при загрузке, и он может меняться
от загрузки к загрузке.

---

## 8.2. Результат проверки протокола на живом устройстве (8 декабря 2026)

Проба `research/gpu/native/kbase_native_probe` запущена на `mali1`.

```
=== kbase_native_probe: чистый glibc, без Android ===
устройство: /dev/mali1

[OK  ] P0 open                fd=3
[OK  ] P1 VERSION_CHECK       kernel=11.0
[OK  ] P2 GET_GPUPROPS        749 байт, записано 749
[FAIL] P2b PRODUCT_ID         свойство не найдено в каталоге
[OK  ] P3 SET_FLAGS           
[OK  ] P3b MEM_EXEC_INIT      256 страниц EXEC_VA
[OK  ] P4 MEM_ALLOC           cookie=0x41000 flags=0x200f | mapped @0x7f8f5f2000 (CPU VA == GPU VA)
       память заполнена 0xAA, первый байт = 0xaa
       sizeof(base_jd_atom) = 64 (ожидается 64)
       sizeof(base_jd_event_v2) = 24 (ожидается 24)
[OK  ] P5 JOB_SUBMIT          атом принят
       событие 1: code=0x1 atom=0 udata=0x0 (служебное, пропуск)
       попытка 2: таймаут 500мс
       ...
```

### Что это доказывает

Шесть шагов протокола проходят на настоящем устройстве с чистым glibc, без
единой строки Android. Это опровергает утверждение, что для работы с Mali
на этой плате обязателен bionic.

| Шаг | Что доказано |
|---|---|
| `P1` | ioctl-нумерация kbase совпала, DDK 11.0 |
| `P2` | ядро отдаёт каталог свойств, 749 байт |
| `P3` | флаги контекста приняты |
| `P4` | буфер выделен, `CPU VA == GPU VA` совпало |
| `P5` | атом принят ядром |

### Почему `P6` не пройден — причина в самой пробе

В исходнике (`kbase_native_probe.c`, шаг `step_job_submit`) написано прямо:

```c
/*
 * Отправляем один атом с jc=0 (пустая цепочка).
 * Цель — проверить, что протокол JOB_SUBMIT принимается ядром.
 * Отрисовки не будет: для неё нужен настоящий job chain в памяти.
 */
atom.jc = 0;
```

`jc=0` — нулевой указатель на цепочку заданий. Ядра принимает атом, но
исполнять нечего, поэтому событие завершения не приходит. Это не отказ ядра
и не ошибка протокола: GPU просто не давали работу.

Подтверждение со стороны ядра:

```
$ cat /sys/kernel/debug/mali1/* | head -2
busy_time: 0 idle_time: 0
```

`busy_time: 0` — GPU не выполнил ни одного цикла за всё время.

### Что нужно для закрытия `P6`

Положить в память настоящую цепочку, минимальный корректный вид:

```
[32-бит: JOB_TYPE_JUMP_TERMINATOR, 32-бит: 0]
```

и указать её адрес в `atom.jc`. Адрес берётся из `mmap`, выполненного в `P4`
(там же доказано, что CPU VA совпадает с GPU VA, значит адрес пригоден
для обеих сторон).

---

## 8.3. `PRODUCT_ID`: как читать `REGISTER_LUT` и что на самом деле в `gpu_id`

Раздел переписан 9 декабря 2026. Здесь была ошибка: два разных источника
(`REGISTER_LUT` в `dmesg` и каталог `GET_GPUPROPS`) смешивались в одно число.

### Что печатает ядро при загрузке

```
[    1.165434] mali 1c500000.mali: Register LUT 00090200 initialized for GPU arch 0x00090200
[    1.165458] mali 1c500000.mali: GPU identified as 0x2 arch 9.2.0 r0p1 status 0
```

`00090200` — это запись регистра `REGISTER_LUT`, **не** `PRODUCT_ID` в смысле
Mesa. `arch 9.2.0 r0p1` — архитектура и ревизия. `0x2` в `GPU identified as`
стоит в поле продукта, но его разрядность и позиция в этом сообщении иные,
чем биты `PRODUCT_MAJOR` в `gpu_id`.

### Что реально в `gpu_id` (измерено, `GET_GPUPROPS`)

`research/gpu/native/kbase_native_probe` парсит каталог свойств `GET_GPUPROPS`
(83 записи, 749 байт; формат: 32-битный заголовок, `key = hdr >> 2`,
`size = 1 << (hdr & 3)`) и печатает сырое значение:

```
[FAIL] P2b gpu_id             product=0x9202 major=0 minor=1 status=0 -> gpu_id=0x92020010
[OK  ] P2c RAW_GPU_ID         RAW_GPU_ID=0x92020010
```

`P2b` помечен `FAIL` исторически (старый критерий поиска свойства), значение
же прочитано верно — его и подтверждает `P2c` независимым способом.

Раскладка `pan_arch()` / `pan_prod_id()` по `0x92020010`:

| Поле | Биты | Значение |
|---|---|---|
| `ARCH_MAJOR` | 31:28 | **9** |
| `ARCH_MINOR` | 27:24 | **2** |
| `PRODUCT_MAJOR` | 19:16 | **2** |

Следовательно `pan_prod_id() = PAN_PROD_ID(9, 2, 2) = (9<<16) | (2<<8) | 2 =`
**`0x090202`**.

### Что было сделано

В `src/panfrost/model/pan_model.c` добавлена запись:

```c
VALHALL_MODEL(PAN_PROD_ID(9, 2, 2), 0, "G68", "G78", MODEL_ANISO(ALL), MODEL_TB_SIZES(16384, 8192),
              MODEL_RATES_X(2, 4, 8, 32, 32, 8))
```

Параметры скопированы с существующей записи G78 (`PAN_PROD_ID(9, 2, 4)`):
для продукта 2 и 4 величины aniso/tile buffer/rates предполагаются
одинаковыми. Отдельного измерения нет — это `[ГИПОТЕЗА]`.

[ФАКТ] После добавления записи драйвер опознал устройство:
`gallium attached to kbase node /dev/mali0 (gpu_id=0x92020010)`, см. 8.5.

### Урок

`REGISTER_LUT` из `dmesg` и `gpu_id` из `GET_GPUPROPS` — **разные величины с
разной разрядностью**. Смешивать их нельзя. Единственный надёжный источник
`PRODUCT_ID` для Mesa — сырое `RAW_GPU_ID` из `P2c`, разложенное по битам
31:28 / 27:24 / 19:16.

---

## 8.4. Сборка драйвера Mesa под ARM с `kbase`

Драйвер `libvulkan_panfrost.so` собран из Mesa `5a07217f` под `aarch64`.

### Главная ошибка предыдущей сборки

Первая сборка шла с параметрами по умолчанию, где

```
option('panfrost-kmds', value : ['panfrost', 'panthor'], choices : [..., 'kbase'])
```

то есть включены только mainline-ядра `panfrost` и `panthor`. Вендорского
`kbase` в списке не было. Такой драйвер устройств не нашёл бы в принципе.

Признак в собранной библиотеке: строк `kbase` было 6, и все служебные
(`kbase_diag`, `panvk_vN_kbase_mark_progress`). Пути `/dev/mali*` отсутствовали.

Исправление — явно указать ядро:

```sh
-Dpanfrost-kmds=kbase
```

После пересборки строк `kbase` стало 116, появилась строка `/dev/mali%d`.

### Итог сборки

| Параметр | Значение |
|---|---|
| Файл | `dist/gpu/libvulkan_panfrost.so` |
| Размер | 18 435 352 байт |
| md5 | `65ae1f8ef0611c780e53a9553ac61bde` |
| Архитектура | `ELF 64-bit LSB, ARM aarch64` |
| Максимум glibc | **GLIBC_2.34** (`objdump -T`, наивысшая метка) |
| Символы `__isoc23_*` | 0 |
| Зависимости | `libdrm.so.2`, `libz.so.1`, `libzstd.so.1`, `libstdc++.so.6`, `libc.so.6` |

[ФАКТ] Размер и md5 выше перемерены на диске 9 декабря 2026. Отчёт сессии
называл 18 595 936 байт и md5 `9b8228f2...` — файл пересобирался после отчёта.
Требуемая версия glibc оказалась **2.34**, то есть ниже целевых 2.36.

Проверка под `qemu-aarch64` с sysroot Debian 12:

```
dlopen OK
vk_icdGetInstanceProcAddr: 0x7f7061e4ca7c
NegotiateICDInterfaceVersion: 0x7f706210439c
ICD interface version: 5
vkCreateInstance -> 0 inst=0x7f3314c43ea0
physical devices: 0
```

`physical devices: 0` — ожидаемо: под qemu нет `/dev/mali*`. Драйвер
загружается, экспортирует ICD-функции, создаёт instance.

### Почему предыдущая сборка не запустилась бы на телефоне

Две независимые причины:

1. Нет `kbase` — устройство не найдено.
2. Требование `GLIBC_2.38` против `2.36` на телефоне — символы `__isoc23_sscanf`,
   `__isoc23_strtoll` и другие. Причина: заголовки брались из sysroot
   Debian 13 (trixie), собранного против glibc 2.41.

Решение второй проблемы: один чистый sysroot Debian 12, собранный за один
проход через `apt-get download` для `arch=arm64`. Переносить заголовки между
sysroot разных релизов нельзя — метки версий glibc в них уже проставлены.

---

## 8.5. Gallium (OpenGL) с `kbase`: контекст создаётся, отрисовки НЕТ

> [ОБНОВЛЕНО 2026-12-10] Раздел описывает состояние 9 декабря. После штатной
> перезагрузки 10 декабря `kbase` работает, `gl_smoke` доходит до draw;
> актуальный барьер — `0x58 DATA_INVALID_FAULT` (`fsdc` VA 0), кадра нет.
> См. §8.6.

[ФАКТ] 9 декабря 2026 сборка Gallium прошла, и GL-контекст создаётся на
живом устройстве. **Это не значит, что отрисовка работает.** Ниже —
что именно работает и на чём остановились.

### Почему Gallium, а не Vulkan

[ФАКТ] `panvk` (Vulkan) для arch 9 в Mesa `5a07217f` недописан:

- нет `update_tls` для JM (есть только в `csf/`);
- `state.gfx.tsd` объявлен только при `PAN_ARCH >= 10`;
- в `genxml/v9.xml` нет `flags_2`;
- `mesa_class` не собирает `panvk_v9_*`.

[ФАКТ] Gallium для arch 9 готов: `src/gallium/drivers/panfrost/meson.build`
содержит `'9'` в `panfrost_versions` и берёт `pan_jm.c` для arch 9.
Поэтому путь OpenGL/Gallium выбран как единственный доступный.

### Конфигурация сборки

```sh
meson setup build-gl2 \
  -Dgallium-drivers=panfrost -Dvulkan-drivers= \
  -Dpanfrost-kmds=kbase \
  -Degl=enabled -Dgles2=enabled -Dgles1=disabled -Dglx=disabled \
  -Dplatforms= -Degl-native-platform=surfaceless \
  -Dllvm=disabled
```

[ФАКТ] Прочитано из `build-gl2/meson-info/intro-buildoptions.json`:
`gallium-drivers=['panfrost']`, `vulkan-drivers=[]`, `panfrost-kmds=['kbase']`,
`platforms=[]`, `egl-native-platform='surfaceless'`, `llvm='disabled'`.

**`-Dplatforms=` пуст, а `-Degl-native-platform=surfaceless`** — это разные
вещи: первое отключает оконные платформы (X11, Wayland), второе выбирает
surfaceless как нативную платформу EGL.

[ОШИБКА, которую это предотвращает] Без `-Dllvm=disabled` линкуется
x86_64-сборка `libLLVM`, и сборка под ARM падает.

### Три патча, без которых ничего не запускается

[ФАКТ] Все три присутствуют в дереве Mesa и проверены по исходнику.

**1. `src/gallium/drivers/panfrost/pan_device.c`** — функция
`mog_km_dev_create_kbase()`. При заданном `MOGEN_KBASE_NODE` заменяет DRM-fd
на `/dev/maliN` и вызывает
`pan_kmod_dev_create_with_driver(fd, flags, "kbase", NULL, NULL)`.
Значение `"0"` — индекс ноды (перебор `/dev/mali0..7`), `/dev/mali0` —
точный путь.

*Причина:* `kbase` не реализует `DRM_IOCTL_VERSION`, `drmGetVersion()`
возвращает NULL, и `pan_kmod_dev_create()` падает до выбора драйвера.

**2. `src/panfrost/lib/kmod/pan_kmod.c` и `.h`** — добавлена
`bool pan_kmod_dev_is_kbase(const struct pan_kmod_dev *dev)`.

**3. `src/gallium/drivers/panfrost/pan_context.c`** — в
`panfrost_create_context()`: если `drmSyncobjCreate()` вернул ошибку и
`pan_kmod_dev_is_kbase()`, то `ctx->syncobj = 0` и работа продолжается.

*Причина:* `kbase` не реализует syncobj-ioctl вовсе; без обхода GL-контекст
не создавался.

### Мост JM-submit: новый файл

[ФАКТ] `src/panfrost/lib/kmod/kbase_jm.h` (147 строк) и `kbase_jm.c`
(227 строк) — написан мост подачи работы в JM-очередь kbase.

```c
struct mog_kbase_ioctl_job_submit { u64 addr; u32 nr_atoms; u32 stride; }  /* 16 б */
_IOW(MOG_KBASE_IOCTL_TYPE, 2, ...)   /* 0x40108002 */

_Static_assert(sizeof(struct mog_base_jd_atom) == 64, "...");
_Static_assert(sizeof(struct mog_base_jd_udata) == 16, "...");
_Static_assert(sizeof(struct mog_base_jd_event_v2) == 24, "...");
```

`mog_kbase_jm_submit(fd, jc, core_req, slot)` отправляет атом и ждёт событие
через `poll()` + `read()` на том же fd. События с `atom_number == 0` —
служебные, пропускаются.

В `pan_jm.c` `jm_submit_jc()` при `pan_kmod_dev_is_kbase()` вызывает
`mog_kbase_jm_submit()` вместо `DRM_IOCTL_PANFROST_SUBMIT`.
`core_req` конвертируется: fragment -> `MOG_KBASE_JD_REQ_FS` (`1<<6`),
vertex/tiler -> `MOG_KBASE_JD_REQ_T` (`1<<2`).

### Найденная и исправленная ошибка: адрес dma-buf

[ФАКТ] В `kbase_kmod.c`, функция `kbase_kmod_import_dmabuf`, стояло:

```c
kbase_bo->gpu_va = (uintptr_t)kbase_bo->gpu_mapping;   /* АДРЕС CPU-МЭППИНГА */
```

Для регионов `NEED_MMAP` настоящий GPU VA лежит в `req.out.gpu_va`.
Исправлено (проверено в исходнике, строки 1557-1560):

```c
if (kbase_bo->same_va)
    kbase_bo->gpu_va = (uintptr_t)kbase_bo->gpu_mapping;
else
    kbase_bo->gpu_va = req.out.gpu_va;
```

Это была реальная ошибка: для dma-buf импортов все GPU-адреса были неверны.

### Что работает и что нет

**Работает (проверено на устройстве):**

```
eglInitialize           OK, EGL 1.5
GL_RENDERER             "Mali-G68 MC20 (Panfrost)"
GL_VERSION              "OpenGL ES 3.1 Mesa 26.3.0-devel"
GLSL                    3.10
GL-контекст             создаётся
```

**Не работает:** отрисовка. `panfrost_batch_submit` возвращает ошибку,
кадра нет.

```
JOB_SUBMIT              принят ядром
job chain               формируется корректно
событие завершения      НЕ приходит за 5 с
кадра                   нет
```

Формулировка, которой надо придерживаться: **контекст работает, отрисовка
нет**. Писать «GL работает» — неверно.

### Почему `GL_RENDERER` показывает G68, а не G78

[ФАКТ] Это **не ошибка определения GPU**. В таблице
`src/panfrost/model/pan_model.c` у Mali-G78 две записи:

```c
VALHALL_MODEL(PAN_PROD_ID(9, 2, 4), 0, "G68",    "G78", ...)   /* строка 91 */
VALHALL_MODEL(PAN_PROD_ID(9, 2, 2), 0, "G68",    "G78", ...)   /* добавлена для MOGEN */
```

в обеих первым ярлыком стоит `"G68"`. Формат строки рендерера —
`"%s MC%u (Panfrost)"`, найден в бинаре. Поэтому выводится `Mali-G68 MC20`:
`G68` — это ярлык модели в таблице, а `MC20` — число ядер из `GET_GPUPROPS`,
и оно **верно** (G78 MP20).

Путаница возникает именно здесь: читатель видит G68 и думает, что драйвер
не узнал G78. Надо знать про двухполевой формат таблицы.

### Оставшиеся гипотезы по отсутствию события

Три, ни одна не проверена:

1. Неверный `core_req` для `MALI_JOB_TYPE_MALLOC_VERTEX`.
2. Нужен KCPU-атом для JM-событий.
3. `jc` должен указывать на job descriptor, а не на начало агрегата
   Malloc Vertex Job.

### ОШИБКА ДИАГНОСТИКИ, которую стоит помнить

[ОШИБКА] Несколько часов ушло на поиск «почему packer не пишет», при этом
читались `word[0]` и `word[1]` по адресу `jc`.

В valhall `Job Header` поля `word[0..1]` — это **Exception Status** и
**First Incomplete Task**, и они **должны быть нулями**. Настоящий заголовок
лежит в `word[4]`.

При диагностике job chain смотреть:

```
word[4]       тип задания и индекс:  type << 1 | index << 16
word[6..7]    указатель на следующее задание (next)
```

Фактически наблюдалось `word[4] = 0x00010016` = `type 11
(MALI_JOB_TYPE_MALLOC_VERTEX) << 1 | index 1 << 16`.

[ФАКТ] Файлы сборки на диске 9 декабря:

| Артефакт | Размер | glibc |
|---|---|---|
| `dist/gpu/gl/libEGL.so.1` | 317 312 б | GLIBC_2.34 |
| `dist/gpu/gl/libGLESv2.so.2` | 68 576 б | — |
| `dist/gpu/gl/libgallium-26.3.0-devel.so` | 24 234 576 б | GLIBC_2.36 |
| `dist/gpu/gl/libgbm.so.1` | 198 880 б | GLIBC_2.36 |

Глибц на телефоне — 2.36, требования не превышают.

[ФАКТ] Строки выше подтверждены логами. Артефакты лежат в двух копиях
с идентичными md5:

```
docs/current/logs/                    — здесь лежат сами логи (в репозитории)
MOGEN-OS/dist/gpu/gl/logs/       — рабочая копия
MOGEN-OS/research/gpu/native/logs/ — вторая рабочая копия
```

| Файл | md5 | Что доказывает |
|---|---|---|
| `eglfinal.log` | `13eaac1a3cdefe2bfe2ec9b57271c1d7` | контекст создан, GPU опознан |
| `eglq4-context.log` | `60678ef0dd30c29c99c381b0b5039183` | `chooseConfig`/`MakeCurrent` работают |
| `gl_smoke.log` | `d57ff07be1ebaf404cda061836652f61` | **отрисовка НЕ прошла** |
| `README.md` | `6802cc3d475bb5a32caff73dcc7c0c75` | происхождение каждого лога |

Дословно из `eglfinal.log`:

```
MESA: info: MOGEN: gallium attached to kbase node /dev/mali0 (gpu_id=0x92020010)
MESA: info: MOGEN: kbase has no syncobj support; creating context without it (errno=25)
GL_RENDERER = Mali-G68 MC20 (Panfrost)
GL_VENDOR   = Mesa
GL_VERSION  = OpenGL ES 3.1 Mesa 26.3.0-devel
GLSL        = OpenGL ES GLSL ES 3.10
exit=0
```

### Логи разделяют два разных факта

Это важно, потому что смешение двух выводов уже приводило к ошибкам.

| Лог | Что доказывает | Что НЕ доказывает |
|---|---|---|
| `eglfinal.log` | контекст создаётся, драйвер опознаёт GPU, `exit=0` | ничего о работе GPU |
| `eglq4-context.log` | `eglChooseConfig` -> конфиг, `eglCreateContext` -> валидный указатель, `eglMakeCurrent` -> 1 | ничего о работе GPU |
| `gl_smoke.log` | где именно остановилось | ничего об успехе |

Дословно из `gl_smoke.log`:

```
MESA: error: MOGEN kbase-jm: no completion event for atom 1 after 5000 ms
MESA: error: panfrost_batch_submit failed: 25
MESA: error: export failed
Segmentation fault
```

[ФАКТ] `JOB_SUBMIT` проходит, атом принимается ядром, но событие завершения
не приходит за 5000 мс. После чего процесс падает с `Segmentation fault`
(код 139). То есть «контекст есть, кадра нет» подтверждено логом.

Окружение прогона: `LD_LIBRARY_PATH=/root/gl`, `MOGEN_KBASE_NODE=0`,
`MESA_LOADER_DRIVER_OVERRIDE=panfrost`, `timeout 60`.

---

## 8.6. Состояние T-03 на 2026-12-10

**Ревизия раздела: 10 декабря 2026.** Раздел дописан по итогам сессии T-03
(15 отчётов `FOR_GIT/reports/2026-12-10-lead-T03-*.md`). §8.0 (состояние
10 декабря утром) описывал предыдущее состояние и оставлен как история:
вывод «kbase не создаёт контекст» к вечеру **снят перезагрузкой**.

### Итог одной строкой

**Контекст есть, задания доходят до GPU и падают:** fragment job завершается
`0x58 DATA_INVALID_FAULT`, GPU читает ноль по `VA 0`. Кадра нет.
Причина последней серии ошибок найдена — ловушка сборки (тонкий архив
`libpanfrost-v9.a`), из-за которой правки фрагмента не попадали в библиотеку.

> [ОБНОВЛЕНО 2026-12-10 15:55] Текст выше — состояние до исправления
> ShaderEnv. Уточнение классификации: `0x58` в отчётах `-after-reboot` /
> `-fragment-null` относился к заданию **slot 1** (вершинный/тилерный проход),
> а фрагментное задание завершается `0x04 TERMINATED`. См. «Уточнение
> 2026-12-10 15:55» ниже и `reports/2026-12-10-lead-T03-shaderenv-offsets.md`.

### Уточнение 2026-12-10 15:45: причина `0x58` найдена и исправлена

[ФАКТ 2026-12-10, снято лидом] Причина `0x58` — не только тонкий архив. В
`pan_jm.c` ShaderEnv писался вручную по смещениям +64/+80/+96/+112, а в v9
структура `Shader Environment` занимает **64 байта** с полями `resources`
@+32, `shader` @+40, `tls` @+48, `fau` @+56. Записи уходили в следующую
секцию, настоящие поля оставались нулями → `fsdc` читал VA 0.
После исправления смещений fault `0x58` на **вершинном/тилерном** задании
исчез: было `error detected from slot 1, job status 0x58` — стало только
`0x04 TERMINATED` на фрагментном задании. Падение фрагментного задания
остаётся, разбор идёт. Сборка 15:30 (26 206 720 Б) содержит исправление.

### Уточнение 2026-12-10 15:55: результаты исправления (отчёт `-shaderenv-offsets.md`)

[ФАКТ 2026-12-10, снято лидом] Корневая причина подтверждена по генератору
(`genxml/v9.xml`, строки 1497–1505; `v9_pack.h`): структура `Shader
Environment` v9 — **64 байта**, `resources` @+32 (w8..9), `shader` @+40
(w10..11), `thread_storage` @+48 (w12..13), `fau` @+56 (w14..15). MOGEN-код
писал по +64/+80/+96/+112, то есть на 32 Б дальше — в **следующую** секцию.
Прежняя диагностика `POSMAP` печатала `w20..29`, куда MOGEN и писала
«shader»: проверка подтверждала саму себя.

| Что | До правки | После правки |
|---|---|---|
| fault задания slot 1 (вершина/тилер) | `0x58 DATA_INVALID_FAULT` + `fsdc VA 0` | **исчез** |
| fault фрагментного задания (slot 0) | `0x04 TERMINATED` | `0x04 TERMINATED` (остался) |
| P9 ненулевых пикселей | 135 / 65536 | **190 / 65536** |

Рабочая библиотека с правкой: md5 `ab56350fb44037f339966782a203a446`,
26 206 720 Б; эталон отката `libgallium-good-1328.bak` — md5
`9226f42463a607ce91d6ddc319e3ddbc`.

**Что проверено по фрагменту:** дескрипторы валидны и читаются из памяти
(`fs = 80000128 00003000 f6000100 0000005f` — stage 2 Fragment; `vs = 80000138
00003800 f6000000 0000005f` — stage 3 Vertex); `LOCAL_STORAGE` создаётся с
нулём (`MOGEN TLS-INIT: size=0 ptr=0`); вставка `Draw` в хвост фрагментного
задания (HEADER 32 + PAYLOAD 32 + DRAW 1024) на CPU пакуется верно
(`packed_w26=f7ffe060`), но GPU её не берёт — `Fragment Job` в v9 это только
`Header + Payload`; `MOGEN_NO_FRAGJOB=1` убирает fault, но и убирает рендер;
запись указателя DCD в `PAYLOAD+16` (смещение 48) убрана — это поле
`Tile Enable Map`.

**Следующий шаг по фрагменту:** 1) `TILER_JOB.DRAW` (slot 1) — там
`jm_emit_tiler_draw(..., fs_required=true, ...)` кладёт ShaderEnv фрагмента,
сверить по новым смещениям (та же ошибка ±32); 2) `FULLSCREEN_JOB.DCD` —
смотреть `w10/w11` (shader), а не `w20/w21`; 3) если оба валидны — нулевой TLS
в `LOCAL_STORAGE` и/или формат `PAYLOAD.Framebuffer` (тегированный указатель).

### Что подтверждено [ФАКТ]

| Что | Значение | Отчёт |
|---|---|---|
| `kbase_open` после перезагрузки | работает: `VERSION_CHECK` = **11.49**, `SET_FLAGS` = 0, `GET_GPUPROPS` = 749, контекст создаётся | `-after-reboot`, `-session-summary` |
| Привязка драйвера | `mali 1c500000.mali: Probed as mali1`; MGM: `Memory group manager probed successfully` | `-session-summary` |
| `gl_smoke` | `RENDERER Mali-G68 MC20 (Panfrost)`, ES 3.1, шейдеры и FBO OK, **доходит до draw** | `-after-reboot` |
| Кадр | **P9 = 135 / 65536** ненулевых пикселей — кадр пустой | `-after-reboot`, `-position-ok` |
| Порядок подачи | atom 1 `slot=1` `core_req=0x20006` (MALLOC_VERTEX) — ok; atom 2 `slot=1` `core_req=0x20006` (TILER) — ok; atom 3 `slot=0` `core_req=0x20001` (FRAGMENT) — отказ | `-fragment-null` |
| Fault | `job status 0x00000058 (DATA_INVALID_FAULT)`, `Unhandled Page fault in AS0 at VA 0x0`, `exception 0xC1 TRANSLATION_FAULT, access READ`, `source 0x2270: Shader core 17, fsdc`; затем `slot 0 status 0x04 (TERMINATED)`. В более позднем прогоне — `source 0x270: Shader core 1, fsdc`, `pid 10919` | `-fragment-null`, `-fragment-draw` |
| `MALLOC_VERTEX` / `TILER` | проходят (ошибка только на fragment job) | `-fragment-null` |
| POSITION | проверена: `POSMAP` = **`equal=1`** на всех MALLOC_VERTEX; «сдвиг Position на 64/128 Б» снят | `-position-ok`, `-fragdraw` |
| Fragment job | собирается как `HEADER + PAYLOAD` **без Draw** (после 32 Б заголовка только Payload: Bound Min/Max, Framebuffer, TileEnableMap) | `-fragdraw` |
| Draw в fragment job | **не доходил до бинарника** из-за тонкого архива `libpanfrost-v9.a`: собранный `pan_jm.c.o` содержал маркеры правок, а в `libgallium` попадала прежняя `jm_emit_fragment_job` | `-build-trap` |

### Уточнения к таблице (дописано 2026-12-10 15:30)

- **Хеш пустого кадра:** P9 = 135/65536, хеш `bc73f97d`. Это эталон «кадра нет»:
  любой прогон с другим хешем надо разбирать отдельно, прогон с этим хешем —
  повторение известного отказа. [ОБНОВЛЕНО 2026-12-10 15:55] Эталон относится
  к сборке до правки ShaderEnv; на сборке с правкой (`ab56350f…`) P9 =
  **190/65536**, хеш в отчёте `-shaderenv-offsets.md` не приводится —
  пересчитать при следующем прогоне.
- **Номер шейдерного ядра в fault — не улика.** В `raw fault status` встречаются
  `0x2270` (Shader core 17), `0x270` (ядро 1) и `0x70` (ядро 0). Поле содержит
  номер ядра, на которое планировщик положил задание; **тип fault всегда один и
  тот же** — `0xC1 TRANSLATION_FAULT`, access `0x2 READ`, источник `fsdc`, VA `0`
  (см. `-after-reboot.md`, уточнение в шапке). Для диагностики важен сам факт
  чтения нулевого адреса, а не номер ядра.
- **`kbase_open` до перезагрузки не работал не из-за дефекта драйвера.**
  Это было состояние «модуль выгружен / не привязан»: после штатной перезагрузки
  `mali_kbase` поднялся сам (`Probed as mali1`) и контекст создаётся. Вывод утренних
  отчётов `-kbase-open`, `-kbase-session`, `-where-stuck` («барьер — `kbase_open`»)
  относится к состоянию до перезагрузки и к вечеру **недействителен**.

### Что проверено и исключено измерениями (не гипотезы)

| Что проверяли | Результат |
|---|---|
| Шейдер A — без uniform/varying | fault тот же (`0x58`, `fsdc` VA 0) |
| Шейдер B — с uniform | fault тот же |
| Шейдер D — с VBO | fault тот же |
| `MOG_SKIP_FULLSCREEN=1` (только фрагмент) | fault есть |
| Остановленный композитор `phoc` | fault есть — композитор не виноват |
| Системный Mesa 22.3.6 из Debian bookworm | **panfrost отсутствует** (`/usr/lib/aarch64-linux-gnu/dri/`), для тестов непригоден |
| Маппинг памяти kbase (`MEM_ALLOC` / `SAME_VA`) | рабочий: CPU- и GPU-адреса совпадают |

Источник: `-after-reboot.md` §2/§3, `-session-summary.md` §«Исключено измерениями»,
`-fragment-null.md`.

### Сборка Mesa на самом устройстве и ловушка thin-архива (дописано 15:30)

Коротко: **сборка на телефоне доведена до рабочего состояния** (объект и линковка),
но «полная пересборка через ninja» на устройстве недоступна. Подробный разбор —
`11-BUILD.md` §7f; здесь только факты, важные для T-03.

1. **Пакеты на устройстве:** `gcc`, `meson`, `ninja`, `libdrm-dev`, `libzstd-dev`,
   `libexpat1-dev` (последние два нужны линкеру: `-lzstd`, `libexpat.a`).
2. **Команда компиляции** берётся из `build.ninja` и запускается нативным
   `gcc 12`; из ARGS выбрасываются clang-специфичные токены: `--target`,
   `--sysroot`, `-Qunused-arguments`, `-B…clang`, остатки `-Werror=…` и
   clang-предупреждения (`-W*-declaration`, `-W*-prototypes` и т.п. — они остаются
   отдельными токенами после удаления `-Werror=`, помогают только
   индивидуальные `sed`). Объект `pan_jm.c` (`PAN_ARCH=9`) собирается **~3 с**.
3. **Для линковки нужны:** настоящий `dri_target.c.o` из хост-сборки (в нём
   определён `kmsro_driver_descriptor`); `g++` вместо `gcc` — для C++-символов
   pipe-loader; удаление дубля `pipe_loader_drm.c.o` (дубль `sw_helper`);
   `libzstd-dev` / `libexpat1-dev`. Линковка по `LINK_ARGS` из `build.ninja`
   (`/tmp/cc_link3.sh`) — **~100 с**, затем `strip --strip-debug` и подмена
   в `/root/gl`.
4. **Ловушка (главная находка дня):** в перенесённой конфигурации
   `/tmp/mesabuild` файл `libpanfrost-v9.a` — **тонкий (thin) архив**, 2286 байт,
   без содержимого, только ссылки на объекты. Правка `ar rcs` превращает его
   в обычный архив **из одного объекта**, а `ninja` при сборке снова генерирует
   тонкий. Из-за этого правки `jm_emit_fragment_job` (диагностики
   `FRAGSIMPLE` / `DRAWDRAW3`) в собранный `pan_jm.c.o` попадали, а в
   `libgallium` — **нет**: там оставалась прежняя функция, и фрагментный job
   продолжал собираться как `HEADER+PAYLOAD`. Это и есть причина, почему три
   итерации правок «не влияли» на дамп. См. `-build-trap.md`.
5. **Работающий обход:** `rm -f libpanfrost-v9.a && ar rcs libpanfrost-v9.a
   libpanfrost-v9.a.p/*.o` (**8 объектов**) → линковка `/tmp/cc_link3.sh`
   (~100 с) → `strip --strip-debug` → подмена в `/root/gl`. При этом тонкий архив
   становится обычным и правки реально попадают в библиотеку.
6. **`ninja` в этом дереве не работает:** регенерация `build.ninja`
   (`meson --internal regenerate`) падает, а после её отключения сборка
   упирается в путь `<local>/mesa-tools/mesa_clc` (инструмент хоста).
   Поэтому на устройстве собираются отдельные объекты вручную, а не через `ninja`.
7. **Размер и результат:** после `strip --strip-debug` рабочая библиотека —
   **26 172 048 байт (≈26.2 МБ)**, md5 `9226f42463a607ce91d6ddc319e3ddbc`
   (проверено на устройстве 2026-12-10 15:35; все четыре `.bak` идентичны).
   Цифра 20.9 МБ (20 929 704) в `-device-build.md` относится к первому варианту
   сборки (md5 `c3ae539b`, падал `Segmentation fault`), в рабочую цепочку не
   входит. Собранная на устройстве библиотека с
   диагностикой `POSMAP` прогнана: `gl_smoke` раскрутился, P9 135/65536, `0x58` —
   как в рабочей сборке, то есть **инструменты сборки рабочие**, а дефект — в
   логике фрагментного пути. [ОБНОВЛЕНО 2026-12-10 15:55] После правки ShaderEnv
   `0x58` больше не возникает, P9 = 190/65536; рабочая сборка —
   md5 `ab56350fb44037f339966782a203a446` (26 206 720 Б). Детали —
   `reports/2026-12-10-lead-T03-shaderenv-offsets.md`.

### Энергопотребление (важно для длительных сборок)

[ФАКТ] С запущенным стеком (`phoc` + `mogen-blit`) разряд **−0.32…−0.38 А**;
после остановки стека — только **−0.05…−0.07 А**. Для любой длительной сборки или
серии экспериментов стек надо гасить (`mogen-phosh-launch` поднимает обратно).
Источник: `-session-summary.md`, заход 12:30–12:40.

### Что снято или исправлено

- **[ИСПРАВЛЕНО 2026-12-10] `shader=0x5ff8000000` в Varying-секции — не «сдвиг
  на 128 КиБ», а мусор.** Строка `VAR` в дампе `kbase_jm.c` читалась по
  смещению 96 слов (384 Б) вместо 320 Б (80 слов), то есть мимо секции.
  Реальная позиция Varying — 320 Б от `jc`. Как улика значение непригодно
  (см. `-fragment-null.md`, `-session-summary.md`).
- **[ИСПРАВЛЕНО 2026-12-10] «Виновник — пустой фрагментный ShaderEnv» —
  неполная формулировка.** Правильно: фрагментный job собирался **без Draw**,
  а правки не доходили до бинарника из-за thin-архива (см. `-position-ok.md`,
  `-build-trap.md`).
- [ФАКТ] Барьер — **не** kbase и не железо: `kbase_open` после
  перезагрузки работает, память (MEM_ALLOC/SAME_VA) маппится, вершина и тилер
  проходят.
- [ГИПОТЕЗА] Остаётся открытым: передаётся ли Draw в fragment job на v9 через
  отдельный указатель в `Payload.Framebuffer` (`fbd`, `panfrost_emit_fbd`) —
  сверка нашего `jm_emit_fragment_job` с апстримом Mesa `5a07217f` на
  правильной сборке ещё не сделана.

### Про fps: что есть в отчётах, а чего нет

| Цифра | Источник | Как читать |
|---|---|---|
| **3918.53 fps** | `reports/2026-12-09-T03-gpu-18-defects.md`, P10 (100 кадров 256×256) | **не показатель GPU**: замер идёт без `glFinish`, а submit в тот день возвращал ошибку — цифра невалидна |
| **686 fps** | `reports/mali-gles-deep-reverse.md:615` — открытый `panvk-kbase-android` на **Poco X6 Pro** (D3D11-куб) | **внешний эталон** с другого устройства, не наше измерение |
| 2 fps / 30–90 fps | Phosh (pixman) / `mogen-blit` | программный рендер, не GPU |

[ФАКТ] **Цифры «88 тыс. fps» в отчётах нет.** Проверено `grep` по всему дереву
документации: совпадений нет, кроме упоминаний «88k в отчётах нет». Если она
где-то встречается — это ошибка или пересказ, а не замер; в `-shortest-path.md`
это сказано прямо.

### Бэкапы и рабочая библиотека (на 15:30)

- рабочая `libgallium-26.3.0-devel.so` — md5 `9226f42463a607ce91d6ddc319e3ddbc`
  (98 МБ → 20.9–26.2 МБ после `strip --strip-debug`; точный размер в отчётах
  расходится, см. «Открытые противоречия»), лежит в `/root/gl`;
- рядом четыре `.bak`: `libgallium-good-1328.bak`, `libgallium-full-1309.so.bak`
  (проверенный источник отката), `libgallium-orig-1318.so.bak`,
  `libgallium-cur.bak`;
- пользовательский слой целиком — `/root/hostess_backup_0933.tar` (237 МБ).
  Полный перечень и правило отката — `12-BACKUPS.md`.

### Открытые противоречия (не разрешены на 15:30)

> [ОБНОВЛЕНО 2026-12-10 15:55] Заголовок оставлен историческим: часть
> пунктов ниже уже помечена `[РЕШЕНО 2026-12-10 15:35]`.

- [ПРОТИВОРЕЧИЕ] Оба файла-источника из таблицы fps
  (`2026-12-09-T03-gpu-18-defects.md`, `mali-gles-deep-reverse.md`) цитируются по
  отчёту `-shortest-path.md`, но в текущей копии `FOR_GIT/reports/` их **нет**.
  Сами цифры по первоисточнику здесь не перепроверены; проверка — найти эти файлы
  в полном репозитории отчётов или перемерить fps на устройстве с `glFinish`.
- [РЕШЕНО 2026-12-10 15:35] Размер собранной на устройстве `libgallium` после `strip`:
  **20.9 МБ** в `-device-build.md` против **26.2 МБ** в `-position-ok.md`.
  Оба отчёта про одну и ту же цепочку «объект → линковка → strip». Требует
  проверки `ls -l /tmp/mesabuild/...` и md5 полученного файла на устройстве.
  **Вердикт: верно 26.2 МБ** (26 172 048 байт, md5 `9226f424…`, все четыре
  `.bak` идентичны); 20.9 МБ (20 929 704) — первый вариант сборки
  (md5 `c3ae539b`), падавший `Segmentation fault`.
- [РЕШЕНО 2026-12-10 15:35] Время перезагрузки: `-after-reboot.md` — перезагрузка в
  10:05–10:20, а `-kbase-open.md` в 10:40 пишет «boot 09:17, uptime 15 мин»,
  то есть ещё без перезагрузки. Похоже, отчёты писались в разных ветках сессии
  (хост/устройство) и на устройстве было больше одной перезагрузки. На факт
  «после перезагрузки kbase поднялся» это не влияет, но хронологию дня надо
  сверять по `uptime` на устройстве.
  **Вердикт:** в этот день было **два старта** — ~09:17 (до перезагрузки,
  данные `-kbase-open.md`) и **10:06**, после которого `mali_kbase` поднялся
  (проверено: `uptime` 3:14 в 13:20:48 → старт 10:06). Противоречия нет:
  отчёты описывают разные загрузки одного дня.

### Следующий шаг

> [ОБНОВЛЕНО 2026-12-10 15:45] Пункты 1–2 ниже **выполнены** в сборке 15:30
> (26 206 720 Б): архив пересобран, `libgallium` слинкована и лежит в
> `/root/gl` с исправлением ShaderEnv. Актуальный следующий шаг — разбор
> падения фрагментного задания (`0x04 TERMINATED`), см. «Уточнение 15:45»
> выше. Пункт 3 (прогон `gl_smoke`/`FRAGDUMP`) остаётся в силе.

1. Пересобрать архив panfrost **из всех объектов**: удалить
   `libpanfrost-v9.a` и создать заново `ar rcs libpanfrost-v9.a
   libpanfrost-v9.a.p/*.o` (8 объектов; см. `-build-trap.md`, §«Обходной
   путь», п.2). Тонкий архив при этом становится обычным.
2. Слинковать `libgallium` и подменить её в `/root/gl` (**после** копии
   рабочей — md5 `9226f42463a607ce91d6ddc319e3ddbc`, см. `12-BACKUPS.md`).
3. Прогнать `gl_smoke` и снять `FRAGDUMP`: появились ли в fragment job
   Draw/ShaderEnv и изменился ли fault. **Только после этого** выводы про
   Draw и `fbd` (см. `-fragment-draw.md`, `-build-trap.md`) станут
   достоверными.

> [ФАКТ 2026-12-10 15:55] Пункты 1–2 уже выполнены и проверены: в `/root/gl`
   стоит сборка с правкой ShaderEnv — md5 `ab56350fb44037f339966782a203a446`,
   26 206 720 Б; эталон отката — `libgallium-good-1328.bak` (md5 `9226f424…`,
   26 172 048 Б). `0x58` на slot 1 исчез, фрагментное задание по-прежнему
   `0x04 TERMINATED`. Актуальные шаги — «Следующий шаг по фрагменту» выше и
   `reports/2026-12-10-lead-T03-shaderenv-offsets.md` §5.

---

## 9. Штатный путь: команды для следующего запуска

Дальнейшие пути, по убыванию реалистичности.

1. **Развернуть bionic-окружение целиком.** bionic-линкер, bionic libc,
   программы собраны против bionic, `linker.config.pb` через `linkerconfig`
   с APEX-окружением. Объём: не менее полного рабочего дня. Смысл: получить
   GLES. Проверенное препятствие: `__libc_preinit` и формат конфига.
2. **Пересборка ядра под Panfrost.** `CONFIG_DRM_PANFROST=y`, G78 в таблицу
   моделей, пересборка вендорских модулей, прошивка `boot.img`. Объём: часы,
   риск окирпичивания. Поддержка Valhall в 6.1 неполная.
3. **Оставить как есть.** Драйвер работает, `/dev/mali0` доступен. Композитор
   на pixman, кадры через `mogen-blit` — 30-90 fps (с 2026-12-09).

---

## 10. Связанные документы

| Файл | Содержание |
|---|---|
| `reports/mali-gles-reverse.md` | полный реверс библиотеки: карта 488 символов, разбор pbuffer-пути, варианты прослойки, 697 строк |
| `reports/mali-gles-evidence.md` | практическая проверка на устройстве: backtrace SIGTRAP, проверка bionic-линкера, отказ `linkerconfig` |
| `research/gpu/mali-shim/` | артефакты прослойки: `android_shim.c` (64 заглушки), version scripts, `verify.sh`, `mali_probe.c`, собранные `.so` |
| `research/gpu/09-GPU-REVIEW.md` | разбор ложных утверждений версии от 27.11.2026 |
| `research/gpu/GPU-CHAIN.md` | схема зависимостей GPU, команды проверки |
| `research/gpu/mali-chain-ru.png` | схема цепочки на русском |
| `research/gpu/Module.symvers.device` | эталонный список символов с устройства |
| `research/gpu/mods/gpu_opp.c` | исходник модуля OPP |
| `reports/2026-12-10-lead-T03-build-trap.md` | **10 декабря: почему правки фрагмента не доходили** (тонкий архив `libpanfrost-v9.a`, 2286 байт, обход `ar rcs` из 8 объектов) |
| `reports/2026-12-10-lead-T03-shaderenv-offsets.md` | **10 декабря 15:30–15:55: причина `0x58` — смещения ShaderEnv** (+64/+80/+96/+112 вместо +32/+40/+48/+56), структура v9 по `genxml/v9.xml`, замер до/после, что осталось по фрагменту |
| `reports/2026-12-10-lead-T03-device-build.md` | 10 декабря: сборка Mesa на телефоне — пакеты, clang-флаги, линковка (`dri_target.c.o`, `g++`, `libzstd-dev`, `libexpat1-dev`) |
| `reports/2026-12-10-lead-T03-position-ok.md` | 10 декабря: `POSMAP equal=1`, POSITION на месте |
| `reports/2026-12-10-lead-T03-fragment-draw.md` | 10 декабря: три варианта fragment Draw, всё равно `0x58` |
| `reports/2026-12-10-lead-T03-fragment-null.md` | 10 декабря: место отказа (fragment job → `fsdc` VA 0) |
| `reports/2026-12-10-lead-T03-session-summary.md` | 10 декабря: сводка с сырыми фактами и поправкой диагностики `VAR` |
| `reports/2026-12-10-lead-T03-shortest-path.md` | 10 декабря: что верно и что неверно про fps (`3918.53`, `686`) |
| `reports/README.md` | индекс всех отчётов, включая полный список 15 отчётов T-03 за 10 декабря |
| `08-CONSOLE.md` | управление устройством, SSH |
| `13-DEVICES.md` | полная инвентаризация оборудования |

---

*Документ создан 7 декабря 2026, уточнён 8 декабря 2026 (формулировка про
прослойку символов: статическая замкнутость не равна рабочей загрузке).*
*10 декабря 2026: добавлен §8.6 «Состояние T-03 на 2026-12-10» и уточнение в
шапке; §8.0 оставлен как история утреннего состояния.*
*10 декабря 2026, 15:30: §8.6 дополнен — хеш `bc73f97d`, вариантность номера
шейдерного ядра в fault (`0x2270`/`0x270`/`0x70`), список исключённых
измерениями гипотез, подробности сборки на устройстве и ловушки thin-архива,
энергопотребление стека, бэкапы `/root/gl`, открытые противоречия.
Ничего не удалялось; прежний текст оставлен.*
*10 декабря 2026, 15:55: §8.6 дополнен по отчёту `-shaderenv-offsets.md` —
корневая причина `0x58` (смещения ShaderEnv) исправлена, fault slot 1 исчез,
P9 = 190/65536, рабочая сборка md5 `ab56350f…`; что осталось по фрагменту.*
*Источники: исходники `mali_pixel` из
`<local>/toolchain/google-gpu/gpu-bluejay-a14/mali_pixel/`, dmesg устройства, sysfs,
`/sys/firmware/devicetree/base/`.*

> **[РАЗРЕШЕНО 2026-12-10 15:35, проверено на устройстве]** Расхождение размеров
> снято прямым замером: рабочая `libgallium-26.3.0-devel.so` — **26 172 048 байт
> (≈26.2 МБ)**, md5 `9226f42463a607ce91d6ddc319e3ddbc`; все четыре копии
> (`libgallium-full-1309.so.bak`, `libgallium-good-1320.so.bak`,
> `libgallium-good-1328.bak`, `libgallium-orig-1318.so.bak`) — тот же размер и тот
> же md5. Цифра **20.9 МБ (20 929 704)** относится к **первому** варианту сборки
> (md5 `c3ae539b`, падал `Segmentation fault` до вывода); в рабочую цепочку она
> не входит. Считать верным: 71 МБ → **26.2 МБ** после `strip --strip-debug`.

> [ФАКТ 2026-12-10, снято лидом] Уточнение: рабочая на 15:30 —
> **26 206 720 Б** (сборка 15:30, уже с исправлением ShaderEnv), резервные
> копии — 26 172 048 Б (md5 `9226f424…`). Причина `0x58` — неверные смещения
> ShaderEnv (+64/+80/+96/+112 вместо v9: 64 Б, поля @+32/@+40/@+48/@+56);
> после правки `0x58` на вершинном/тилерном исчез, остаётся `0x04
> TERMINATED` на фрагментном задании (см. «Уточнение 15:45» в начале §8.6).

  **Вердикт:** на устройстве в этот день было **два старта**: ~09:17
  (до перезагрузки, данные `-kbase-open.md`) и **10:06** — тот, после которого
  `mali_kbase` поднялся и всё поехало (проверено по `uptime` 3:14 в 13:20:48).
  Противоречия нет: отчёты описывают разные загрузки одного дня.