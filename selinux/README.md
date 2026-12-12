# selinux/ — reference-политика

> **Текущий образ этот каталог не использует.** MOG-1 грузит стоковое ядро
> и Debian напрямую; SELinux-политика относится к ветке recovery
> (локальная история, не публикуется), где наш скрипт работает внутри домена
> `u:r:recovery:s0`.

Каталог сохранён как reference: 34 разрешения, каждое выведено из реального
AVC-отказа, а не угадано.

## Состав

| Файл | Что |
|---|---|
| `sepolicy_final.cil` | исходная CIL-политика, 34 правила |
| `avc2cil.c` | конвертер AVC denials → CIL |

## Что приходилось разрешать

```
bind/listen/accept на tcp_socket          — без этого nc не поднимается
sys_chroot (capability 18)                 — без этого chroot в Debian невозможен
mknod (capability 27)                      — без этого не создать /dev/null в chroot
execute на unlabeled:file                  — без этого /bin/bash не стартует
netlink_route_socket bind                  — sshd не определит адреса
netlink_audit_socket nlmsg_relay           — sshd падает на аудите
proc:file read (ngroups_max)               — sshd читает лимиты групп
```

## PTY — отдельная история

`ioctl` требует **явного разрешения на конкретный код** через `allowxperm`.
Без этого `ioctl`-permission есть, а вызов отвергается:

```
avc: denied { ioctl } ioctlcmd=0x5441     → TIOCGPTPEER   ← ключевой
avc: denied { ioctl } ioctlcmd=0x40045431 → TIOCSPTLCK
avc: denied { ioctl } ioctlcmd=0x80045430 → TIOCGPTN
```

## Осторожно со счётчиком

«34» — это число **сформулированных** правил, а не строк в бинарнике.
Компилятор объединяет записи для одинаковой пары (источник, цель, класс):
например, все разрешения на `devpts` сводятся к одному `(allowx …)`.

## Инструменты

```bash
secilc sepolicy_final.cil -o sepolicy.bin
sesearch --allow sepolicy.bin
```

Полный разбор: локальная история (внутренние материалы, часть 4).
