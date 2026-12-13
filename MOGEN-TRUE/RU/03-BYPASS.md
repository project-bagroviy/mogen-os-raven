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

---

> ### АКТУАЛЬНЫЙ СТАТУС: ЦЕЛЬ ДОСТИГНУТА (27 ноября 2026, 16:53)
>
> Этот документ описывает **историю**. Текущее состояние:
>
> | Достижение | Статус |
> |---|---|
> | **MOG-1 = PID 1** | **работает, Android отсутствует** |
> | **Debian 12 = настоящий корень** | `PID1=init`, около 305 процессов, 109 ГБ |
> | **SSH root** | `ssh root@192.168.7.2` |
> | **APC Watchdog** | **побеждён через SMC `0x82000504` (EL3)** |
> | **FMP panic** | побеждён (4 патча `cbnz→NOP`) |
> | Модули | грузятся (CRC из `__versions` стоковых .ko) |
> | USB-гаджет | `18d1:4ee7` → `MOG-1 Debian` |
> | Загрузчик разблокирован | `verifiedbootstate=orange` |
>
> Полный разбор девяти барьеров: **`07-BREAKTHROUGH.md`**

---

# Обход защиты: актуальный метод

Этот документ описывает, как на Google Pixel 6 Pro (`raven`) с разблокированным
загрузчиком получить выполнение своего кода в загрузочной цепочке **без приватного
ключа Google** и **без пересборки ядра**.

Документ заменяет `AVB-BYPASS-METHOD-RU.md` от 19 ноября 2026. Часть выводов
того документа была проверена и оказалась неверной — ниже указано, что именно
изменилось.

---

# Статус по отношению к предыдущей версии

| Утверждение от 19 ноября | Статус | Что на самом деле |
|---|---|---|
| `vendor_boot` защищён только хэшем, без RSA | **верно** | `Algorithm: NONE`, `Authentication Block: 0 bytes` |
| Factory `boot.img` не содержит ramdisk | **верно** | `ramdisk: 0 байт`, весь initramfs в `vendor_boot` |
| `vendor_boot` состоит из двух фрагментов | **верно** | `0x1 (platform)` + `0x3 (dlkm)` |
| `--vendor_ramdisk_fragment` идёт последним в группе | **верно** | иначе `mkbootimg` создаёт пустой файл |
| `add_hash_footer` без `--key` для `vendor_boot` | **верно** | достаточно `sha256(salt ‖ data)` |
| `vbmeta` собирается из одного дескриптора `vendor_boot` | **неверно** | нужна **полная цепочка** из стокового `vbmeta`, иначе `boot` помечается битым |
| `--disable-verification` снимает проверку `boot` | **неверно** | проверка остаётся; меняется только поле `verifyerrorpart`, по которому загрузчик **сообщает** об ошибке |
| Сервис в `init.recovery.rc` запускается через `on init` | **неверно** | recovery-init не регистрирует `service`-блоки из этого файла вообще |
| `avbtool` 1.3.0 | устарело | используется 1.4.0 |
| SELinux не упоминается | **пропущено** | без патча политики консоль физически невозможна |

Три ошибки из этого списка стоили нескольких часов прошивок вслепую —
каждая проверялась провалом загрузки, а не чтением документации.

---

# Часть 1. Три уровня AVB

Android Verified Boot проверяет три вещи последовательно.

## Уровень 1: `vbmeta`

Главный манифест раздела `vbmeta`. Содержит дескрипторы и подписан **RSA4096
ключом Google**:

```
Algorithm:   SHA256_RSA4096
Public key:  5f9cdcb2a3e84c93eb031529eb7b3a05b1887861
```

Подделать нельзя — приватного ключа нет.

## Уровень 2: Chain Partition для `boot`

Внутри `vbmeta` лежит *Chain Partition descriptor*:

```
Chain Partition descriptor:
  Partition Name:          boot
  Rollback Index Location: 2
  Public key (sha1):       5f9cdcb2a3e84c93eb031529eb7b3a05b1887861
```

Это означает: «раздел `boot` проверяй по его **собственному** встроенному vbmeta,
вот этим ключом». Загрузчик идёт в `boot.img`, читает футер `AVBf` в последних
64 байтах, берёт оттуда vbmeta и проверяет подпись ключом Google.

