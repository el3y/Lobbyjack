#!/bin/sh
# Installs the Lobbyjack relay on an Ubuntu or Debian server.
# Run from the relay folder:  sudo ./install.sh YOUR-SERVER-ADDRESS
set -eu
PORT=34510
[ "$(id -u)" = 0 ] || { echo "Run this with sudo."; exit 1; }
[ $# = 1 ] || { echo "Usage: sudo ./install.sh YOUR-SERVER-ADDRESS"; exit 1; }
case "$1" in *[!A-Za-z0-9.-]*) echo "That address doesn't look right."; exit 1;; esac
cd "$(dirname "$0")"
apt-get update -q && apt-get install -y -q gcc make libc6-dev
make clean && make
install -m 755 lanparty-relay /usr/local/bin/lanparty-relay
cat > /etc/systemd/system/lanparty-relay.service <<UNIT
[Unit]
Description=Lobbyjack relay
After=network-online.target
Wants=network-online.target

[Service]
ExecStart=/usr/local/bin/lanparty-relay -a $1 -p $PORT -k /var/lib/lanparty/relay.key
DynamicUser=yes
StateDirectory=lanparty
StateDirectoryMode=0700
Restart=always
RestartSec=2
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
CapabilityBoundingSet=
RestrictAddressFamilies=AF_INET AF_UNIX
MemoryMax=256M

[Install]
WantedBy=multi-user.target
UNIT
# Oracle's Ubuntu images block new ports on the server itself.
if command -v iptables >/dev/null && ! iptables -C INPUT -p udp --dport $PORT -j ACCEPT 2>/dev/null; then
    iptables -I INPUT -p udp --dport $PORT -j ACCEPT
    command -v netfilter-persistent >/dev/null && netfilter-persistent save || true
fi
systemctl daemon-reload
systemctl enable lanparty-relay
systemctl restart lanparty-relay
sleep 2
echo
echo "Also allow UDP $PORT in your provider's firewall page."
echo "Paste this into the Lobbyjack menu on each console:"
journalctl -u lanparty-relay -n 20 --no-pager -o cat | grep -o 'lanparty:.*' | tail -1
