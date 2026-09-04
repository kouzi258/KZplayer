#!/bin/sh
set -eu
cd "$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
command -v docker >/dev/null 2>&1 || { echo 'Install Docker Engine/Desktop and Compose v2 first.' >&2; exit 1; }
docker compose version >/dev/null
docker info >/dev/null
umask 077
if [ ! -e .env ]; then
  password=$(od -An -N32 -tx1 /dev/urandom | tr -d ' \n')
  root_password=$(od -An -N32 -tx1 /dev/urandom | tr -d ' \n')
  [ ${#password} -eq 64 ] && [ ${#root_password} -eq 64 ]
  # noclobber prevents replacing a config created concurrently.
  (set -C; printf 'MYSQL_PASSWORD=%s\nMYSQL_ROOT_PASSWORD=%s\n' "$password" "$root_password" > .env)
  echo 'Created .env with random passwords. Keep this file private and backed up.'
fi
if [ ! -d music ]; then (umask 022; mkdir music); fi
docker compose --env-file .env -f compose.yaml config --quiet
docker compose --env-file .env -f compose.yaml up -d --build --wait --wait-timeout 300
docker compose --env-file .env -f compose.yaml exec -T server node deployment/admin.mjs identity
echo 'Ready. Add https://<Docker-host-LAN-IP>:9001 in the LAN plugin (or your configured port).'
echo 'Pairing code: docker compose exec server node deployment/admin.mjs pairing-code'
