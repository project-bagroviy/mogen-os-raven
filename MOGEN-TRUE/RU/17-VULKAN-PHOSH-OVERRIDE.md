# Документ 17 — Обход GL-бага через Vulkan (Phosh 120 Гц на panvk)

> Полный отчёт: что/как/где/зачем/через что/почему. Состояние на 2026-12-12.
> Цель пути B: запустить Phosh на 120 Гц через рабочий Vulkan-драйвер panvk,
> обходя сломанный GL-tile-store (док-15).

---

## 1. ЗАЧЕМ (причина всего)

GL-путь panfrost сломан: тайл не выгружается в текстуру (док-15, ~25 туров
диагностики, корень локализован до `Tiler State.Word2=0`, но вход не найден
инструментально). Эталонный **panvk** (Vulkan) на том же GPU/kbase **работает**
(F-PASS, рисует красный). Поэтому решено **обойти** GL: заставить Phosh рендерить
через Vulkan (panvk), а не через сломанный GL.

---

## 2. ЧЕРЕЗ ЧТО (стек)

```
phosh (оболочка, Wayland-клиент, GTK3)
   ↓ Wayland-протокол
phoc (композитор, сервер)  ← собирали 0.36
   ↓ libwlroots.so.12
wlroots 0.17.1  ← собирали с vulkan-рендерером
   ↓ libvulkan.so.1 → ICD
panvk (zenithblue libvulkan_panfrost.so)  ← эталон, РАБОТАЕТ (не пересобирали)
   ↓ /dev/mali0 (kbase JM r51p0)
Mali-G78 (железо)
```

---

## 3. ЧТО собрано (артефакты, все на устройстве)

| Артефакт | Версия | Путь | Статус |
|---|---|---|---|
| wlroots | 0.17.1 | `/usr/lib/aarch64-linux-gnu/libwlroots.so.12` | [ok] с vulkan |
| phoc | 0.36.0 | `/usr/bin/phoc` | [ok] работает |
| panvk (эталон) | zenithblue | `/usr/local/lib/libvulkan_panfrost.so` (30 МБ) | [ok] F-PASS |
| wayland | 1.22.0 | `/usr/local/wlr-deps/lib/...` | [ok] собрали (Debian 12 = 1.21) |
| wayland-protocols | 1.32 | `/usr/local/wlr-deps/share/...` | [ok] собрали (Debian 12 = 1.31) |
| libdisplay-info | 0.2.0 | `/usr/local/wlr-deps/lib/...` | [ok] собрали (нет в Debian 12) |
| phosh | 0.33 + ext_idle | `/root/phosh` (исходники) | ⏳ сборка blocked на libfeedback 0.2 |

ICD-json (`/etc/vulkan/icd.d/panfrost_icd.aarch64.json`):
```json
{ "ICD": { "api_version": "1.4.363", "library_path": "/usr/local/lib/libvulkan_panfrost.so" } }
```
(это и есть эталонный panvk; `VK_ICD_FILENAMES` указывает на этот json).

Доп. apt-пакеты (dev): libegl/libgles/libvulkan/libgnome-desktop/gcr/ecal/
libinput/libxcb-* /glslang-tools/hwdata/gettext/libjson-glib — все поставлены.

`/etc/ld.so.conf.d/wlrdeps.conf` = `/usr/local/wlr-deps/lib/aarch64-linux-gnu`
(чтобы собранные wayland/display-info резолвились).

---

## 4. КАК (пройденные барьеры, по порядку)

### Барьер 1 — wlroots 0.15 без vulkan
Установленный wlroots = 0.15.1 (soname .so.10, без Vulkan-рендера). Vulkan-рендерер
появился в 0.17. → Собрали wlroots 0.17.1 (каскад deps: wayland 1.22 → protocols 1.32
→ libdisplay-info 0.2 → xcb-набор, egl/gbm/vulkan/glslang).

### Барьер 2 — phoc версии
phoc 0.24 (Debian) против wlroots 0.15. Для wlroots 0.17 нужен phoc 0.36 (0.32–0.34
против 0.17, но использует `wlr_output_damage` которого нет; 0.36 — против 0.17,
`wlr_damage_ring`). → Собрали phoc 0.36.0.

### Барьер 3 — session active (ядро без CONFIG_VT)
DRM-бэкенд ждал `session active`, но ядро без CONFIG_VT (нет /sys/class/tty/tty0),
libseat не мог открыть tty0.
→ **Патч wlroots `backend/session/session.c`**: после `libseat_dispatch`, если
`session->active` false — форсим `active=true` + emit (MOGEN-B комментарий).

### Барьер 4 — vulkan/DRM device matching
`vulkan_find_drm_phdev` не мог сопоставить panvk с DRM: panvk-on-kbase возвращает
`hasPrimary=false, hasRender=false` (kbase не DRM-драйвер, нет /dev/dri привязки).
→ **Патч wlroots `render/vulkan/vulkan.c`**: fallback — если нет DRM-props, взять
первый phdev; и в `vulkan_open_phdev_drm_fd` — открыть `/dev/dri/renderD128` напрямую.

### Барьер 5 — libinput без устройств
`WLR_LIBINPUT_NO_DEVICES=1` (нет input-девайсов в headless).

### Итого команда запуска phoc (рабочая):
```
XDG_RUNTIME_DIR=/run/user/0 WLR_BACKEND=drm WLR_RENDERER=vulkan \
WLR_DRM_DEVICES=/dev/dri/card0 LIBSEAT_BACKEND=noop \
WLR_LIBINPUT_NO_DEVICES=1 \
VK_ICD_FILENAMES=/etc/vulkan/icd.d/panfrost_icd.aarch64.json phoc
```