## Уровень 3: Hash descriptor для `vendor_boot`

Для остальных разделов — только хэш:

```
Hash descriptor:
  Partition Name:        vendor_boot
  Hash Algorithm:        sha256
  Salt:                  6cbae9cb3fd8cb5ad101705697130d43a29a41557a1237251c54b2ef0438e5ba
  Digest:                f79ef2d549126fc1d25ebc7916ef5813f6b9e2ea06ef2d35f10ee4981006ea6a
```

## Почему `orange` — не отказ

Загрузчик разблокирован, `verifiedbootstate: orange`. В этом состоянии при
невалидной подписи `vbmeta` он **не отказывается грузиться**, а уходит
в fallback-recovery, записав в BCB:

```
ro.boot.bootreason:        [reboot,recovery]
ro.boot.verifiedbootstate: [orange]
ro.boot.verifiedbooterror: [ERROR_VERIFICATION]
ro.boot.verifyerrorpart:   [boot]
```

Этот механизм — то, что делает весь метод возможным.

---

# Часть 2. Что открыто и что закрыто

## `vendor_boot` — открыт

Проверка factory-образа:

```
$ avbtool info_image --image vendor_boot.img
Algorithm:            NONE
Authentication Block: 0 bytes
Auxiliary Block:      ...
Original image size:  32 968 704
```

**RSA нет.** Достаточно посчитать хэш и положить его в свой `vbmeta`.

## `boot` — закрыт

Проверено 19 ноября. Все попытки — в `boot_a`, каждая с немедленным откатом:

| Схема | Что делали | Результат |
|---|---|---|
| 1 | Свой ключ RSA4096, `add_hash_footer`, `Flags: 3` | fallback |
| 2 | Наш `vbmeta` с `Flags: 2`, **без** chain-дескрипторов | fallback |
| — | `fastboot boot` без записи в раздел | остался в fastboot |

Отдельно и важно: **`Flags: 3` для `boot` не помогает.** Флаги отключают
проверку цепочки через `vbmeta`, но не отменяют самопроверку хэша внутри
AVB-футера `boot`, на который указывает chain-descriptor с ключом Google.

**Вывод: загрузчик Pixel не принимает свой `boot` при любых флагах.**

Причина, вероятно, в том, что chain-descriptor указывает на ключ Google, и
загрузчик проверяет подпись встроенного vbmeta **независимо** от флага
`VERIFICATION_DISABLED` основного `vbmeta`. `boot` остаётся стоковым.

Это не недоработка метода. Это жёсткая граница.

## Итоговая конфигурация

```
boot_a        = стоковый, с подписью Google     ← не трогаем
vendor_boot_a = наш                             ← свой код
vbmeta_a      = наш, полная цепочка, Flags: 2
slot          = a
```

---

# Часть 3. Полная процедура

## Шаг 0. Бэкапы

Обязательно до всего остального. Без них любая ошибка означает потерянное
устройство.

```bash
mkdir -p backup
for p in boot_a vendor_boot_a dtbo_a vbmeta_a vbmeta_system_a vbmeta_vendor_a; do
    fastboot fetch "${p}" "backup/${p}.img"
done
md5sum backup/*.img
```

Ожидаемые значения для этого устройства (Android 16 `BP3A.250905.014`):

```
785e52a6535416ba93e3ca2aaf472a58  boot_a.img
a17cbe84aca2b419ca977497fd40b305  vendor_boot_a.img
2874a82a5c93dc8ad5bf5e6bd51266df  dtbo_a.img
7d39f9714cbba3207cd83148eb8b5972  vbmeta_a.img
```

Если `fastboot fetch` для `vbmeta_a` отвечает `Fetching restricted partition` —
раздел защищён от чтения. Тогда `vbmeta_a` нужно брать из factory-образа.

## Шаг 1. Инструменты

```bash
# avbtool (в Android build-tools)
avbtool version          # → avbtool 1.4.0

# mkbootimg и unpack_bootimg с поддержкой фрагментов
mkbootimg --help | grep vendor_ramdisk_fragment

# checkpolicy, secilc, setools — для патча SELinux
which checkpolicy secilc sesearch
```

## Шаг 2. Распаковать стоковый `vendor_boot`

