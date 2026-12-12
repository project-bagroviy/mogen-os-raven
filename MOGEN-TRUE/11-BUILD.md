<a id="top"></a>

# MOGEN OS on Raven Powered by MOG-1

### Project Bagroviy. Pixel 6 Pro

---

# Документ 11: Сборка Mesa под MOGEN

**Ревизия 08.12.2026.** Документ описывает подготовку собственной сборки
Mesa для Mali-G78 на MOGEN. Заполняется по мере поступления результатов от
главного агента. Всё, что ещё не подтверждено прогоном, помечено явно.

Связанные документы: `09-GPU.md` (состояние GPU и `gpu-init`),
`10-REVERSE.md` (реверс протокола и границы Android).

---

## 1. Краткий итог

| Вопрос | Ответ (обновлено 2026-12-10) |
|---|---|
| Что собираем | Mesa, бэкенд `kbase` (JM), GLES на Panfrost/PanVK |
| Исходник | Mesa 26.3-devel, коммит `5a07217f` |
| Где лежит | `<local>/mogged-mesa/mesa-5a07217f.../` (зона главного агента); на устройстве — `/tmp/mesa-src`, `/tmp/mesabuild` (§7f) |
| Что уже сделано | распаковка, копирование `kbase_kmod.c`/`.h`, правка `meson.build`; **драйвер собран 9 декабря (§7d), Gallium собран на хосте и пересобран на самом устройстве 10 декабря (§7f)** |
| Собран ли бинарь | **да**: `libgallium-26.3.0-devel.so`; на 15:55 рабочая — md5 `ab56350fb44037f339966782a203a446` (сборка с правкой ShaderEnv, 26 206 720 Б), эталон отката — `9226f42463a607ce91d6ddc319e3ddbc` (§7f, `12-BACKUPS.md`) |
| Проверено ли на устройстве | **да**: `gl_smoke` — EGL-контекст, шейдеры, FBO, draw; `0x58` на slot 1 (вершина/тилер) после правки исчез, фрагментное задание `0x04 TERMINATED`, кадра нет (P9 = 190/65536) |
| Что блокирует | падение фрагментного задания (`0x04 TERMINATED`); гипотезы — нулевой TLS и формат `PAYLOAD.Framebuffer`; ловушка thin-архива `libpanfrost-v9.a` (§7f.4) |

> [ОБНОВЛЕНО 2026-12-10] Прежний текст этого раздела («ответ на 08.12.2026»,
> «ни одной собранной библиотеки пока нет», «статус документа:
> подготовительный») устарел: 9 декабря собран драйвер (§7d), 10 декабря
> Gallium собран и проверен на устройстве (§7f). Журнал (§8) и раздел 7c
> «Чего ждём» сохранены как история на 8 декабря, их статус к 10 декабря
> не относится.

---

## 2. Границы ответственности

- Каталог `<local>/mogged-mesa/` — **зона главного агента**. Ревизор
  его не изменяет и не собирает в нём: любые правки там могут разойтись
  с параллельной работой.
- Этот документ фиксирует **что описано и что проверено**, а не заменяет
  сборочные скрипты.

---

## 3. Что скачано и распаковано

| Элемент | Значение | Статус |
|---|---|---|
| Версия Mesa | 26.3-devel | по сообщению главного агента |
| Коммит | `5a07217f` | по сообщению главного агента |
| Каталог | `mogged-mesa/mesa-5a07217f.../` | по сообщению главного агента |

Проверка со стороны ревизора: содержимое `mogged-mesa/` не читалось
сознательно, чтобы не создавать нагрузку на каталог во время сборки.
Итоговое дерево и контрольные суммы коммита надо зафиксировать, когда
главный агент пришлёт результат.

---

## 4. Что скопировано из эталона

| Файл | Куда | Назначение |
|---|---|---|
| `kbase_kmod.c` | `src/panfrost/lib/kmod/` | реализация протокола kbase (JM) |
| `kbase_kmod.h` | `src/panfrost/lib/kmod/` | заголовок |

Эталон с патчами находится в `research/gpu/mali-reverse/ref/`
(`p001/p002/p021/p022` — исходники, `jm004/jm005/jm007/jm008` — поправки).
Объём собственного JM-бэкенда по отчёту — 2 224 строки
(`reports/mali-native-path.md:16`); независимый пересчёт этой суммы пока
не сделан (см. `reports/audit-2026-12-08.md`, п.10).

---

## 5. Правки сборки

### 5.1 `meson.build`

Добавлена строка подключения источника:

```
'kbase_kmod.c'
```

в список файлов цели `src/panfrost/lib/kmod/`. Иного описания правки пока
нет — точный контекст (какой target, какая строка) надо зафиксировать при
следующем сообщении.

