# ПЛАН-16 — Детерминированный переход A(pandecode-дифф) → B(Phosh через panvk)

> Составлен 2026-12-12. Базируется на фактах док-15 + проверке окружения.
> Принцип: каждое условие ПРОВЕРЯЕМО и ИЗМЕРИМО (файл создан, размер>0, pid жив, вывод «F-PASS»).
> БЕЗ «я вижу/наверное/попробуем»: только IF условие → THEN действие.

## Проверенные факты окружения (неизменны на момент плана)

- pandecode-БИНАРЬ (trace-декодер) — **ОТСУТСТВУЕТ** в обоих mesa-деревьях.
  Есть только: `pan_trace.c` (генератор trace в драйвере) и `libpandecode-arch-*.a`
  (static lib в ref-build, часть драйвера, НЕ внешний инструмент). Standalone декодера нет.
- wlroots: исходников и .deb на хосте НЕТ. Debian 12 поставляет wlroots 0.15 = `libwlroots.so.10` БЕЗ vulkan-рендерера (причина, почему в обход GL нужна пересборка 0.17 = `.so.12`).
- Эталон panvk (рабочий): `<local>/ref-build/build-panvk/src/panfrost/vulkan/libvulkan_panfrost.so`.
- sysroot: `<local>/mesa-bw/sysroot` (есть), cross-файл `aarch64-cross.txt`, clang aarch64.
- Телефон: на зарядке, сеть восстанавливается.

---

# ВЕТКА A — pandecode/trace-дифф (только при наличии pandecode или альтернативы)

## A0. ПРЕД-УСЛОВИЕ (решено ДО старта A, на хосте, БЕЗ телефона)

IF `libvulkan_panfrost.so` (эталон) существует (ПРОВЕРЕНО: да)
AND pandecode-бинарник НЕ найден (ПРОВЕРЕНО: да)
THEN: собрать pandecode ИЛИ найти альтернативу. Действие A0.1–A0.3 строго по порядку.

### A0.1. Попытка найти pandecode в mesa (дешёво, 5 мин)
Команда поиска (выполнить, результат = ИЗМЕРИМ: путь к бинарю ИЛИ «нет»):
```
find ~/ -maxdepth 8 -name 'pandecode' -type f 2>/dev/null
find ~/ -maxdepth 8 -name 'pan_pretty_print*' 2>/dev/null
```
IF найден бинарь `pandecode` → THEN перейти к A1.
IF НЕ найден → THEN A0.2.

### A0.2. Собрать pandecode из ref-build mesa (30–60 мин, только хост, не телефон)
Известно: pandecode.c ИСХОДНИКА нет в деревьях (проверено). Значит собрать standalone нельзя без
докачки. Поэтому ДОСТУПНАЯ альтернатива — декодер genxml (`libpandecode-arch-v9.a`) УЖЕ собран
в ref-build. Использовать его НЕ как бинарь, а через `decode_common`/`pandecode_log` внутри драйвера:
действие = НЕ собирать отдельно, а включить `PAN_MESA_DEBUG=trace` и декодировать ЧЕРЕЗ
`pandecode_abort_on_fault`/`pandecode_dump_mappings` (уже есть в panvk gpu_queue.c:230-234).

IF «собрать pandecode» невозможно за 60 мин (нет исходника, нет сети) → THEN ПЕРЕХОД B (см. условие отказа A внизу).

### A0.3. Альтернатива без pandecode: gfxrecon (только если сеть есть и есть бинарник)
IF `gfxrecon-replay`/`gfxrecon-capture` НЕТ и сети НЕТ → THEN ПЕРЕХОД B.
IF gfxrecon доступен → THEN снять capture panvk (рабочий) и наш GL, `gfxrecon-info` diff.
(Низкий приоритет; не блокирует B.)

## A1. Снять trace (только если A0 дал декодер)

### A1.1. Наш GL (tri1):
```
PAN_MESA_DEBUG=trace PAN_MESA_TRACE_FILE=/tmp/gl_tri.trace ./tri1
```
УСЛОВИЕ УСПЕХА A1.1: файл `/tmp/gl_tri.trace` создан И `stat -c%s` > 0.

### A1.2. Эталон panvk (Vulkan triangle-клиент):
```
VK_ICD_FILENAMES=<local>/ref-build/build-panvk/src/panfrost/vulkan/../... .
PANVK_DEBUG=trace ./<vulkan-triangle-клиент>
```
УСЛОВИЕ УСПЕХА A1.2: trace-файл создан И >0, И вывод содержит «F-PASS» (эталон рисует красный).

## A2. Декодировать ОБА одним инструментом