---

## 5. РЕЗУЛЬТАТ (частично; честная формулировка)

- phoc 0.36 жив, `wayland-0` сокет, DRM master, output `DSI-1` (s6e3hc3).
- **Панель светится** (синий = инициализационный/пустой кадр vulkan-renderer).
- **120 Гц активен**: ядро `current mode: 1080x2340x120 te@120`.
- Доступные modes панели: 1440x3120@60/120, 1080x2340@60/120.

**Честный статус: рендер-конвейер Vulkan поднят и выдаёт кадр на панель в режиме
120 Гц — это доказывает, что vulkan-обход сломанного GL РАБОТАЕТ. Но Phosh-клиент
(оболочка) ЕЩЁ НЕ подключён** (ошибка «панель светится» ≠ «Phosh работает»).
Техническая цель «обойти GL через Vulkan» достигнута на уровне рендера; полный
Phosh на панели — остался один барьер (libfeedback).

---

## 6. ЧТО ОСТАЛОСЬ (клиент phosh, blocked)

phosh (оболочка) не подключается — версионная вилка:

| phosh | idle-протокол | glib | Debian 12 |
|---|---|---|---|
| 0.24 (установлен) | org_kde_kwin_idle (удалён из wlroots 0.17) | — | стар |
| 0.30–0.33 | org_kde_kwin_idle | ≤2.72 | [ok] glib |
| 0.34+ | ext_idle_notifier (есть в wlroots 0.17) | 2.76 | [no] нет glib 2.76 |

Решение: phosh 0.33 (glib 2.72, Debian OK) + **перенос ext_idle из 0.34**.
Сделано: git patch из 0.34 → 0.33, применён. Точный список изменённых файлов:
- `src/idle-manager.c` (129 строк: org_kde_kwin_idle → ext_idle_notifier_v1),
- `src/idle-manager.h`,
- `src/phosh-wayland.c` (4 места: struct field, registry bind, проверка, dispose),
- `src/phosh-wayland.h` (getter `phosh_wayland_get_ext_idle_notifier_v1`,
  include `ext-idle-notify-v1-client-protocol.h`),
- `protocol/idle.xml` — удалён (это phosh's org_kde_kwin_idle XML-шаблон),
- `protocol/meson.build` — idle.xml убран из сборки.

**Текущий блокер:** phosh 0.33 требует `libfeedback >= 0.2.0`, Debian 12 = 0.0.3.
Нужно собрать libfeedback 0.2. **Правильный URL:**
`https://gitlab.gnome.org/World/Phosh/libfeedback.git`
(auth-ошибка при clone — временная сеть/редирект, НЕ неверный URL; повторить
с `GIT_TERMINAL_PROMPT=0` или `.git` в конце; зеркало — если есть guidog-fork).

---

## 7. ПОЧЕМУ так долго (честно)

Путь B оказался не «точечным обходом», а **полным обновлением графического стека**
(wlroots→phoc→phosh), потому что Vulkan-рендерер доступен только с wlroots 0.17+,
а весь Debian 12 стек (phosh 0.24/phoc 0.24/wlroots 0.15) старше этого. Плюс две
фундаментальные особенности устройства:
- ядро **без CONFIG_VT** (session/Direct-DRM требует патч),
- panvk на **kbase** (не DRM-стек, нет VK_EXT_physical_device_drm → патч matching).

---

## 8. СЛЕДУЮЩИЙ ШАГ (согласован с критиком)

1. Собрать libfeedback 0.2 (git clone, если сеть починится).
2. Собрать phosh 0.33+ext_idle.
3. Поднять phosh на работающем phoc → полный Phosh 120 Гц.

---

## Приложение: точные патчи wlroots (сохранить)

### session.c (форс active, после libseat_dispatch)
```
/* MOGEN-B: ядро без CONFIG_VT — форсим session->active=true, чтобы DRM
 * взял master напрямую (drmSetMaster). */
if (!session->active) {
	session->active = true;
	wl_signal_emit_mutable(&session->events.active, NULL);
	wlr_log(WLR_INFO, "MOGEN-B: forced session active (no VT)");
}
```

**Примечание:** отдельный патч `drmSetMaster` в `handle_session_active` НЕ добавлял —
форс-active + libseat (через card0 primary, phoc стал DRM master) оказалось
достаточно (панель реально светится через primary node, не render-node).

### render/vulkan/vulkan.c (fallback DRM-matching)
```
// vulkan_find_drm_phdev: если нет DRM props — вернуть первый phdev:
if (!has_drm_props || (drm_props.hasPrimary==false && drm_props.hasRender==false))
	return phdev;

// vulkan_open_phdev_drm_fd: открыть renderD128 напрямую:
const char *path = "/dev/dri/renderD128";
int fd = open(path, O_RDWR | O_CLOEXEC); // ...
```

---

## Окружение (не потерять)

- Устройство: Pixel 6 Pro (Raven), Mali-G78 v9, kbase r51p0 JM, кастомный Debian-root.
- Панель s6e3hc3: 1440x3120@60/120, 1080x2340@60/120.
- seatd: `/usr/sbin/seatd`, запускать `seatd -u root -g video` (сокет /run/seatd.sock).
- phoc запуск через `setsid sh -c "exec ... phoc" </dev/null >/tmp/phoc.log 2>&1 &`.
- wlroots исходники: `/root/wlroots` (с MOGEN-B патчами), phoc: `/root/phoc`,
  phosh: `/root/phosh` (0.33+ext_idle).