### 5.2 Что ещё потребуется (по разбору эталона)

По `ref/jm005.patch` и `ref/p001.patch` сборка опирается на два параметра
памяти, которые надо выставить в коде бэкенда:

```c
/* EXEC_VA зона: в эталоне было { .va_pages = 0x100000 } */
struct kbase_ioctl_mem_exec_init exec_init = {
   .va_pages = (4ull << 30) / kbase_kmod_page_size(),
};

/* JIT: в эталоне было { .va_pages = 1ull << 25 } */
struct kbase_ioctl_mem_jit_init jit_init = {
   .va_pages  = (128ull << 30) / kbase_kmod_page_size(),
   .phys_pages = (128ull << 30) / kbase_kmod_page_size(),
};
```

Пояснения из патча:

- EXEC_VA зона нужна только для аллокаций `BASE_MEM_PROT_GPU_EX` на
  64-битных клиентах (uapi `kb_mali_kbase_ioctl.h:340-341`). Её отсутствие
  **не фатально**: аллокации GPU_EX откатываются на `CUSTOM_VA`.
- JIT-инициализация не фатальна для перечисления устройств, но ломает
  tiler-кучи, поэтому важно предупредить о её отказе.

Эти значения — страничные счётчики, а не байты; ошибка на единицу
масштаба здесь типична (как и была при первом обращении к `MEM_EXEC_INIT`
номером 26 вместо 38).

---

## 6. Механика kbase, которую нельзя потерять при сборке

Ниже — то, что было добыто реверсом и что напрямую влияет на корректность
сборки. Ошибка в любом из пунктов даёт падение не на сборке, а в рантайме.

### 6.1 `MEM_ALLOC` возвращает cookie, а не адрес

```
ioctl MEM_ALLOC -> cookie
mmap(fd, offset=cookie) -> CPU VA == GPU VA
```

Без `mmap` клиент «проходит» протокол, но памятью не владеет.

### 6.2 `MEM_EXEC_INIT` — номер 38

```
кодировка: 0x40088026 -> nr=38, type=0x80, size=8, dir=1
uapi:      kb_kbase_uapi.h:601, kb_mali_kbase_ioctl.h:347
ошибка nr=26 даёт errno=25 (ENOTTY)
```

### 6.3 Результат приходит чтением, а не ioctl

```
JOB_SUBMIT -> poll(POLLIN) -> read(fd, &event_v2, 24)
event_code == 0x01 -> DONE
event_code &  0x40 -> ERROR
```

### 6.4 Размеры структур

```
base_jd_atom (JM-обёртка эталона) = 64 байта
base_jd_atom_v2 (структура ядра)  = 56 байт
base_jd_event_v2                  = 24 байта
```

Смешивать 64 и 56 нельзя: ядро и клиент должны договориться об одной из них.

### 6.5 Идентификатор GPU

Ядро сообщает в dmesg: `GPU identified as 0x2 arch 9.2.0 r0p1 status 0`.
В кодировке kbase `gpu_id = (MAJOR<<24)|(MINOR<<16)|(STATUS<<8)|PRODUCT`,
то есть `0x9020002`. Не путать с `0x9000002` — это номер, под который
собран сам DDK (arch 9.0, MINOR=0), он упоминается в сообщении блоба
`reports/mali-native-path.md:314`.

Значение `0x9202`, которое встречалось в документах, в эту кодировку не
укладывается и как идентификатор GPU не используется. Разбор —
`10-REVERSE.md`, раздел о параметрах GPU и `reports/audit-2026-12-08.md`,
п.12.6.

### 6.6 Что известно о работе GPU и что нет

Для настройки сборки важно не переоценить достигнутое.

Установлено прогоном (`research/gpu/native/evidence/run-2026-12-08.log`):
открытие `/dev/mali0`, версия протокола, параметры GPU, `SET_FLAGS`,
`MEM_ALLOC` с рабочим SAME_VA маппингом, приём `JOB_SUBMIT`, чтение
события с дескриптора.

Не установлено: исполнение команд GPU (атом ушёл с `jc = 0`), связь
события с отправленным атомом (метка `udata` не вернулась), освобождение
через ioctl `MEM_FREE` (клиент делает только `munmap`).

Следствие для сборки: Mesa на этом этапе можно собирать и связывать, но
первое исполнение реальной команды потребует job chain Valhall, а не
только `kbase_kmod` из эталона.

---

## 7. Конфигурация: пройдена

`meson setup` завершился успешно. Команда:

```
meson setup build-test \
  -Dvulkan-drivers=panfrost -Dgallium-drivers= -Dglx=disabled -Degl=disabled \
  -Dgles1=disabled -Dgles2=disabled -Dplatforms= -Dllvm=enabled \
  -Dvalgrind=disabled -Dbuildtype=release
```

