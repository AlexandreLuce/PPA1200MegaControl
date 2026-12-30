#!/bin/sh
# Installation / mise à jour de PPA Control (passerelle PPA1200 + Rotel) sur le Raspberry Pi
#   sudo ./install.sh
# Les réglages (/var/lib/ppa1200/config.json) sont conservés.
set -e

if [ "$(id -u)" != 0 ]; then
    echo "Lancer avec sudo : sudo ./install.sh" >&2
    exit 1
fi

SRC=$(cd "$(dirname "$0")" && pwd)
DEST=/opt/ppa1200

missing=""
python3 -c "import paho.mqtt.client" 2>/dev/null || missing="$missing python3-paho-mqtt"
command -v avrdude >/dev/null 2>&1 || missing="$missing avrdude"
if [ -n "$missing" ]; then
    echo "Installation des paquets :$missing"
    apt-get update -qq
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq $missing
fi

install -d "$DEST" "$DEST/web"
install -m 644 "$SRC/ppa1200d.py" "$SRC/rotel.py" "$DEST/"
install -m 644 "$SRC"/web/*.html "$DEST/web/"
install -m 644 "$SRC/ppa1200.service" "$SRC/ppa1200-poweroff.path" "$SRC/ppa1200-poweroff.service" \
    "$SRC/ppa1200-reboot.path" "$SRC/ppa1200-reboot.service" /etc/systemd/system/
install -m 644 "$SRC/99-ppa1200.rules" /etc/udev/rules.d/99-ppa1200.rules
udevadm control --reload-rules || true
# la règle s'applique aussi aux adaptateurs déjà branchés
udevadm trigger --subsystem-match=tty || true

systemctl daemon-reload
systemctl enable ppa1200.service ppa1200-poweroff.path ppa1200-reboot.path >/dev/null 2>&1
systemctl restart ppa1200-poweroff.path ppa1200-reboot.path
systemctl restart ppa1200.service

sleep 3
systemctl --no-pager --lines=8 status ppa1200.service || true
echo
echo "Page web : http://$(hostname).local/  (identifiants par défaut admin / changeme, à changer dans Réglages)"
