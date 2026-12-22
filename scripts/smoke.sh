#!/usr/bin/env bash
# Проверка критериев приёмки этапа 1: служебные эндпоинты и идемпотентность миграций.
set -euo pipefail

BASE_URL="${BASE_URL:-http://127.0.0.1:8081}"

echo "== GET ${BASE_URL}/healthz"
curl -fsS "${BASE_URL}/healthz"
echo

echo "== GET ${BASE_URL}/readyz"
curl -fsS "${BASE_URL}/readyz"
echo

echo "== миграции: повторный запуск должен быть no-op"
cd "$(dirname "$0")/.."
docker compose run --rm --no-deps migrate

echo "== миграции: статус"
docker compose run --rm --no-deps migrate --status

echo "OK: smoke-проверка пройдена"