Фактические значения опций, прочитанные из `build-test/meson-info/intro-buildoptions.json`:

```
buildtype        = 'release'
vulkan-drivers   = ['panfrost']
gallium-drivers  = []
glx              = 'disabled'
egl              = 'disabled'
gles1 / gles2    = 'disabled'
platforms        = []
llvm             = 'enabled'
valgrind         = 'disabled'
mesa-clc         = 'auto'
```

Хвост вывода конфигурации:

```
llvm             : enabled
platforms        :
valgrind         : disabled
vulkan-drivers   : panfrost
Found ninja-1.13.2 at <local>/.venv-mesa/bin/ninja
```

**Что собирается и чего не собирается.** Включён только Vulkan-драйвер
`panfrost` (PanVK). Gallium, EGL, GLES1/GLES2 и платформенные окна
отключены: это чистый Vulkan-сборка без GL. Для MOGEN на этом этапе
достаточно — первым артефактом будет библиотека Vulkan.

**Целевая архитектура — хост, а не телефон.**

```
$ cc --version | head -1
cc (Debian 14.2.0-19) 14.2.0
$ uname -m
x86_64
```

Компилятор по умолчанию — системный `cc` (gcc 14.2.0, x86_64 Debian),
файла кросс-компиляции в команде `meson setup` нет. Значит собирается
**x86_64-бинарь для хоста**, а не aarch64 для Pixel 6 Pro. Каталог назван
`build-test` — по существу это проба конфигурации и сборки, а не целевой
артефакт. Для телефона потребуется отдельная конфигурация с
`--cross-file` и `aarch64-linux-gnu-gcc`.

Отдельно отмечу: в `meson-log.txt` объявлено `-DMESA_SYSTEM_HAS_KMS_DRM=1`,
то есть сборка рассчитывает на KMS/DRM-платформу. Это не мешает x86-пробе,
но для MOGEN с путём через kbase (не DRM) поведение надо будет пересмотреть.

---

## 7a. Зависимости и преодолённые препятствия

Восемь препятствий по порядку. Для каждого указано, чем заявка
подтверждается и что остаётся открытым.

### 1. glslangValidator не найден

По заявке он нужен только для `with_vulkan_overlay_layer`, `with_aco_tests`
и `with_bvh`; при текущей конфигурации эти части не собираются.
Статус: **принято**, значение имеет только для сборки тулинга, не для
`panfrost`.

### 2. libdrm не найден — создан свой `.pc`

Создан `/tmp/pc/libdrm.pc`, версия 2.4.124, указывает на `libdrm-dev`,
распакованный в `<local>/mesa-deps/sysroot`.

Подтверждение: `meson-log.txt` показывает, что зависимость найдена именно
через pkg-config с этим файлом:

```
Called: `/usr/bin/pkg-config --cflags libdrm` -> 0
-I<local>/mesa-deps/sysroot/usr/include -I<local>/mesa-deps/sysroot/usr/include/libdrm
Run-time dependency libdrm found: YES 2.4.124
```

Статус: **подтверждено**. Замечание на будущее: в `/tmp/pc/libdrm.pc`
стоит `libdir=/usr/lib/aarch64-linux-gnu`, то есть путь именно от
`aarch64`, хотя библиотеки лежат в
`<local>/mesa-deps/sysroot/usr/lib/x86_64-linux-gnu/libdrm.so`. Сейчас это не
ломает сборку (мезон берёт библиотеки из sysroot по своему механизму, а не
из `libdir` в `.pc`), но при переходе на кросс-сборку путь надо будет
привести в соответствие, иначе есть риск подцепить не ту архитектуру.

### 3. «Feature llvm cannot be enabled: CLC requires LLVM»

По заявке PanVK числится в `with_driver_using_cl`, потому требует CLC, а
CLC требует LLVM, и обойти это нельзя.

Проверено по исходнику `meson.build:1043-1051` — заявка **дословно верна**:

```meson
with_driver_using_cl = [
  with_gallium_iris, with_gallium_crocus, with_intel_vk, with_intel_hasvk,
  with_gallium_asahi, with_asahi_vk, with_tools.contains('asahi'),
  with_gallium_panfrost, with_panfrost_vk,
  ...
].contains(true)
```

`with_panfrost_vk` входит в список. Значит LLVM обязателен при
`vulkan-drivers=panfrost`. Значения `mesa-clc=disabled` действительно нет:
фактическое значение в конфигурации — `auto`, что согласуется с рассказом
о неудачных попытках `disabled`.

Статус: **подтверждено**.

### 4. LLVM 19 против LLVMSPIRVLib 17

Взяты LLVM 19.1.7 и LLVMSPIRVLib 19.1.6, потому что Mesa требует
LLVMSPIRVLib версии не ниже LLVM.

