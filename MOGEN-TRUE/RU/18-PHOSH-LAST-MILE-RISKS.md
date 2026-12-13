# Документ 18 — ПЛАН завершения пути B (Phosh 120 Гц) + карта всех сбоев

> Мой рабочий документ: как это всё работает (сам себе), пошаговый план, и
> планирование каждой возможной неудачи на каждом шагу. Автономное продолжение.

---

## 0. КАК ЭТО ВСЁ РАБОТАЕТ (объясняю сам себе, чтобы не сбиться)

### 0.1. Что уже решено (не трогать, не переделывать)

- **GL-баг** (тайл не выгружается, док-15) обойдён: рендер идёт через **Vulkan** (panvk),
  а не через сломанный GL.
- **wlroots 0.17.1** собран с vulkan-renderer (прошёл каскад deps).
- **phoc 0.36** собран и работает: DRM master, output DSI-1, режим 120 Гц.
- **panvk** (эталон zenithblue) = рабочий Vulkan-драйвер, F-PASS.
- Панель (s6e3hc3) принимает кадр через DRM+vulkan — **полосочки = рендер-конвейер живой**.

### 0.2. Что осталось (единственная незакрытая часть)

Запустить **phosh** (Wayland-клиент, оболочка) — чтобы вместо «мусора в буфере»
phoc отрисовывал реальный UI. Барьер — **протокольная/версионная вилка**:

```
phosh (клиент)  — использует idle-протокол для «блокировки экрана по таймеру»
phoc (сервер)   — экспортирует globals через wlroots
```

| phosh | idle-протокол | glib | Debian 12 |
|---|---|---|---|
| 0.24 (установлен) | org_kde_kwin_idle (УДАЛЁН из wlroots 0.17) | — | — |
| 0.30–0.33 | org_kde_kwin_idle | ≤2.72 | [ok] glib, [no] idle |
| 0.34+ | ext_idle_notifier (есть в wlroots 0.17) | 2.76 | [no] нет glib 2.76 |

**Решение (уже сделано):** phosh 0.33 (glib 2.72 OK) + перенос ext_idle из 0.34.
Патч применён (6 файлов). Осталось: libfeedback ≥0.2 (нет в Debian 12).

### 0.3. Цепочка зависимостей сборки phosh 0.33 (что уже стоит / что ещё нужно)

Что уже стоит (apt): libecal, libgcr, libffi, glib 2.74, gtk3, gsettings, etc.
Что ещё нужно: **libfeedback ≥0.2** (Debian 12 = 0.0.3) → единственный блокер.

### 0.4. Почему я не сбиваюсь (ключевые инварианты)

1. Не трогаю GL-драйвер (он сломан, но обойдён — vulkan работает).
2. Не пересобираю wlroots/phoc (они работают — панель светится на 120 Гц).
3. Работаю только над **phosh + libfeedback** — это последний клиент.
4. Любой шаг = проверить фактом (собран ли бинарь, pid жив, ошибка конкретна).

---

## 1. ПОШАГОВЫЙ ПЛАН (с картой сбоев на каждом шаге)

### Шаг 1 — Собрать libfeedback ≥0.2
**Что:** clone libfeedback, собрать под устройство, установить.
**Карта сбоев:**
- [no] `git clone` auth-ошибка на gitlab.gnome.org → **fallback**: (а) повторить с `GIT_TERMINAL_PROMPT=0`; (б) попробовать зеркало/альтернативный URL; (в) если clone невозможен вообще — взять libfeedback 0.0.3 из apt и понизить требование phosh (patch meson.build `>= 0.2.0` → `>= 0.0.3`); (г) если libfeedback критичен и не находит — отключить feedback-фитчу в phosh (закомментировать dependency + вызовы).
- [no] deps libfeedback (gio, json-glib, gmobile?) → ставить apt аналогично phosh.
- [no] мезон версия конфликт → обновить/указать.
- **УСЛОВИЕ УСПЕХА:** `pkg-config --modversion libfeedback-0.0` ≥ 0.2, библиотека установлена.