```bash
unpack_bootimg --boot_img backup/vendor_boot_a.img --out fvb/
# fvb/dtb              535 818 байт
# fvb/bootconfig            77 байт
# fvb/vendor_ramdisk00  25 934 994 байт  (type 0x1, platform)
# fvb/vendor_ramdisk01   6 488 748 байт  (type 0x3, dlkm)
```

## Шаг 3. Распаковать platform-фрагмент

```bash
mkdir -p vr0 && cd vr0
lz4 -dc ../fvb/vendor_ramdisk00 | cpio -idm --quiet
find . | wc -l
# → 536   (535 объектов + сам каталог "."
#          ровно столько, сколько записей в cpio + 1)
```

**Критическая проверка.** `find .` в чистом стоке даёт **536** (535 объектов
плюс сам каталог `.`, то есть `cpio -it | wc -l` = 535). Если получилось
меньше — распаковка неполная, и образ не загрузится.

Типичная ошибка: `cpio -idm файл1 файл2` распаковывает **только указанные**
файлы, а не всё дерево. Симптом — образ уходит в fastboot без единой строки лога.

## Шаг 4. Внедрить свой код

Четыре независимых изменения. Порядок не важен, но нужны все четыре.

### 4.1 busybox

```bash
cp busybox system/bin/busybox
chmod 755 system/bin/busybox
```

Статически слинкованный `aarch64`. В Android-initramfs его нет.

### 4.2 Патч `sepolicy`

Без этого шага всё остальное бесполезно: домен `recovery` не имеет ни права
`bind()` на TCP, ни `sys_chroot`, ни `mknod`.

```bash
# декомпилировать бинарную политику в CIL
checkpolicy -b -M -C -o policy.cil sepolicy

# добавить свои правила (см. Часть 4)
cat >> policy.cil <<'EOF'
(allow recovery self (tcp_socket (ioctl create bind listen accept read write getattr setopt getopt shutdown name_bind connect lock map append)))
(allow recovery port_type (tcp_socket (name_bind)))
(allow recovery node_type (tcp_socket (node_bind)))
(allow recovery self (capability (sys_chroot sys_admin mknod dac_override dac_read_search chown setuid setgid fowner fsetid kill net_bind_service)))
(allow recovery unlabeled (file (execute execute_no_trans read open getattr map ioctl lock)))
(allow recovery unlabeled (dir (read getattr open search lock ioctl)))
(allow recovery unlabeled (lnk_file (read getattr open ioctl)))
(allow recovery unlabeled (chr_file (create read write open getattr setattr ioctl map)))
(allow recovery unlabeled (dir (create write add_name remove_name setattr mounton)))
(allow recovery unlabeled (file (create write setattr unlink link)))
(allow recovery tmpfs (dir (mounton read getattr search open)))
(allow recovery devpts (chr_file (ioctl read write open getattr setattr map lock)))
(allow recovery devpts (dir (search open read getattr create)))
(allow recovery devpts (file (create)))
(allowx recovery devpts (ioctl chr_file ((0x5441 0x40045431 0x80045430 0x5401 0x5402 0x5403 0x5404))))
(allow recovery proc (file (read open getattr)))
(allow recovery self (netlink_route_socket (create bind read write getattr getopt setopt connect)))
(allow recovery self (netlink_audit_socket (nlmsg_relay read write create bind getattr setopt)))
(allow recovery configfs (dir (search read open write add_name create)))
(allow recovery configfs (file (getattr create write open)))
(allow recovery configfs (lnk_file (getattr read create)))
(allow recovery sysfs_udc (file (read open)))
EOF

# скомпилировать обратно
secilc -m -M true -c 30 -o sepolicy_patched policy.cil
```

Проверка:

```bash
grep -c dontaudit policy.cil            # → 1868 (сохранились)
sesearch -A -s recovery -c tcp_socket sepolicy_patched
# → allow recovery recovery:tcp_socket { accept bind create ... listen ... }
```

### 4.3 Обёртка над `recovery`

**Это точка входа.** Не `init.rc`, не `init.recovery.rc` — сервисы оттуда
recovery-init не регистрирует. Сервис `recovery` объявлен без `disabled`
и запускается автоматически, поэтому обёртка над ним исполняется всегда.

