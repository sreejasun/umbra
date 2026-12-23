#!/usr/bin/env bash
# Pull the newest published image and restart Umbra if it changed. Run every few minutes by
# umbra-update.timer, so a push to main (built and published by .github/workflows/publish.yml)
# goes live without logging in to the server.
set -euo pipefail
cd /opt/umbra
before=$(docker compose images -q umbra 2>/dev/null || true)
docker compose pull --quiet umbra
docker compose up -d --remove-orphans
after=$(docker compose images -q umbra)
if [[ "$before" != "$after" ]]; then
  echo "umbra: updated to image ${after:0:12}"
  docker image prune -f >/dev/null
fi
