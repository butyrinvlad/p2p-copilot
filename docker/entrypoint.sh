#!/usr/bin/env bash
set -euo pipefail

# RUN_MIGRATIONS=true удобно для одиночного контейнера без отдельного сервиса migrate.
# В docker-compose миграции выполняет сервис migrate, поэтому флаг по умолчанию выключен.
if [ "${RUN_MIGRATIONS:-false}" = "true" ] && [ "${1:-}" = "/app/bin/p2p-bot" ]; then
  echo "entrypoint: applying migrations before start"
  /app/bin/p2p-migrate
fi

exec "$@"