Команда (путь pandecode = результат A0):
```
pandecode /tmp/gl_tri.trace  > /tmp/gl_dec.txt
pandecode /tmp/vk_tri.trace  > /tmp/vk_dec.txt
```
УСЛОВИЕ УСПЕХА A2: оба `/tmp/*_dec.txt` созданы И >0 строк.

## A3. Инструментальный diff (НЕ руками)
```
diff -u /tmp/gl_dec.txt /tmp/vk_dec.txt | head -200
```
Фокус-поля (сверять именно эти, по док-15 §4):
- staging-регистры BLEND (sr_count/sr_wcount),
- blend-descriptor источник (первый 64-бит src),
- sample coverage (второй src),
- regfmt/vecsize финального tile-store (`0xf0` vs `0x84` в младшем байте).

УСЛОВИЕ УСПЕХА A3: `diff` выдал РОВНО ОДНО смысловое отличие в tile-store/DCD (не шум адресов).

## A4. УСЛОВИЕ ПОЛНОГО УСПЕХА ВЕТКИ A
IF найдено единственное отличие в tile-store/DCD, описывающее «BLEND не пишет тайл» → THEN
фикс этого поля, пересборка, прогон tri1, критерий: `red≈2048` (не 5). Готово.

## A5. УСЛОВИЕ ОТКАЗА ВЕТКИ A → ПЕРЕХОД B
Переход выполняется ПРИ НАСТУПЛЕНИИ ЛЮБОГО:
1. pandecode/gfxrecon не собран и не найден за 60 мин (A0.2), ИЛИ
2. нет сети для докачки pandecode исходника/инструмента, ИЛИ
3. `diff` НЕ дал смыслового отличия (только шум адресов/regalloc), ИЛИ
4. прошло 90 минут с начала A без снятых trace-файлов (условие A1.1/A1.2 не выполнено).
THEN: БЕЗУСЛОВНО переключиться на ВЕТКУ B. НЕ возвращаться к ручным кандидатам.

---

# ВЕТКА B — Phosh через panvk/wlroots-vk (обход GL-бага)

## B1. Пересборка wlroots с vulkan-рендерером

### B1.0. ПРЕД-УСЛОВИЕ (жёсткое)
IF сети НЕТ (нельзя скачать wlroots исходники + зависимости) → THEN B-ветка НЕВОЗМОЖНА.
Зафиксировать этот факт и ОСТАНОВИТЬСЯ (доложить: «B требует сеть, сеть отсутствует»).
IF сеть есть → THEN B1.1.

### B1.1. Получить исходники wlroots:
Версия = совместимая с установленной `libwlroots.so.12` (phoc собран против .so.12 → НУЖНА wlroots 0.17.x,
та, что даёт soname .so.12). Проверка версии БЕЗ угадывания:
```
# на хосте: чем собран phoc (NEEDED):
objdump -p <local>/MOGEN-OS/display/phosh 2>/dev/null | grep -i wlroots
file /путь/к/libwlroots.so.12 2>/dev/null
strings /путь/к/libwlroots.so.12 | grep -iE 'wlroots [0-9]|WLR_VERSION' | head
```
УСЛОВИЕ УСПЕХА B1.1: определена ТОЧНАЯ версия wlroots (напр. 0.17.1), исходник скачан (tar.gz), распакован.

### B1.2. Собрать wlroots под sysroot с vulkan:
```
cd wlroots-<ver>
meson setup build --cross-file <local>/mesa-bw/aarch64-cross.txt \
  -Drenderers=gles2,vulkan -Dxwayland=disabled -Dexamples=false \
  --prefix=/usr --sysconfdir=/etc
meson compile -C build
```
УСЛОВИЕ УСПЕХА B1.2: `build/libwlroots.so.<сонame>` создан И `meson configure build | grep renderers` = gles2,vulkan.

### B1.3. Проверить наличие vulkan в собранном wlroots (ИЗМЕРИМО):
```
strings build/libwlroots.so.12 | grep -i 'vulkan\|wlr_renderer.*vulkan' | head
```
УСЛОВИЕ УСПЕХА B1.3: вывод содержит `wlr_vulkan` / vulkan-renderer символы.
IF символов vulkan НЕТ → THEN сборка не удалась → доложить причину, НЕ продолжать.

## B2. Подключить panvk ICD + запустить phoc через vulkan

### B2.1. Разложить артефакты:
- `libwlroots.so.12` (новый, с vulkan) → поверх установленного.
- `libvulkan_panfrost.so` (эталон) → в ICD-каталог устройства.
- ICD JSON → указывает на libvulkan_panfrost.so.