```bash
# оригинал сохранить рядом
mv system/bin/recovery system/bin/recovery.real

# обёртка
cat > system/bin/recovery <<'EOF'
#!/system/bin/busybox sh
/system/bin/busybox nc -ll -p 2323 -e /system/bin/sh &
exec /system/bin/recovery.real "$@"
EOF
chmod 755 system/bin/recovery
```

Если нужен также SSH, `recovery.real` делается двухступенчатым:

```bash
mv system/bin/recovery system/bin/recovery.real_orig
cat > system/bin/recovery.real <<'EOF'
#!/system/bin/busybox sh
/system/bin/busybox nc -ll -p 2323 -e /system/bin/sh &
exec /system/bin/recovery.real_orig "$@"
EOF
chmod 755 system/bin/recovery.real
```

Внимание: `#!` указывает на `/system/bin/busybox sh`. Ссылка на `/system/bin/sh`
тоже работает (это toybox), но busybox предсказуемее.

### 4.4 Проверка перед упаковкой

```bash
ls -l system/bin/recovery system/bin/recovery.real system/bin/busybox
head -1 system/bin/recovery             # → #!/system/bin/busybox sh
cmp sepolicy policy_orig                 # → отличаются (это ожидаемо)
find . | wc -l                          # → 536 + число добавленных файлов
```

## Шаг 5. Запаковать

```bash
find . -print0 | cpio --null -o --format=newc --owner root:root 2>/dev/null \
  | lz4 -l -q > ../vr0_new.lz4
```

`lz4 -l` — legacy frame. Сток использует именно его. Обычный `lz4` (без `-l`)
даёт другой формат, и ядро может не распаковать ramdisk.

Проверка целостности:

```bash
lz4 -dc ../vr0_new.lz4 | cpio -it --quiet 2>/dev/null | wc -l
# → 538 при трёх добавленных файлах (535 + 3)
```

## Шаг 6. Собрать `vendor_boot`

```bash
mkbootimg --vendor_boot vb_raw.img \
  --ramdisk_type platform --ramdisk_name "" \
    --vendor_ramdisk_fragment vr0_new.lz4 \
  --ramdisk_type dlkm --ramdisk_name dlkm \
    --vendor_ramdisk_fragment fvb/vendor_ramdisk01 \
  --dtb fvb/dtb \
  --vendor_bootconfig fvb/bootconfig \
  --header_version 4 --pagesize 2048
```

Три момента:

- `--vendor_ramdisk_fragment` — **последним в каждой группе**.
- `--ramdisk_name ""` для platform — как в стоке (пустое имя). С непустым
  именем образ тоже собирается, но лучше повторить сток.
- `--dtb` и `--vendor_bootconfig` — **обязательно** из стока. Без них
  загрузчик не сможет инициализировать железо.

Проверка:

```bash
unpack_bootimg --boot_img vb_raw.img --out chk/
# vendor boot image header version: 4
# vendor ramdisk table size: 216
#         type: 0x1  name: (пусто)
#         type: 0x3  name: dlkm
# dtb size: 535818
# vendor bootconfig size: 77
```

## Шаг 7. AVB-футер для `vendor_boot`

```bash
cp vb_raw.img vb.img
avbtool add_hash_footer \
  --image vb.img \
  --partition_name vendor_boot \
  --partition_size 67108864 \
  --hash_algorithm sha256
```

`--key` **не указывается**. Футер будет содержать только хэш.

```bash
avbtool info_image --image vb.img
# Original image size: <размер vb_raw.img>
# Algorithm:                NONE
# Authentication Block:     0 bytes
```

## Шаг 8. `vbmeta` с полной цепочкой

**Здесь была главная ошибка предыдущей версии документа.** Собирать `vbmeta`
с нуля, только из своего `vendor_boot`, нельзя: загрузчик обнаружит, что
для `boot` нет дескриптора, и уйдёт в fallback.

Правильно — взять все дескрипторы из стокового `vbmeta` и добавить свой:

```bash
avbtool make_vbmeta_image \
  --output vbm.img \
  --algorithm NONE \
  --flags 2 \
  --include_descriptors_from_image backup/vbmeta_a.img \
  --include_descriptors_from_image vb.img
```