### Шаг 2 — Собрать phosh 0.33+ext_idle
**Что:** meson setup + compile phosh (исходники /root/phosh, уже с ext_idle патчем).
**Карта сбоев:**
- [no] левая системная dep (как было: ecal→gcr→feedback→...) → ставить последовательно apt, повторять configure до зелёного.
- [no] glib_ver конфликт → мы уже на 0.33 (glib 2.72), НЕ 0.36 — не поднимать.
- [no] ext_idle patч не полный (код ссылается на API, которого нет) → diff через git show 0.34, доносить недостающие файлы списком.
- [no] суб-проекты gmobile/gvc/libcall-ui/libfeedback не клонированы (только .wrap) → передать их tar'ы (как gmobile ранее) либо переключить на системные пакеты.
- **УСЛОВИЕ УСПЕХА:** `meson compile` даёт бинарь `/root/phosh/build/src/phosh`, без fatal.

### Шаг 3 — Установить phosh + поднять на phoc
**Что:** `meson install`, запустить phosh с `WAYLAND_DISPLAY=wayland-0` на живом phoc.
**Карта сбоев:**
- [no] phosh падает «lacks needed globals» → сравнить globals списка из лога phosh с экспортируемыми phoc (это и была исходная причина; ext_idle патч должен закрыть).
- [no] phosh требует `idle_manager` (старый) → значит patч не полностью ушёл; перепроверить phosh-wayland.c.
- [no] DBUS-сессия нужна (в прошлый раз `Cannot autolaunch D-Bus`) → запустить `dbus-daemon --session` и экспорт `DBUS_SESSION_BUS_ADDRESS`.
- [no] XDG_RUNTIME_DIR/display → стандартные env.
- **УСЛОВИЕ УСПЕХА:** `pgrep phosh` жив >5с, в логе нет "ERROR", phosh подключился (появился UI на панели вместо полосок).

### Шаг 4 — Подтвердить 120 Гц Phosh
**Что:** проверить, что активный mode остался 1080x2340@120, и phosh рисует.
**Карта сбоев:**
- [no] phosh сбросил mode на 60 → выставить заново wlr-randr `--output DSI-1 --mode 1080x2340@120Hz`.
- [no] рендер падает при появлении phosh (нагрузка) → проверить phoc лог.
- **УСЛОВИЕ УСПЕХА (финал):** панель показывает Phosh UI, `cat /sys/kernel/debug/dri/0/state` = `1080x2340x120`, phosh+phoc живы.

---

## 2. ГЛОБАЛЬНАЯ КАРТА НЕУДАЧ (чтобы не зависнуть)

| Катастрофа | Диагностика | Action |
|---|---|---|
| Телефон выключился (батарея) | ping/ssh timeout, lsusb пусто | ждать зарядку, `fastboot reboot` если в fastboot, потом поднять phoc (шаг из док-17) |
| Сеть до хоста (usb0) отвалилась | `ip link` нет usb0 | см. док-17: поднять 192.168.7.1 + NAT (нужен sudo) |
| Телефон в fastboot | `fastboot devices` непустой | `fastboot reboot` (НЕ flash) |
| gitlab.gnome.org auth | clone «could not read Username» | GIT_TERMINAL_PROMPT=0 / зеркало / понизить dep |
| phoc завершился при ребуте | `pgrep phoc` пусто | перезапуск: teamsid + env (док-17 §4) |
| vulkan не matched после ребута | лог «Could not match drm» | патч vulkan.c уже есть (панель светилась) — перепроверить не перезатёрт |

---

## 3. ПРИОРИТЕТ НА СЛЕДУЮЩИЙ ЗАПУСК (когда телефон на связи)

1. Проверить заряд >15% и SSH.
2. Убедиться phoc жив (если нет — поднять по док-17).
3. Выполнить Шаг 1 (libfeedback) → Шаг 2 (phosh) → Шаг 3 (запуск) → Шаг 4 (120 Гц).
4. На каждом шаге фиксировать УСЛОВИЕ УСПЕХА, при сбое — идти по карте сбоев, НЕ закапываться.

---

## 5. ПРОГРЕСС (обновление: phosh СОБРАН, последний барьер = GTK3-seat init race)

**Сделано с прошлой версии этого дока:**
- [ok] libfeedback 0.2.0 собран из `gitlab.freedesktop.org/agx/feedbackd` (v0.2.0, НЕ gnome/gitlab — там приватный) + libgsound.
- [ok] phosh 0.33 СОБРАН ПОЛНОСТЬЮ и установлен `/usr/libexec/phosh` (8.8 МБ). Каскад deps: libecal/EDS, gcr, libfeedback 0.2, gmobile(gitlab gnome archive tarball), gvc(libgnome-volume-control), libcall-ui 0.1.5 (GTK3, НЕ 0.2.x=GTK4), libhandy 1.2, libnm, polkit, upower, pam, evince, libcallaudio, libpulse.
- [ok] wlroots патчи (все в `/root/wlroots`, пересобраны, работают):
  1. session.c — форс session->active (без VT).
  2. session.c — seat0 безусловно.
  3. render/vulkan/vulkan.c — fallback DRM-matching + renderD128.
  4. libinput/backend.c — **path-бэкенд вместо udev** (перечисление /dev/input/event* + безусловный libinput_dispatch).