### B2.2. env запуска phoc (КОНКРЕТНО):
```
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/panfrost_icd.json \
WLR_RENDERER=vulkan \
WLR_BACKEND=drm \
phoc -E
```
УСЛОВИЕ УСПЕХА B2.2: процесс `phoc` запущен (pid жив >5с), в логе нет `wlr_vulkan`-failed.

### B2.3. Критерий успеха B (ИЗМЕРИМО):
IF `phosh` рендерит и в логе wlroots есть строка «Using vulkan renderer» ИЛИ FPS≈120 →
THEN ВЕТКА B УСПЕШНА. Готово — GL-баг обойдён.

### B3. УСЛОВИЕ ОТКАЗА B → ФИНАЛЬНАЯ ОСТАНОВКА
IF B1.0 (нет сети) ИЛИ B1.2 (сборка fail) ИЛИ B2.3 (phosh не рендерит через vulkan) → THEN:
зафиксировать в док-16 причину отказа и ОСТАНОВИТЬСЯ. Диагностика GL-бага = ОТЛОЖЕНА
(полный контекст в док-15 §1–§8 + этот план A для будущего прогона с pandecode).

---

# ИТОГОВАЯ СХЕМА ПЕРЕХОДОВ (одна строка)

A0 (декодер?) → [нет за 60мин] → B1 → [нет сети/сборка fail] → СТОП.
A0 → [есть] → A1 → A2 → A3 → [diff дал отличие] → фикс → «red≈2048» = ГОТОВО.
A0..A3 → [diff не дал / >90мин] → B1 → B2 → [phosh vulkan 120Гц] = ГОТОВО (обход).
Любая ветка при отказе достигает ЯВНОЙ конечной точки (фикс / обход / СТОП с задокументированной причиной).

---

# Приложение: КОНКРЕТНЫЕ ЗАФИКСИРОВАННЫЕ ЗНАЧЕНИЯ (исполнителю не принимать решений)

## Известно уже (снято ранее, НЕ переснимать):
- soname установленной wlroots = **`libwlroots.so.12`** → совместимая версия **wlroots 0.17.x** (та, что даёт soname .so.12).
- phoc собран против `.so.12` (NEEDED libwlroots.so.12) → версия исходника для пересборки = **0.17.x строго** (НЕ 0.18+, иначе soname сменится на .so.13 и phos не стартует).
- ICD json эталона (на устройстве) = **`/etc/vulkan/icd.d/panfrost_icd.aarch64.json`** (library_path = `/usr/local/lib/libvulkan_panfrost.so`).
- Эталон panvk .so = **`/usr/local/lib/libvulkan_panfrost.so`** (30 МБ, zenithblue, F-PASS).
- Vulkan-клиент offscreen (рабочий, F-PASS): **`/root/gl/vktri`** (скомпилирован из offscreen/triangle.c, принимает путь к ICD .so).
- GL-тест: **`/root/gl/tri_pat`** (+ `tri1`), env прогона:
  `LD_LIBRARY_PATH=/root/gl MOGEN_KBASE_NODE=0 MESA_LOADER_DRIVER_OVERRIDE=panfrost`.

## Что снять ТОЛЬКО при восстановлении SSH (один раз, зафиксировать сюда):
- `objdump -p /usr/bin/phoc | grep NEEDED | grep wlroots` → точное soname (ожидается `.so.12`).
- `strings /usr/lib/aarch64-linux-gnu/libwlroots.so.12 | grep -i 'wlroots [0-9]\.[0-9]'` → точная minor-версия (0.17.x).
- Наличие/имя RNDIS интерфейса хоста для сети: `ip link | grep -iE 'usb|enx'` → usb0/iphone… (для NAT).

## Фиксированные имена артефактов ветки A (НЕ менять):
- trace GL: `/tmp/gl_tri.trace`
- trace panvk: `/tmp/vk_tri.trace`
- декоды: `/tmp/gl_dec.txt`, `/tmp/vk_dec.txt`
- команда panvk trace: `VK_ICD_FILENAMES=/etc/vulkan/icd.d/panfrost_icd.aarch64.json /root/gl/vktri /usr/local/lib/libvulkan_panfrost.so` → ожидается вывод `F-PASS`.

## Критерии успеха (числовые, не «на глаз»):
- A1.1/1.2: trace-файл создан И `stat -c%s` > 0.
- A3: `diff` содержит РОВНО 1 смысловой блок (tile-store/DCD), не шум адресов (адресные отличия `0x…` = шум, игнорировать).
- A4: `red` в выводе tri1 ≥ 2000 (не 5).
- B2.3: строка «Using vulkan renderer» в логе wlroots ИЛИ phosh pid жив >30с при `WLR_RENDERER=vulkan`.