Порядок важен: сначала стоковый (даёт chain-дескрипторы `boot`,
`vbmeta_system`, `vbmeta_vendor` и хэши `abl`, `bl1`, `bl2`, `bl31`, `dtbo`,
`gsa`, `ldfw`, `pbl`, `tzsw`, `vendor_dlkm`), затем наш (заменяет
`vendor_boot`).

Проверка — дескрипторов должно быть 14:

```bash
avbtool info_image --image vbm.img
# Algorithm: NONE
# Flags:     2
# Chain Partition: boot, vbmeta_system, vbmeta_vendor
# Hash: abl, bl1, bl2, bl31, dtbo, gsa, ldfw, pbl, tzsw, vendor_boot, vendor_dlkm
```

Дополнить до размера раздела (65536):

```bash
python3 -c "
d = open('vbm.img','rb').read()
open('vbm.img','wb').write(d + b'\x00' * (65536 - len(d)))
"
```

## Шаг 9. Сверить хэш вручную

`avbtool verify_image` для `Algorithm: NONE` не работает (требует ключ).
Проверять нужно самому:

```bash
python3 - <<'PY'
import hashlib, subprocess
AVB = 'avbtool'
d = open('vb.img','rb').read()
out = subprocess.run([AVB,'info_image','--image','vbm.img'],
                     capture_output=True, text=True).stdout
lines = out.splitlines()
size = int(subprocess.run([AVB,'info_image','--image','vb.img'],
             capture_output=True, text=True).stdout.split('Original image size:')[1].split()[0])
salt = dig = None
for i, l in enumerate(lines):
    if 'Image Size:' in l and str(size) in l:
        for j in range(i, min(i+7, len(lines))):
            if 'Salt:'   in lines[j]: salt = bytes.fromhex(lines[j].split('Salt:')[1].strip())
            if 'Digest:' in lines[j]: dig  = lines[j].split('Digest:')[1].strip()
        break
calc = hashlib.sha256(salt + d[:size]).hexdigest()
print('calc  :', calc)
print('vbmeta:', dig)
print('MATCH :', 'YES' if calc == dig else 'NO')
PY
```

Должно быть `MATCH : YES`. Если нет — `vbmeta` собран не от того файла.

## Шаг 10. Прошить

```bash
fastboot flash vbmeta_a      vbm.img
fastboot flash vendor_boot_a vb.img
fastboot --set-active=a
fastboot reboot recovery
```

**`boot_a` не трогать.** Он должен остаться стоковым.

## Шаг 11. Проверить

После загрузки (около 20 секунд):

```bash
adb devices
# → <SERIAL>  recovery

adb shell getprop ro.boot.verifyerrorpart
# → vbmeta        ← НЕ boot

adb shell getprop ro.boot.verifiedbootstate
# → orange

adb shell getprop ro.boot.slot_suffix
# → _a

adb shell netstat -ltn | grep 2323
# → tcp6 0 0 [::]:2323 [::]:* LISTEN
```

Если `verifyerrorpart` показывает `boot` — `vbmeta` собран без цепочки.
Если `netstat` ничего не показывает — `sepolicy` не пропатчен или обёртка
не на месте.

---

# Часть 4. SELinux: почему без этого не работает

Отдельный раздел, потому что это самая неочевидная часть.

## Проблема

Домен `u:r:recovery:s0` имеет минимальные права. Исходное состояние для сокетов:

```
(allow recovery self (tcp_socket (ioctl create)))
```

Только `create` и `ioctl`. Нет `bind`, `listen`, `accept`. Любая попытка
открыть порт отвергается.

## Как выводить правила

Не угадывать. Перевести домен в permissive, собрать все отказы, сгенерировать
правила.

```bash
# диагностическая политика
sed -i 's/^/(typepermissive recovery)\n/' policy.cil
secilc -m -M true -c 30 -D -o sepolicy_diag policy.cil
#                        ↑ -D = не писать dontaudit-правила,
#                          иначе отказы глушатся молча
```

`-D` критичен. В стоковой политике **1868** строк `dontaudit` — они подавляют
запись отказа в лог. Без `-D` вы увидите 5 отказов вместо 56.

Прошить диагностический образ, прогнать сценарии, снять `dmesg`, сконвертировать:

```bash
avc2cil /tmp/avc_all.log > patches.cil
```

## Четыре самых важных класса правил

**1. TCP для консоли.** Мало `bind`:

