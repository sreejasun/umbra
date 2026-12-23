#!/usr/bin/env bash
# Nightly copy of the accounts database (run by umbra-backup.timer). SQLite's online backup is
# consistent while the server keeps running. Keeps the last 14 days in /var/backups/umbra.
set -euo pipefail
volume=$(docker volume inspect --format '{{.Mountpoint}}' umbra_umbra-data)
dest=/var/backups/umbra
mkdir -p "$dest"
chmod 700 "$dest"
[[ -f "$volume/umbra.db" ]] || { echo "umbra: no database yet"; exit 0; }
file="$dest/umbra-$(date -u +%Y%m%d).db"
sqlite3 "$volume/umbra.db" ".backup '$file'"
sqlite3 "$file" "PRAGMA integrity_check;" | grep -qx ok
chmod 600 "$file"
find "$dest" -name 'umbra-*.db' -mtime +14 -delete
echo "umbra: backed up to $file"