Подтверждение: `/tmp/pc/llvm.pc` содержит `Version: 19.1.7`, в флагах
компиляции присутствует `-DMESA_LLVM_VERSION_STRING="19.1.7"`.

Статус: **подтверждено** (версия LLVM). Версия LLVMSPIRVLib отдельно не
проверялась — в логе мезона она не выделяется.

### 5. SPIRV-Tools не найден

Взят пакет `spirv-tools 2025.1~rc1-1` из Debian trixie. В сборке виден
`-DHAVE_SPIRV_TOOLS`, то есть зависимость подключена.

Статус: **подтверждено**.

### 6. «SPIRV-Tools doesn't contain PR 5534» — ложная ошибка

По заявке метод `spvtools::LinkerOptions::SetAllowPtrTypeMismatch` в
заголовке есть, а проверка не проходила из-за того, что `pkg-config` не
отдавал `Cflags` (в `SPIRV-Tools.pc` `includedir` не был определён
корректно). Исправлено своим `/tmp/pc/SPIRV-Tools.pc` с явным `includedir`.

Текущий `/tmp/pc/SPIRV-Tools.pc` действительно содержит корректный
includedir:

```
prefix=<local>/mesa-deps/sysroot/usr
includedir=${prefix}/include
Cflags: -I${includedir}
```

Статус: **принято как рассказ о ходе работ**, но сама проверка PR 5534
отдельно не перепроверялась: без исходного (сломанного) `.pc` и лога
неудавшейся проверки воспроизвести «было сломано» нельзя. Факт, что
текущий `.pc` корректен и сборка идёт, — налицо.

### 7. «clangBasic not found»

Взят `libclang-19-dev` (по заявке 305 МБ распакованных), метапакет
`libclang-dev` оказался слишком мал (5828 байт).

Статус: **принято**. Размер 305 МБ и 5828 байт не перепроверялись.

### 8. Python: packaging, yaml, mako

Установлены в venv `~/.venv-mesa`. Важное наблюдение: не подмешивать
`PYTHONPATH` из sysroot — ломает mako; `PYTHONPATH` должен оставаться
пустым.

Статус: **принято**. Соответствует команде запуска сборки, где явно
выставлено `PYTHONPATH=`.

### Сводка: что подтверждено независимо

| Пункт | Подтверждение |
|---|---|
| Конфигурация прошла | `intro-buildoptions.json` содержит заявленные значения |
| `meson.build:1046` и CLC/LLVM | прочитано в исходнике, совпало |
| LLVM 19.1.7 | `llvm.pc` и `-DMESA_LLVM_VERSION_STRING` |
| libdrm 2.4.124 через свой `.pc` | `meson-log.txt` |
| SPIRV-Tools подключены | `-DHAVE_SPIRV_TOOLS` |
| Сборка запускается, ошибок на момент записи нет | `/tmp/build.log`, 447 и далее шагов |

---

## 7b. Ход сборки

```
nohup ninja -C build-test
```

Окружение:

```
SYS=$HOME/mesa-deps/sysroot
PATH=$HOME/.venv-mesa/bin:$SYS/usr/bin:$PATH
PYTHONPATH=            (пусто)
PKG_CONFIG_PATH=/tmp/pc
LD_LIBRARY_PATH=$SYS/usr/lib/llvm-19/lib:$SYS/usr/lib/x86_64-linux-gnu
```

**Сборка остановилась с ошибкой на 448-м шаге из 1100.**

```
[448/1100] Compiling C++ object src/compiler/clc/liblibmesaclc.a.p/clc_helpers.cpp.o
ninja: build stopped: subcommand failed.
```

Причина остановки — не CLC, а ошибка компиляции `kbase_kmod.c` (разбор
ниже). Заявленный в сообщении прогресс «202 из 1100, ошибок 0» относится
к более раннему моменту; к концу прогона появился FAILED и сборка встала.

### Открытая ошибка, найденная при проверке

В `/tmp/build.log` уже присутствует **посторонняя** строка FAILED, которую
надо разобрать. Она не остановила сборку (ninja продолжил), но это
реальная проблема:

```
FAILED: [code=1] src/panfrost/lib/kmod/libpankmod_lib.a.p/kbase_kmod.c.o
../src/panfrost/lib/kmod/kbase_kmod.c:53:10: fatal error:
    drm-uapi/mali_kbase_ioctl.h: Нет такого файла или каталога
   53 | #include "drm-uapi/mali_kbase_ioctl.h"
```

Причины и последствия:

- Заголовка `drm-uapi/mali_kbase_ioctl.h` **нет ни в дереве Mesa, ни в
  sysroot**:

```
$ find . -name "mali_kbase_ioctl.h"
(пусто)
$ ls include/drm-uapi/ | grep -i mali
(пусто)
```