```
(allow recovery self (tcp_socket (… bind listen accept name_bind …)))
(allow recovery port_type (tcp_socket (name_bind)))   ← без этого bind молча отвергается
(allow recovery node_type (tcp_socket (node_bind)))
```

**2. chroot.** Три отдельные capability:

```
(allow recovery self (capability (sys_chroot sys_admin mknod dac_override dac_read_search …)))
```

`sys_chroot` — собственно `chroot(2)`. `mknod` — создание узлов `/dev`.
`dac_override` — чтение файлов образа.

**3. unlabeled.** Файлы ext4-образа не размечены — их контекст `unlabeled`:

```
(allow recovery unlabeled (file (execute execute_no_trans read open getattr map …)))
```

Без `execute` на `unlabeled:file` не запустится даже `/bin/bash`.

**4. PTY — самое тонкое.** `ioctl` требует явного разрешения на **каждый код**
через `allowxperm`. Если для пары (source, target, class) есть хотя бы одно
правило `allowx`, то всё, что не перечислено, отвергается — даже при наличии
общего `ioctl`-permission.

```
(allowx recovery devpts (ioctl chr_file ((0x5441 0x5401 0x5402 0x5403 0x5404))))
```

Коды (по `asm-generic/ioctls.h`):

| Код | Макрос | Зачем |
|---|---|---|
| `0x5401` | `TCGETS` | читать параметры терминала |
| `0x5402` | `TCSETS` | устанавливать параметры |
| `0x5403` | `TCSETSW` | установить и подождать |
| `0x5404` | `TCSETSF` | установить и сбросить |
| `0x540E` | `TIOCSCTTY` | назначить controlling terminal |
| `0x5441` | **`TIOCGPTPEER`** | **безопасно открыть slave — ключевой для sshd** |
| `0x40045431` | `TIOCSPTLCK` | снять блокировку slave (ручной путь `grantpt`/`unlockpt`) |
| `0x80045430` | `TIOCGPTN` | номер pty |

**Что именно было нужно.** `TIOCSCTTY` (`0x540E`) уже покрыт базовым правилом
политики:

```
allowxperm domain devpts:chr_file ioctl { 0x5401-0x5404 0x540b 0x540e-0x5411 … };
```

Не хватало **`TIOCGPTPEER` (`0x5441`)** — современный OpenSSH открывает slave
именно им, минуя `grantpt`/`unlockpt`. После добавления этого кода PTY заработал.

**Минимальный набор, которого достаточно** (именно он в рабочем образе):

```
(allowx recovery devpts (ioctl chr_file (((range 0x5401 0x5404) 0x5441))))
```

**Набор с запасом** — то, что приведено в рецепте ниже. Дополнительно разрешает
`TIOCSPTLCK` (`0x40045431`) и `TIOCGPTN` (`0x80045430`), которые нужны только
для ручного C-теста (`posix_openpt` + `grantpt` + `unlockpt` + `open`),
где sshd не участвует. Разрешить их заранее безопасно.

**В рабочем образе, кроме того, присутствуют невалидные коды `0x5430` и `0x5431`** —
следы ошибочного диагностического теста. Они ни на что не влияют (таких
запросов не существует), но в новую сборку их включать не нужно.

**Диагностическая ловушка.** В первых тестах использовались значения `0x5430`
и `0x5431` как «TIOCGPTN» и «TIOCGPTPEER». Это **неверно** — таких запросов
не существует, ядро отвечает `ENOTTY` (`Inappropriate ioctl for device`).
Правильные значения: `TIOCGPTN = 0x80045430`, `TIOCGPTPEER = 0x5441`.
Симптом был обманчив: `ENOTTY` выглядел как «почти получилось», хотя означал
«такого ioctl нет».

Симптом при отсутствии нужных прав:

```
PTY allocation request failed on channel 0
```

Симптом при неверном коде в ручном тесте:

```
TIOCGPTN: rc=-1 (Inappropriate ioctl for device)
```

## Формат CIL

Две ловушки синтаксиса.

**`allowx`, не `allowxperm`:**

```
(allowx recovery devpts (ioctl chr_file ((0x5441 0x40045431))))
НЕТ (allowxperm recovery devpts (ioctl chr_file (…)))
```

**Класс — снаружи, за именем ioctl:**

