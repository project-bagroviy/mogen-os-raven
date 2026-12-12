# init/ — MOG-1

`mog1.c` — исходник MOG-1, нашего `init` на C. Исполняется ядром первым
как **PID 1**. Статический aarch64, без внешних зависимостей.

## Чем это отличается от старого `init.c`

В `legacy/init.c` лежит **другая программа** — тоже `init`, тоже на C, но
написанный в другой парадигме:

| | `legacy/init.c` (~1964 строки) | `mog1.c` (текущий) |
|---|---|---|
| Задача | overlay-корень: tmpfs сверху, образ снизу; раздача ресурсов | прямой контроль: модули → watchdog → Debian на `sda27` |
| Корень | overlay (Memory Overlay Governor) | `switch_root` + `chroot` в Debian |
| Модули | `/lib/modules/modules.load` | 204 модуля с CRC из стоковых `.ko` |
| Watchdog | кормление (`/dev/watchdog`) | маскировка через SMC `0x82000504` (не кормление!) |
| Сеть | `acm.usb0` + `ecm.usb0` | `ecm.usb0` → `usb0` 192.168.7.2 |
| Экран | нет | запуск `term_final` / `mogen-display` |
| Fallback | shell на `/dev/ttyGS0` | — |

Название «Memory Overlay Governor» описывает **роль** в исходной задумке, а не
текущую реализацию: сейчас это init, который доводит систему до Debian.

## Сборка

```bash
make init
```

`init/mog1` — статический бинарь aarch64. В образ попадает как `/init`.

## Архитектура (текущая)

```
1.  mknod /dev/{null,zero,random,kmsg,console,tty}
2.  mount /proc, /sys
3.  finit_module(/wdt_disable.ko)      → SMC 0x82000504 ×4, watchdog замаскирован
4.  finit_module(204 модуля)           → UFS поднимается
5.  mount sda3 (misc)                  → лог-канал
6.  mount sda27 (Debian)               → /newroot
7.  switch_root: chdir, MS_MOVE, chroot
8.  mount proc/sys/run/devpts/shm/cgroup2 заново + devtmpfs на /dev
9.  fork → execve(/usr/sbin/sshd -D -e)
10. loop: кормить watchdog, wait
```

Каждый шаг имеет таймаут. Это не украшение: потомок, зависший в
uninterruptible I/O на UFS, игнорирует `SIGKILL`, и блокирующий `wait4()`
подвесил бы PID 1 навсегда.

## Легаси

`legacy/` — архив, не для сборки:

- `mog1_v58.c` … `mog1_v62.c` — предыдущие итерации MOG-1
- `init.c` — старый overlay-init на 1964 строки

Точная версия в образе: `mog1.c` = метка `v42`, бинарь 663 712 байт,
md5 `fa3a742fc22bae87a4652cc87c307872` (воспроизводится бит-в-бит на
GCC 14.2.0-19, `-Os -static -s`). Архивная `mog1_v76.c` — в `legacy/`.

> **Про нумерацию версий.** Канон — метка `v42`: это фактически развёрнутая
> (деплоенная на устройство) версия `.c`-кода. `v58`…`v76` — параллельные
> итерации/ветки, которые **не деплоились** (номера растут, но они нелинейны
> относительно деплоя). Поэтому «более старая» `v42` — канон, а «более новые»
> `v58–v76` лежат в `legacy/` как недоведённые ветки.

## Документация

- `MOGEN-TRUE/RU/06-PID1-PATH.md` — путь к PID 1
- `MOGEN-TRUE/RU/07-BREAKTHROUGH.md` — девять барьеров