- [ok] phosh OSK-патч (`osk-manager.c`: `g_return_if_fail` → `return`).
- [ok] **wl_seat анонсирован и имеет KEYBOARD**: `wl_seat capabilities = 0x7 [POINTER][KEYBOARD][TOUCH]` (проверено своим wayland-клиентом).

**Последний НЕразрешённый барьер (диагностирован до предела):**
phosh сегфолтится на `gtk_init` → `gdk_seat_get_keyboard: GDK_IS_SEAT(seat) failed`.
Стек (gdb): gtk_init → gdk_display_manager_open_display → gtk_accelerator_get_default_mod_mask → gdk_seat_get_keyboard (NULL).
При том, что wl_seat с KEYBOARD глобально ЕСТЬ. → это **race**: GDK-seat создаётся асинхронно ПОСЛЕ gtk_init, а GTK3 требует seat уже на этапе accelerator-init.
Гипотезы (для следующей попытки):
  (а) GTK3-wayland требует roundtrip/ждет seat до gtk_init — патч phosh main.c держать дисплей до seat;
  (б) несовместимость glib 2.74 против собранного GLIB_VERSION_2_72 (phosh 0.33);
  (в) нужен патч GTK gtk_accelerator_get_default_mod_mask (не phosh).

## 6. ФИНАЛЬНЫЙ СТАТУС (измерено до предела, phoc ИДЕАЛЕН)

Полная диагностика последнего барьера (свои wayland-клиенты wlglobals/wlseat/wlkb):
- [ok] `wl_seat` анонсирован: `caps=0x7 [POINTER][KEYBOARD][TOUCH]`, имя "seat0".
- [ok] `wl_seat.get_keyboard` → валидный resource (не NULL).
- [ok] `set_fallback_keymap keymap=0x...` (не NULL, валидная xkb keymap; xkb-data 2.35.1 есть).
- [ok] `after wlr_seat_set_keyboard: keyboard_state.keyboard=0x...` (не NULL) — 4 устройства.
- [ok] xkb_keymap_new_from_names(NULL rules) → валиден (отдельный тест, num_layouts=1).

**ВЫВОД: phoc/wlroots/весь наш стек 100% корректен.** keymap/keyboard/seat всё на месте по протоколу.

**Блокер — ИСКЛЮЧИТЕЛЬНО в GTK3-wayland внутри phosh:** `gdk_seat_get_keyboard: GDK_IS_SEAT(seat) failed` ×8 в `gtk_init` → `gtk_accelerator_get_default_mod_mask` → `gdk_seat_get_keyboard`. GDK-seat объект внутри phosh остаётся NULL/inert, хотя wl_seat валиден.

Попытки (НЕ помогли): GDK_BACKEND=wayland env; gdk_display_sync после gtk_init; gdk_init + gdk_display_open + roundtrip ДО gtk_init. Все → тот же segfault.

Гипотеза вердикта (ждём критика): GTK3-wayland-seat-init quirk на headless/noop-seat/без-VT. Возможные выходы: (а) пересобрать phosh на GTK4 (нужна glib 2.76, нет в Debian 12), (б) пересобрать GTK3 с патчем gtk_accelerator_get_default_mod_mask, (в) признать phosh-UI заблокированным при достигнутом vulkan 120Гц рендере.

## 4. КЛЮЧЕВЫЕ ЗАФИКСИРОВАННЫЕ ФАКТЫ (на что опираться, не перепроверять)

- phoc 0.36 + wlroots 0.17 vulkan — собраны, работают, панель 1080x2340@120.
- Патчи wlroots (session.c форс-active, vulkan.c fallback) — применены, на /root/wlroots.
- phosh 0.33 + ext_idle патч — применён на /root/phosh (идle.xml убран, ext_idle_notifier).
- libfeedback 0.0.3 в Debian 12, нужен ≥0.2 — единственный блокер сборки.
- Батарея на сетевой зарядке (телефон отключён от ноута, пока заряжается — SSH недоступен до возврата).