- То есть сам `kbase_kmod.c` из эталона **не компилируется** в текущем
  дереве. Объектный файл `kbase_kmod.c.o` не создан.
- Сборка **остановилась именно из-за неё**: `ninja: build stopped:
  subcommand failed` на 448-м шаге (`/tmp/build.log`).
- В `build.ninja` цель `libpankmod_lib.a` включает `kbase_kmod.c.o`,
  поэтому без этого заголовка сборка не завершится вообще, а не
  «завершится без kbase». Артефакта нет вовсе.
- Сообщение главного агента «202 из 1100 шагов, ошибок 0» относится к
  более раннему моменту; на 448-м шаге сборка встала.

Что нужно сделать: положить `mali_kbase_ioctl.h` в `include/drm-uapi/`
(версии есть в `research/gpu/mali-reverse/ref/kb_mali_kbase_ioctl.h` и
`kb_kbase_uapi.h`) и пересобрать цель, затем убедиться, что
`libpankmod_lib.a` содержит `kbase_kmod.c.o`.

---

## 7d. Драйвер собран (9 декабря 2026)

### Две ошибки, которые чуть не обнулили работу

**kbase не был включён.** Опция Mesa `panfrost-kmds` по умолчанию равна
`['panfrost', 'panthor']` — это mainline-ядра, вендорского `kbase` там нет.
Признак: в собранной библиотеке строк `kbase` шесть, и все служебные,
строк `/dev/mali*` нет вообще. Такой драйвер не нашёл бы GPU ни при каких
условиях. Исправление: `-Dpanfrost-kmds=kbase`.

**glibc 2.38 против 2.36.** Первая сборка требовала `GLIBC_2.38`
через `__isoc23_sscanf`, `__isoc23_strtoll` и ещё четыре символа. Причина:
заголовки брались из sysroot Debian 13 (trixie) против glibc 2.41 — метки
версий проставляются в заголовках, поэтому межрелизный перенос даёт ложные
требования. Решение: один чистый sysroot Debian 12, собранный за один проход
через `apt-get download` для `arch=arm64`.

### Артефакт

Проверено по файлу на диске:

```
файл            dist/gpu/libvulkan_panfrost.so
размер          18 435 352 байт
md5             65ae1f8ef0611c780e53a9553ac61bde
максимум GLIBC  GLIBC_2.34 (objdump -T, наивысшая метка)
символы __isoc23  0
строк kbase     108
/dev/mali        присутствует (/dev/mali%d)
```

Отчёт сессии называл 18 595 936 байт и md5 `9b8228f2...` — файл с тех пор
пересобирался (mtime позже отчёта). Действующие значения — в таблице выше.

Требуемая версия glibc ниже целевой 2.36, то есть ABI совместим с телефоном.

### Проверка

Под qemu: `dlopen OK`, ICD v5, `vkCreateInstance -> 0`,
`physical devices: 0` — ожидаемо, под qemu нет `/dev/mali*`.
На устройстве драйвер **не запускался**: телефон разряжался.

### Что осталось

| Задача | Состояние |
|---|---|
| Запуск на телефоне | не сделан, нужен заряд |
| `PROD_ID(9,2,2)=0x090202` в таблицу моделей Mesa | **сделано** 9 декабря: запись добавлена в `pan_model.c`, GPU опознан (`gpu_id=0x92020010`), см. `09-GPU.md` §8.3 |
| Цепочка `[JOB_TYPE_JUMP_TERMINATOR, 0]` для P6 | не начато |

---

## 7e. Сборка Gallium (OpenGL) с kbase (9 декабря 2026)

Vulkan-путь (`panvk`) для arch 9 в Mesa `5a07217f` недописан, поэтому
собран Gallium. Подробности, патчи и честный статус — `09-GPU.md` §8.5.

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

[ФАКТ] Без `-Dllvm=disabled` линкуется x86_64-сборка `libLLVM` и ARM-сборка
падает.

### Артефакты

Перемерено на диске 9 декабря 2026:

| Файл | Размер | Макс. glibc |
|---|---|---|
| `dist/gpu/gl/libEGL.so.1` | 317 312 б | GLIBC_2.34 |
| `dist/gpu/gl/libGLESv2.so.2` | 68 576 б | — |
| `dist/gpu/gl/libgallium-26.3.0-devel.so` | 24 234 576 б | GLIBC_2.36 |
| `dist/gpu/gl/libgbm.so.1` | 198 880 б | GLIBC_2.36 |

Глибц на телефоне — 2.36. Требования не превышают целевую.

### Статус

Контекст создаётся, отрисовки нет: событие завершения задания не приходит.
Формулировка для отчётов — «контекст работает, отрисовка нет».
Разбор — `09-GPU.md` §8.5.