```
(allowx recovery devpts (ioctl chr_file (…)))
НЕТ (allowx recovery devpts (ioctl (chr_file (…))))
```

Ещё: **нельзя объявлять `allowx` дважды для одной пары (source, target)**.
Второе объявление даёт `Post process failed`. Нужно одно правило с полным
списком кодов.

---

# Часть 5. Что метод не даёт

Честные границы. Проверено, не предположено.

| Ограничение | Причина |
|---|---|
| Своё ядро через `boot` | chain-descriptor указывает на ключ Google |
| Замена `/system/bin/init` | загрузчик валидирует структуру `vendor_boot` строже, чем `avbtool` |
| Полная замена `recovery` на ELF | то же |
| Добавление musl-дерева с `sshd` | то же |
| Сеть по USB (`usb0`) | UDC занят `adbd` через `ffs`; триггеров `adb,ncm` в `init.rc` нет |
| Wi-Fi | firmware в `/vendor/firmware` не смонтирован |
| Постоянное хранилище | overlay upper = tmpfs |
| Установка пакетов | работает только после chroot в Debian |

## Что проходит, а что нет

Проверено эмпирически, каждая строка — отдельный провал загрузки:

| Изменение | Загружается |
|---|---|
| Добавить `busybox` | да |
| Добавить свои скрипты | да |
| Заменить `sepolicy` | да |
| Подменить `recovery` на shell-скрипт | да |
| Заменить `recovery` на ELF | НЕТ fallback |
| Заменить `system/bin/init` | НЕТ fallback |
| Добавить каталог `alpine/` с musl + sshd | НЕТ fallback |
| Убрать `first_stage_ramdisk/` | НЕТ fallback |

Правило: **только аддитивные изменения и только те файлы, которые Android
не исполняет на первой стадии.**

---

# Часть 6. Откат

Три команды. Держать под рукой всё время работы.

```bash
fastboot flash vendor_boot_a backup/vendor_boot_a.img
fastboot flash vbmeta_a      backup/vbmeta_a.img
fastboot reboot recovery
```

Проверка после отката:

```bash
fastboot fetch vendor_boot_a /tmp/chk.img
cmp backup/vendor_boot_a.img /tmp/chk.img && echo ROLLBACK_OK
adb shell getprop ro.boot.verifyerrorpart   # → boot (исходное состояние)
```

> **Это сравнение уже один раз соврало.** Побайтовый `cmp` двух образов
> `vendor_boot`, собранных разными раскладками, даёт почти сплошное расхождение
> — на устройстве было 542 588 отличающихся байт при полностью корректной
> прошивке. `fetch` к тому же возвращается до завершения записи, а `OKAY`
> от `fastboot flash` означает лишь «команда принята».
>
> Не доверяйте `cmp` как критерию. Полный разбор: `04-BOOTLOADER-BUG.md`,
> «Почему сравнение показало 542 588 отличий». Рабочая проверка — распаковать
> образ через `unpack_bootimg`, сравнить размер ramdisk и наличие нужных
> файлов, а не побайтово весь раздел.

Если `vbmeta_a` не читается через `fetch` (restricted) — брать из factory:

```bash
unzip -o image-raven-*.zip vbmeta.img -d fac/
fastboot flash vbmeta_a fac/vbmeta.img
```

## Снимок рабочего состояния

Полезно снять с устройства уже работающий образ — на случай, если рабочие
каталоги будут перезаписаны следующими сборками:

```bash
mkdir -p known-good
fastboot fetch vendor_boot_a known-good/vendor_boot_a.img
md5sum known-good/vendor_boot_a.img
```

---

# Часть 7. Чеклист

Перед каждой прошивкой проверить:

```
[ ] бэкапы сняты, md5 записаны и совпадают
[ ] boot_a не трогаем
[ ] слот a (fastboot getvar current-slot)
[ ] распаковано 535+ объектов (не меньше)
[ ] busybox исполняем, статический aarch64
[ ] sepolicy пропатчен, dontaudit сохранены, typepermissive отсутствует
[ ] обёртка recovery на месте, recovery.real рядом
[ ] mkbootimg: оба фрагмента на месте, dtb и bootconfig из стока
[ ] add_hash_footer без --key, Algorithm: NONE
[ ] vbmeta: 14 дескрипторов, Flags: 2
[ ] sha256(salt ‖ data) == Digest в vbmeta   → MATCH: YES
[ ] путь отката записан
[ ] fetch+cmp после flash, reboot только после успешного cmp
```

