#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# MOGEN OS: сеть поверх USB + синхронизация часов
# вызывается из MOG-1 после chroot (см. /proc/1)

for i in 1 2 3 4 5 6 7 8 9 10; do
    [ -e /sys/class/net/usb0 ] && break
    sleep 0.2
done

# маршрут по умолчанию через USB-хост (NAT настроен NetworkManager shared)
ip route replace default via 192.168.7.1 dev usb0 metric 600 2>/dev/null

# DNS: обязательно 0644 — иначе пользователь _apt не прочитает и apt не резолвит
printf 'nameserver 192.168.7.1\nnameserver 1.1.1.1\n' > /etc/resolv.conf
chmod 644 /etc/resolv.conf

# яркость панели: 10% (ступень 5 из подбора) — чтобы не выгорал экран
# шкала панели 0..3152 (не 0..1023!), поэтому считаем от max_brightness
BL=/sys/class/backlight/panel0-backlight
MOGEN_BRIGHT_PCT=${MOGEN_BRIGHT_PCT:-10}
if [ -w "$BL/brightness" ]; then
    MAX=$(cat "$BL/max_brightness" 2>/dev/null || echo 3152)
    echo $(( MAX * MOGEN_BRIGHT_PCT / 100 )) > "$BL/brightness" 2>/dev/null
fi

# input: тачскрин, кнопки, сканер
if [ -x /usr/local/bin/mogen-input ]; then
    /usr/local/bin/mogen-input > /run/mogen-input.log 2>&1
fi

# кнопки: громкость = яркость, питание = экран
if [ -x /usr/local/bin/mogen-keys ]; then
    ( sleep 2; setsid /usr/local/bin/mogen-keys > /run/mogen-keys.log 2>&1 ) &
fi

# Wi-Fi: модули bcmdhd4389 из vendor_dlkm + wpa_supplicant + DHCP
if [ -x /usr/local/bin/mogen-wifi ]; then
    ( sleep 3; /usr/local/bin/mogen-wifi > /run/mogen-wifi.log 2>&1 ) &
fi

# экран: если выбран Phosh — поднимаем его вместо часов
if [ -x /usr/local/bin/mogen-phosh-launch ] && [ "$(cat /etc/mogen/display 2>/dev/null)" = "phosh" ]; then
    ( sleep 4; /usr/local/bin/mogen-phosh-launch > /run/mogen-phosh-boot.log 2>&1 ) &
fi

# звук: машина AOC — без AOC-сервиса карта не поднимется, но пусть пробует
if [ -x /usr/local/bin/mogen-audio ]; then
    ( sleep 8; /usr/local/bin/mogen-audio > /run/mogen-audio.log 2>&1 ) &
fi

# супервизор: держит дисплей, Wi-Fi, кнопки и тач живыми
if [ -x /usr/local/bin/mogen-supervisor ]; then
    ( sleep 5; setsid /usr/local/bin/mogen-supervisor >/dev/null 2>&1 ) &
fi

# автолог железа: каждые 5 минут отчёт в /run (tmpfs — флеш не изнашивается)
if [ -x /usr/local/bin/mogen-hw ]; then
    ( while :; do /usr/local/bin/mogen-hw >> /run/mogen-hw.log 2>&1; sleep 300; done ) &
fi

# время: без RTC часы стартуют в 2020 → apt ругается «Release file is not valid yet»
(
    for k in 1 2 3 4 5 6; do
        /usr/sbin/chronyd -q 'pool pool.ntp.org iburst' >/dev/null 2>&1 && break
        sleep 5
    done
    while :; do
        sleep 1800
        /usr/sbin/chronyd -q 'pool pool.ntp.org iburst' >/dev/null 2>&1
    done
) >/dev/null 2>&1 &

exit 0