[ФАКТ] Прогоны подтверждены логами в `dist/gpu/gl/logs/` и
`research/gpu/native/logs/` (md5 идентичны):

```
eglfinal.log       13eaac1a3cdefe2bfe2ec9b57271c1d7
eglq4-context.log  60678ef0dd30c29c99c381b0b5039183
gl_smoke.log       d57ff07be1ebaf404cda061836652f61
README.md          6802cc3d475bb5a32caff73dcc7c0c75
```

`eglfinal.log` подтверждает создание контекста и строки `GL_RENDERER`/
`GL_VERSION`. `gl_smoke.log` подтверждает обратное — отрисовка не проходит:
`no completion event for atom 1 after 5000 ms`, затем `Segmentation fault`.

---

## 7f. Сборка Mesa на самом устройстве (2026-12-10)

**Ревизия раздела: 10 декабря 2026, 15:30.** Сборка впервые доведена до рабочего
состояния **на телефоне** (нативный `gcc 12`, aarch64), без кросс-компиляции и без
прошивки. Источники: `reports/2026-12-10-lead-T03-device-build.md`,
`-position-ok.md`, `-build-trap.md`, `-fragdraw.md`; текущее состояние задачи —
`09-GPU.md` §8.6.

Дерево на устройстве: исходники `/tmp/mesa-src` (395 МБ), конфигурация
`/tmp/mesabuild` (464 МБ, бывший `build-gl2`; пути переписаны на `/tmp/mesa-src`
и `/tmp/mesabuild`).

### 7f.1. Пакеты, которые ставились

```
gcc  meson  ninja  libdrm-dev  libzstd-dev  libexpat1-dev
```

[ФАКТ] `libzstd-dev` и `libexpat1-dev` нужны **линкеру**, а не компилятору:
без них не находятся `-lzstd` и `libexpat.a`. Без `libdrm-dev` не собирается
panfrost-слой (заголовки `libdrm`).

### 7f.2. Как получена команда компиляции из `build.ninja`

Готовая команда берётся из `build.ninja` (правило для `pan_jm.c.o`) и запускается
нативным `gcc`; `--target`/`--sysroot`/clang-пути при этом не нужны. Рабочий вид:

```sh
cd /tmp/mesabuild && gcc -I/usr/include/libdrm -I/tmp/mesabuild/src \
  -I/tmp/mesa-src/src -I/tmp/mesa-src/include \
  <ARGS из ninja, без clang-флагов> \
  -c -o .../pan_jm.c.o /tmp/mesa-src/src/gallium/drivers/panfrost/pan_jm.c
```

`PAN_ARCH=9` уже присутствует в ARGS из `build.ninja`.

**Что выбрасывается из ARGS** (clang-специфичное):

- `--target=…` и `--sysroot=…`;
- `-Qunused-arguments`;
- `-B…clang` (путь к clang-бинам);
- `-Werror=…` и остатки clang-предупреждений (`-W*-declaration`,
  `-W*-prototypes` и т.п.) — после удаления `-Werror=` они остаются
  **отдельными токенами**, поэтому нужны индивидуальные `sed`, а не одно
  удаление.

[ФАКТ] Компиляция одного объекта `pan_jm.c` — **~3 с**.

### 7f.3. Что нужно для линковки

1. **Настоящий `dri_target.c.o` из хост-сборки** — в нём определён
   `kmsro_driver_descriptor`. Собственные заглушки `kmsro_driver_descriptor`,
   `zink_driver_descriptor`, `sw_screen_create_vk`, `noop_screen_create`
   (`/tmp/mesabuild/stub_kmsro.o`) — обходной вариант, но с настоящим объектом
   линковка получается рабочей.
2. **`pipe_loader_drm.c.o` удалить** — он дубль `sw_helper`.
3. **`g++` вместо `gcc`** на шаге линковки — для C++-символов pipe-loader.
4. **`libzstd-dev`, `libexpat1-dev`** — иначе `-lzstd` и `libexpat.a` не
   находятся.
5. symlink-скрипты `dri.sym`, `dri.dyn` (в хост-дереве `build-gl2` и
   `src/gallium/targets/`).

Линковка по `LINK_ARGS` из `build.ninja` (скрипт `/tmp/cc_link3.sh`) —
**~100 с**. Затем:

```
strip --strip-debug libgallium-26.3.0-devel.so   # 20.9 МБ в отчёте -device-build
```

и подмена в `/root/gl` (предварительно сохранив рабочую — правило в
`12-BACKUPS.md`).

### 7f.4. Ловушка: thin-архив `libpanfrost-v9.a`

[ФАКТ] В перенесённой конфигурации `/tmp/mesabuild` файл `libpanfrost-v9.a` —
**тонкий (thin) архив**: **2286 байт**, без содержимого, только ссылки на
объекты.

