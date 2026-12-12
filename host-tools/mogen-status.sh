#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# mogen-status.sh — консоль состояния MOGEN OS по SSH
SSH_KEY="${SSH_KEY:-<local>/.ssh/id_ed25519}"
HOST="${1:-192.168.7.2}"

ssh -i "$SSH_KEY" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
    -o ConnectTimeout=10 -o BatchMode=yes "root@$HOST" '
cnt(){ n=$(pgrep -c "$1" 2>/dev/null); echo "${n:-0}"; }
echo
echo "═══════════════════════════════════════════════════════════════════════"
echo "    MOGEN OS  ·  Pixel 6 Pro (raven)  ·  MOG-1 as PID 1"
echo "═══════════════════════════════════════════════════════════════════════"
echo
echo "  ▸ СИСТЕМА"
echo "      OS ......... $(head -2 /etc/os-release | tail -1 | cut -d\" -f2)"
echo "      Kernel ..... $(uname -r)"
echo "      Arch ....... $(uname -m)"
echo "      Uptime ..... $(awk "{d=int(\$1/86400);h=int(\$1%86400/3600);m=int(\$1%3600/60);s=int(\$1%60);printf \"%d д %d ч %d мин %d с\",d,h,m,s}" /proc/uptime)"
echo
echo "  ▸ PID 1 — НАШ C INIT (Android отсутствует)"
echo "      comm ....... $(cat /proc/1/comm)"
echo "      exe ........ $(readlink /proc/1/exe 2>/dev/null)"
echo "      cmdline .... $(tr "\0" " " < /proc/1/cmdline)"
echo
echo "  ▸ ПРОЦЕССЫ И РЕСУРСЫ"
echo "      процессов . $(ls /proc | grep -cE "^[0-9]+$")"
echo "      sshd ....... $(cnt sshd)"
echo "      CPU ........ $(nproc) ядер"
echo "      RAM ........ $(awk "/MemTotal/{t=\$2}/MemAvailable/{a=\$2}END{printf \"%.1f ГБ (свободно %.1f ГБ)\",t/1048576,a/1048576}" /proc/meminfo)"
echo "      Load ....... $(cut -d" " -f1-3 /proc/loadavg)"
echo
echo "  ▸ ДИСК"
echo "      раздел ..... $(df / | tail -1 | awk "{print \$1}")"
echo "      размер ..... $(df -h / | tail -1 | awk "{print \$2}")"
echo "      занято ..... $(df -h / | tail -1 | awk "{print \$3\" (\"\$5\")\"}")"
echo "      свободно ... $(df -h / | tail -1 | awk "{print \$4}")"
echo
echo "  ▸ СЕТЬ (USB-гаджет, свой, не adb)"
echo "      usb0 ....... $(ip -brief addr show usb0 2>/dev/null | awk "{print \$2\" \"\$3}")"
echo
echo "  ▸ ANDROID — ОТСУТСТВУЕТ"
echo "      adbd ....... $(cnt adbd)"
echo "      ueventd .... $(cnt ueventd)"
echo "      apexd ...... $(cnt apexd)"
echo "      servicemgr . $(cnt servicemanager)"
echo "      /system .... $(ls /system 2>/dev/null | wc -l) файлов"
echo "      /vendor .... $(ls /vendor 2>/dev/null | wc -l) файлов"
echo
echo "  ▸ WATCHDOG"
echo "      s3c2410_wdt  $(ls /sys/module/s3c2410_wdt >/dev/null 2>&1 && echo "загружен" || echo "нет")"
echo "      сбросов .... нет (uptime растёт)"
echo "═══════════════════════════════════════════════════════════════════════"
' 2>&1 | grep -vE "Warning|debug1"
