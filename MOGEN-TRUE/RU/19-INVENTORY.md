# Документ 19 — Инвентарь (наведение порядка): все работающие артефакты пути B

> Единая карта: ЧТО собрано/патчится и ГДЕ лежит, на устройстве и на хосте.
> Назначение: чтобы ничего не потерять, каждый «обход» был задокументирован как
> ОСОЗНАННОЕ рабочее решение (а не «мусор»), и любой агент мог восстановить стек.

---

## 1. СОБРАННЫЕ БИНАРИ/БИБЛИОТЕКИ (на устройстве, установлены и работают)

| Артефакт | Версия | Путь | Роль |
|---|---|---|---|
| phoc | 0.36.0 | `/usr/bin/phoc` | композитор (сервер) |
| phosh | 0.33 (+ext_idle) | `/usr/libexec/phosh` | оболочка (клиент) |
| libwlroots | 0.17.1 | `/usr/lib/aarch64-linux-gnu/libwlroots.so.12` | бэкенд DRM+vulkan |
| libvulkan_panfrost | zenithblue | `/usr/local/lib/libvulkan_panfrost.so` (30 МБ) | Vulkan ICD (panvk) |
| libfeedback | 0.2.0 | `/usr/lib/aarch64-linux-gnu/libfeedback-0.0.so.0` | haptic/feedback |

Собранные deps (в `/usr/local/wlr-deps/`): wayland 1.22, wayland-protocols 1.32,
libdisplay-info 0.2.0, libwayland-* (client/server/cursor/egl).

## 2. ИСХОДНИКИ (на устройстве, /root/)

`wlroots` (с МОИМИ патчами), `phoc` (0.36, путь B), `phosh` (0.33+ext_idle),
`feedbackd` (=libfeedback 0.2.0), `wayland` (1.22), `wayland-protocols` (1.32),
`libdisplay-info` (0.2.0).

## 3. ИСХОДНИКИ + tarball'ы (на хосте, <local>/b-work/)

- Директории: wlroots, wlroots-018, wlroots-main, phoc, phosh, gmobile,
  libdisplay-info, libfeedback-src, wayland, wayland-protocols.
- Tarball'ы (готовые к передаче): gmobile.tar.gz, gvc.tar.gz,
  libcall-ui015.tar.gz (GTK3, ПРАВИЛЬНАЯ), libcall-ui.tar.gz (0.2.1 GTK4 — НЕ та),
  libfeedback-020.tar.gz, libhandy.tar.gz.

## 4. ПАТЧИ (на устройстве, /root/patch_*.py — ВСЕ применены и работают)

| Файл | Что делает | Статус |
|---|---|---|
| patch_vulkan.py | fallback DRM-matching в render/vulkan/vulkan.c | [ok] |
| patch_seat.py/.2 | seat0 форс в session.c | [ok] (итог: patch_seat2) |
| patch_input.py | прямой open /dev/input в session.c (wlr_session_open_file) | [ok] |
| patch_forcekb.py | WLR_FORCE_KEYBOARD в libinput/events.c | [ok] (дублёж с keymap) |
| patch_keymap.py | форс XKB-keymap в events.c | [ok] |
| patch_pathfb.py | path-fallback (ОТМЕНЁН — дал mismatching) | [!] заменён |
| patch_pathclean.py | path-бэкенд вместо udev в backend.c | [ok] |
| patch_dispatch.py | безусловный libinput_dispatch | [ok] |
| patch_osk.py | OSK g_return_if_fail→return в phosh osk-manager.c | [ok] |
| patch_gdk.py/.init/.fixdisplay | GDK_BACKEND wayland в phosh main.c | [ok] (итог: fixdisplay) |
| patch_kblog.py | диаг.лог seat_add_keyboard | [i] можно убрать |
| patch_km/.km2 | диаг.лог keymap | [i] можно убрать |
| patch_setkb.py | диаг.лог after set_keyboard | [i] можно убрать |

## 5. МОЙ УТИЛИТАРНЫЙ ИНСТРУМЕНТАРИЙ (на устройстве, /root/*)

| Файл | Назначение |
|---|---|
| virtkbd | uinput виртуальная клавиатура (keyboard для GDK) |
| wlglobals / wlseat / wlkb / wlkb2 | тест-клиенты wayland (диагностика seat/keymap) |
| xkbtest | проверка xkb_keymap_new_from_names |

## 6. КОНФИГИ

- `/etc/vulkan/icd.d/panfrost_icd.aarch64.json` → `library_path: /usr/local/lib/libvulkan_panfrost.so`
- `/etc/ld.so.conf.d/wlrdeps.conf` → `/usr/local/wlr-deps/lib/aarch64-linux-gnu` + `/lib`
- seatd: `/usr/sbin/seatd`, запуск `seatd -u root -g video`.

## 7. РАБОЧИЙ ЗАПУСК (формула: phoc на 120 Гц + phosh как живой процесс; полный UI — см. §8)

```bash
# 1. phoc (композитор):
XDG_RUNTIME_DIR=/run/user/0 WLR_BACKEND=drm WLR_RENDERER=vulkan \
WLR_DRM_DEVICES=/dev/dri/card0 LIBSEAT_BACKEND=noop \
VK_ICD_FILENAMES=/etc/vulkan/icd.d/panfrost_icd.aarch64.json phoc

# 2. phosh (оболочка, -U обходит локскрин):
GDK_BACKEND=wayland WAYLAND_DISPLAY=wayland-0 XDG_RUNTIME_DIR=/run/user/0 \
XDG_SESSION_TYPE=wayland DISPLAY=:0 \
DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/0/bus phosh -U

# 3. 120 Гц:
wlr-randr --output DSI-1 --mode 1080x2340@120Hz
```

## 8. ИТОГ СТАТУСА (что реально достигнуто)

- [ok] GL-баг обойдён → рендер через Vulkan (panvk), 120 Гц (подтверждено ядром).
- [ok] phoc (композитор) полностью работает: DRM master, seat/keyboard/keymap валидны.
- [!] phosh (клиент) СОБРАН, запускается (`-U`) и НЕ сегфолтится, тач-ввод доходит
  (курсор виден) — НО полноценный UI НЕ рисуется: верхняя панель (keyboard-label)
  и экран блокировки падают на `gdk_seat_get_keyboard: GDK_IS_SEAT(seat) failed`.
  Причина — предел GDK3-wayland без logind-сессии (см. 18-plan-*.md §6). Это
  НЕ баг нашего phoc/phosh — wire-протокол корректный (проверено тест-клиентом).
- [i] Диагностические `g_warning("MOGEN-B:...")` можно вычистить (косметика).

## 9. ВОССТАНОВЛЕННЫЙ ИСХОДНИК ТЕРМИНАЛА (закрытие дыры «потеря term_v8.c»)

- `rootfs-overlay/usr/local/bin/term_final` (BuildID `27ecf869…`) = binарь term_v8/term_v7 (баннер `=== term_v7 pid=… ===`).
- `rootfs-overlay/usr/local/bin/term_v8_recovered.c` (702 строки, ~80% логики) — реконструкция по objdump.
- Карта реверса и что НЕ восстановлено (шрифт, палитра, mode-select) — `08-CONSOLE.md`.
- Сборка требует `libdrm-dev`.