Ошибка, которую легко повторить: править архив через `ar rcs` с одним новым
объектом. Тогда:

- `ar rcs` **превращает тонкий архив в обычный** и кладёт в него только
  переданный объект (остальных 7 в нём нет);
- `ninja` при сборке снова генерирует тонкий архив;
- в результате собранный `pan_jm.c.o` содержит правки (например,
  `MOGEN FRAGSIMPLE`/`DRAWDRAW3`), а в `libgallium` попадает **прежняя**
  `jm_emit_fragment_job`.

[ФАКТ] Проверка: `strings libpanfrost-v9.a.p/pan_jm.c.o | grep FRAGSIMPLE` = 1,
но в логе `gl_smoke` ни `FRAGSIMPLE`, ни `DRAWDRAW3` нет, при том что `POSMAP`
(эмиттер из той же функции) есть. Значит в собранной библиотеке другой код —
правки не попали в бинарник.

**Работающий обход** (проверен):

```sh
rm -f libpanfrost-v9.a
ar rcs libpanfrost-v9.a libpanfrost-v9.a.p/*.o      # 8 объектов, архив становится обычным
sh /tmp/cc_link3.sh                                  # линковка ~100 с
strip --strip-debug .../libgallium-26.3.0-devel.so
```

[ФАКТ] `ninja` в этом дереве не работает вообще: регенерация `build.ninja`
(`meson --internal regenerate`) падает на неверных путях, а после отключения
регенерации сборка упирается в `<local>/mesa-tools/mesa_clc` — путь к
инструменту хоста. Поэтому на устройстве собирают отдельные объекты вручную,
а не `ninja -C`.

### 7f.5. Статус и ограничения

- Инструменты сборки рабочие: собранная на устройстве библиотека с `POSMAP`
  прогнана — `gl_smoke` раскрутился, P9 135/65536, `0x58` как в рабочей сборке.
- Первый вариант линковки (без `-g`, без настоящего `dri_target.c.o`) падал
  `Segmentation fault` сразу на `pan_disk_cache_init` (`assert(build_id note)`) —
  это несовместимость инструментов/ABI, а не наш правленый код.
- «Полная пересборка через `ninja`» на устройстве недоступна (см. выше);
  собираются точечные объекты.
- [ПРОТИВОРЕЧИЕ] Размер после `strip`: 20.9 МБ (`-device-build.md`) против
  26.2 МБ (`-position-ok.md`). Требует сверки `ls -l`/md5 на устройстве.
- Для длительной сборки гасить стек: с `phoc`+`mogen-blit` разряд
  −0.32…−0.38 А, без них −0.05…−0.07 А (`09-GPU.md` §8.6).

---

## 7c. Чего ждём

| Ожидание | Почему важно |
|---|---|
| Устранение ошибки `mali_kbase_ioctl.h` | **блокер**: сборка встала на 448/1100 |
| Сборка целевой `libvulkan_panfrost.so` | первый собранный артефакт |
| Кросс-конфигурация под aarch64 | текущая сборка — x86_64 для хоста |
| Формат job chain Valhall | без него нет отрисовки даже при собранной Mesa |

---

## 8. Журнал

### 08.12.2026, вечер: конфигурация пройдена

- `meson setup build-test` прошёл, опции зафиксированы в разделе 7.
- Преодолены 8 препятствий (раздел 7a).
- `ninja -C build-test` дошёл до 448 из 1100 и **остановился**:
  не найден `drm-uapi/mali_kbase_ioctl.h`, см. 7b.
- Бинарного артефакта нет.
- Целевая архитектура — хост x86_64, не телефон.

### 08.12.2026, ранняя ревизия

- Mesa 26.3-devel распакована, коммит `5a07217f`.
- `kbase_kmod.c` и `kbase_kmod.h` скопированы в `src/panfrost/lib/kmod/`.
- В `meson.build` добавлена строка `'kbase_kmod.c'`.
- Сборка не запускалась, бинаря нет.

---

## 9. Известные риски

1. **БЛОКЕР: `kbase_kmod.c` не компилируется.** Заголовок
   `drm-uapi/mali_kbase_ioctl.h` отсутствует в дереве и в sysroot, сборка
   остановлена на 448/1100. Артефакта нет. Раздел 7b.
2. **Собирается не то, что нужно телефону.** Текущая конфигурация даёт
   x86_64-бинарь для хоста; для Pixel 6 Pro нужна кросс-конфигурация.
3. **Нет первого пикселя.** Управление GPU из собственного кода проверено
   до `JOB_SUBMIT`, но исполнение задания не доказано (см. `10-REVERSE.md`,
   раздел «Что не подтверждено»). Формат job chain Valhall не закрыт.
