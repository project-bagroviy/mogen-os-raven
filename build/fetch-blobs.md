# fetch-blobs — как достать прошивки и модули из `super`, не кладя их в git

> Здесь описана **процедура**, а сами файлы не хранятся. `.gitignore` исключает
> `lib/firmware/`, `vendor_*/`, `*.ko`. Эти бинари — собственность Google и
> Broadcom под их лицензиями, и в репозиторий они не входят.

---

## Что где лежит на устройстве

Раздел `super` (`/dev/block/sda26`, 8 ГБ) содержит logical-разделы:

```
liblp       geometry 0x616c4467 @4096 · header 0x414C5030 @12288 (слот 65536)
vendor_dlkm_a   53.1 МБ @сектор 11669504 → 328 модулей, в т.ч. bcmdhd4389.ko
vendor_a       580.7 МБ @сектор 10479616 → 44 прошивки, в т.ч. fw_bcmdhd.bin
```

Точные смещения — из `MOGEN-TRUE/RU/08-CONSOLE.md` §7.4.

## Модули (`vendor_dlkm`)

На телефоне (loop встроен в ядро, узлы создаются вручную):

```bash
mknod /dev/loop-control c 10 237
mknod /dev/loop0       b 7 0

dd if=/dev/block/sda26 of=/root/vendor_dlkm.img bs=1M skip=5698 count=53
losetup /dev/loop0 /root/vendor_dlkm.img
mount -o ro /dev/loop0 /mnt/vdlkm

ls /mnt/vdlkm/lib/modules/*/   # 328 модулей
```

Нужные 11 модулей скопировать в `/lib/modules/$(uname -r)/extra/`:

```
bcmdhd4389.ko   sec_touch.ko      haptics-cs40l2x.ko
rfkill.ko       cfg80211.ko       mac80211.ko
nfc.ko          goog_touch_interface.ko   touch_bus_negotiator.ko
stmvl53l1.ko    gpu_cooling.ko    snd_soc_cs40l2x.ko
mali_pixel.ko   lwis.ko
```

Порядок загрузки Wi-Fi — **ровно такой**:

```
rfkill.ko → cfg80211.ko → bcmdhd4389.ko
```

## Прошивки (`vendor`)

```bash
dd if=/dev/block/sda26 of=/root/vendor.img bs=1M skip=5117 count=581
losetup /dev/loop1 /root/vendor.img
mount -o ro /dev/loop1 /mnt/vendor

cp /mnt/vendor/firmware/fw_bcmdhd.bin /lib/firmware/
cp /mnt/vendor/firmware/bcmdhd.cal   /lib/firmware/
cp /mnt/vendor/firmware/bcmdhd_clm.blob /lib/firmware/
```

Полный список нужных прошивок (17 штук) — в `MOGEN-TRUE/RU/01-MANIFEST.md`.

## Восстановление после переноса

Проверить на устройстве:

```bash
dmesg | grep -i 'dhd_open\|wlan'
ip -br addr show wlan0
cat /sys/class/net/wlan0/operstate
```

## Почему не в git

| Файл | Размер | Причина |
|---|---|---|
| `vendor_dlkm.img` | 53 МБ | образ раздела, не исходник |
| `vendor.img` | 581 МБ | образ раздела |
| `*.ko` | до 9 МБ | бинари вендора |
| `lib/firmware/*` | до 12 МБ | прошивки |

См. `.gitignore` в корне. Источник истины — сам телефон, раздел `super`.
