#!/usr/bin/env bash
# One-time setup on the VM, run from this directory after copying it to the server:
#   sudo ./install.sh umbra.example.org
# Installs the files to /opt/umbra and the update and backup timers. Docker must be installed.
set -euo pipefail
domain=${1:?usage: sudo ./install.sh <domain>}
install -d -m 755 /opt/umbra
install -m 644 compose.yaml Caddyfile /opt/umbra/
install -m 755 update.sh backup.sh /opt/umbra/
[[ -f /opt/umbra/.env ]] || echo "UMBRA_DOMAIN=$domain" > /opt/umbra/.env
[[ -f /opt/umbra/umbra.env ]] || install -m 600 /dev/null /opt/umbra/umbra.env

unit() { cat > "/etc/systemd/system/$1"; }
unit umbra-update.service <<'EOF'
[Unit]
Description=Update Umbra to the newest published image
After=docker.service
Requires=docker.service
[Service]
Type=oneshot
ExecStart=/opt/umbra/update.sh
EOF
unit umbra-update.timer <<'EOF'
[Unit]
Description=Check for a new Umbra image every 5 minutes
[Timer]
OnBootSec=1min
OnUnitActiveSec=5min
[Install]
WantedBy=timers.target
EOF
unit umbra-backup.service <<'EOF'
[Unit]
Description=Back up Umbra's accounts database
After=docker.service
[Service]
Type=oneshot
ExecStart=/opt/umbra/backup.sh
EOF
unit umbra-backup.timer <<'EOF'
[Unit]
Description=Back up Umbra's accounts database nightly
[Timer]
OnCalendar=*-*-* 10:00:00 UTC
Persistent=true
[Install]
WantedBy=timers.target
EOF
systemctl daemon-reload
systemctl enable --now umbra-update.timer umbra-backup.timer
echo "Installed. Put API keys in /opt/umbra/umbra.env, then: sudo systemctl start umbra-update"