4. **Числа GPUPROPS не подтверждены дампом.** Ориентироваться на dmesg
   (`PRODUCT 0x2`, arch 9.2.0 r0p1), а не на таблицу из документа 10.
5. **Копии документации расходились.** `01-MANIFEST.md`,
   `05-APPROACHES.md`, `06-PID1-PATH.md`, `07-BREAKTHROUGH.md` и
   `08-CONSOLE.md` в `FOR_GIT` и `MOGEN-TRUE` различались. Решение:
   первичен `MOGEN-TRUE`. См. `reports/audit-2026-12-08.md`, п.8.1.

---

## 10. Связанные документы

| Файл | Содержание |
|---|---|
| `09-GPU.md` | состояние GPU: что заведено, как работает `gpu-init`, выбор драйвера |
| `10-REVERSE.md` | реверс `libGLES_mali.so`: протокол, границы Android, нативный путь |
| `reports/mali-native-path.md` | что надо написать поверх эталона, объём JM-бэкенда |
| `reports/2026-12-10-lead-T03-device-build.md` | 10 декабря: сборка Mesa на самом телефоне — пакеты, clang-флаги, линковка |
| `reports/2026-12-10-lead-T03-build-trap.md` | 10 декабря: тонкий архив `libpanfrost-v9.a` и рабочий обход |
| `reports/mali-gles-deep-reverse.md` | протокол ioctl, классификация внешних вызовов |
| `reports/mali-gles-reverse.md` | карта 488 символов, варианты прослойки |
| `reports/audit-2026-12-08.md` | ревизия утверждений о GPU, пересчёт чисел |
| `research/gpu/native/kbase_native_probe.c` | собственный клиент на glibc |
| `research/gpu/native/kbase_gpuprops_dump.c` | дампер параметров GPU |
| `research/gpu/mali-reverse/ref/` | эталон: патчи и исходники `kbase_kmod` |

---

*Документ создан 8 декабря 2026.*

*10 декабря 2026, 15:30: добавлен раздел 7f «Сборка Mesa на самом устройстве»
(пакеты, команда из `build.ninja`, выбрасываемые clang-флаги, требования
линковки, ловушка thin-архива и обход, тайминги). Прежний текст не удалялся.*

*Состояние на 8 декабря 2026: конфигурация Mesa пройдена, **сборка
остановлена на 448 шаге из 1100**. Причина — отсутствует заголовок
`drm-uapi/mali_kbase_ioctl.h`, из-за чего не компилируется
`kbase_kmod.c` и цель `libpankmod_lib.a`. Артефакта нет. Подробно —
раздел 7b. Кроме того, текущая конфигурация собирает x86_64 для хоста,
а не aarch64 для телефона (раздел 7).*

*Источники: вывод `meson setup` и `intro-buildoptions.json`,
`meson-log.txt`, `/tmp/build.log`, `research/gpu/mali-reverse/ref/`,
uapi-заголовки `common/include/uapi/gpu/arm/midgard/`, dmesg устройства.*

> **[РАЗРЕШЕНО 2026-12-10 15:35, проверено на устройстве]** Размер после `strip`:
> рабочая библиотека — **26 172 048 байт (≈26.2 МБ)**, md5 `9226f42463a607ce91d6ddc319e3ddbc`
> (все четыре `.bak` идентичны). **20.9 МБ (20 929 704)** — это первый вариант сборки
> (md5 `c3ae539b`, падал `Segmentation fault`), в рабочую цепочку не входит.

> [ФАКТ 2026-12-10, снято лидом] Уточнение: сборка 15:30 —
> `/root/gl/libgallium-26.3.0-devel.so` = **26 206 720 Б**, уже с исправлением
> ShaderEnv; резервные копии = 26 172 048 Б (md5 `9226f424…`). Причина
> `0x58` — неверные смещения ShaderEnv в `pan_jm.c` (+64/+80/+96/+112 вместо
> v9: `resources` @+32, `shader` @+40, `tls` @+48, `fau` @+56 при размере
> 64 Б); после правки `0x58` на вершинном/тилерном исчез, остаётся
> `0x04 TERMINATED` на фрагментном задании (`09-GPU.md` §8.6).
> Детали, замеры и следующий шаг — `reports/2026-12-10-lead-T03-shaderenv-offsets.md`:
> текущая рабочая md5 `ab56350fb44037f339966782a203a446` (26 206 720 Б),
> P9 = 190/65536; дескрипторы fs/vs валидны, `LOCAL_STORAGE` с `tls_size=0`,
> `Draw` в хвосте фрагментного задания GPU не берёт, `MOGEN_NO_FRAGJOB=1`
> убирает fault и рендер; проверять `TILER_JOB.DRAW` и `FULLSCREEN_JOB.DCD`.