---

# Приложение. Эталонные значения

Размеры разделов (секторы × 512):

```
boot_a / boot_b              131 072 →  64 MiB      (0x4000000)
vendor_boot_a / _b           131 072 →  64 MiB      (0x4000000)
dtbo_a / _b                   32 768 →  16 MiB      (0x1000000)
metadata                      32 768 →  16 MiB      (0x1000000)
vbmeta_a / _b                    128 →  64 KiB      (0x10000)
vbmeta_system_a / _b             128 →  64 KiB      (0x10000)
vbmeta_vendor_a / _b             128 →  64 KiB      (0x10000)
userdata                 231 248 040 → 110.3 GiB    (0x1b91215000)
super                     16 662 528 →   7.94 GiB   (0x1fc800000)
```

Значения получены через `fastboot getvar partition-size:<раздел>`.

Рабочий образ (проверено на устройстве):

```
vendor ramdisk total size: 38 260 566
vendor ramdisk table size: 216
  type 0x1  name ""      (platform)
  type 0x3  name "dlkm"
dtb size:                  535 818
vendor bootconfig size:         77
header version:                  4
```

---

*Документ описывает состояние на 26 ноября 2026 года.*
*Метод проверен на устройстве: Google Pixel 6 Pro (`raven`), Android 16
`BP3A.250905.014`, загрузчик `slider-16.3-13642543`.*

---

## [ДЫРА 2 — честно 2026-12-13] Фактический механизм запуска MOG-1 НЕ установлен

Всё выше в этом документе описывает, **как собран и подписан образ `vendor_boot`**,
и намерение «прошить `vendor_boot_a` своим». Но полный реверс живого устройства
(2026-12-13, dd + md5 + распаковка всех boot-образов) показал, что **ничто из этого
не соответствует тому, что реально грузится**:

- `boot_a` (sda21) ramdisk = KernelSU **ksuinit** (init `d66d6c41`, 603 008 Б) — НЕ MOG-1.
- `vendor_boot_a` (sda19) = **стоковый** VNDRBOOT (md5 `a17cbe84`), внутри стоковый
  `first_stage_ramdisk` + recovery-ramdisk — **MOG-1 там НЕТ** (утверждение «vendor_boot_a =
  наш» на строке выше — опровергнуто фактическим вскрытием).
- `system_a` = стоковый AOSP init.

**Живой PID1 = MOG-1** (`/proc/1/exe`=`/init`, 663 712 Б, md5 `fa3a742f…`) — подтверждён
трижды. Но физическое место хранения его initramfs на разделах **не найдено**: все
boot-образы (boot_a/b, vendor_boot_a/b, recovery-ramdisk) распакованы и MOG-1 не содержат;
поиск строк «MOGEN0001»/«MOG-1 Debian» по sda1..sda21 дал 0 совпадений (есть только в
живом /proc/1/exe).

**Что установлено про загрузку:** `mode=recovery`, `slot_suffix=_a`, `root=/dev/ram0`,
`CONFIG_INITRAMFS_SOURCE=""`, `CONFIG_BLK_DEV_INITRD=y`. Цепочка: bootloader → ядро
6.1.134-android14-11-g66e758f7d0c0 → initramfs `/init`=MOG-1 → switch_root в Debian
(sda27) → systemd → mogen-boot.sh. В /proc/modules нет kernelsu — ksuinit в эту
загрузку не выполнялся.

**Кандидаты источника initramfs (НЕ подтверждены):**
1. ABL грузит initrd из бут-стадий bl1/pbl/abl (sdb/sdc/sdd, 32 МБ, узлов /dev в Linux нет);
2. MOGEN инжектит boot-образ при reboot (`/usr/local/bin/mogen-reboot` + `/root/backup/mog1-live-fa3a742f`);
3. отдельный init_boot/носитель, невидимый из текущего Linux.

**Статус:** механизм «как MOG-1 становится PID 1» — открытый вопрос. Следующий шаг —
при живой загрузке выяснить, откуда ABL читает initrd (`getvar`/sys/firmware) либо вскрыть
бут-стадии sdb/sdc/sdd.
