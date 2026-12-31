#!/bin/sh
set -eu
cd "$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
usage() { echo 'Usage: ./start.sh [--init | --check]' >&2; exit 2; }
[ "$#" -le 1 ] || usage
mode=${1:-start}
case "$mode" in
  --init) ;;
  --check|start)
    command -v docker >/dev/null 2>&1 || { echo 'Install Docker Engine and Compose v2 first.' >&2; exit 1; }
    docker compose version >/dev/null
    if [ "$mode" = '--check' ]; then
      [ -f .env ] || { echo 'Run ./start.sh --init first.' >&2; exit 1; }
      docker compose --env-file .env -f compose.yaml config --quiet
      echo 'Compose configuration is valid. No containers were started.'
      exit 0
    fi
    docker info >/dev/null
    ;;
  *) usage ;;
esac
umask 077
if [ ! -e .env ]; then
  password=$(od -An -N32 -tx1 /dev/urandom | tr -d ' \n')
  root_password=$(od -An -N32 -tx1 /dev/urandom | tr -d ' \n')
  [ ${#password} -eq 64 ] && [ ${#root_password} -eq 64 ] || exit 1
  # noclobber prevents replacing a config created concurrently.
  (set -C; printf 'MYSQL_PASSWORD=%s\nMYSQL_ROOT_PASSWORD=%s\n' "$password" "$root_password" > .env)
  echo 'Created .env with random passwords. Keep this file private and backed up.'
fi
if [ ! -d music ]; then (umask 022; mkdir music); fi
if [ "$mode" = '--init' ]; then
  echo 'Review .env and the music directory, then run ./start.sh --check and ./start.sh.'
  exit 0
fi
docker compose --env-file .env -f compose.yaml config --quiet
docker compose --env-file .env -f compose.yaml up -d --build --wait --wait-timeout 300
docker compose --env-file .env -f compose.yaml exec -T server node deployment/admin.mjs identity
echo 'Ready. Add https://<Docker-host-LAN-IP>:9001 in the LAN plugin (or your configured port).'
echo 'Pairing codes are available on the registered PC. See README.md.'
