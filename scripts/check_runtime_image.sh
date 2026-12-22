#!/usr/bin/env bash
# Проверки runtime-образа. Запускается ВНУТРИ контейнера:
#   docker run --rm -v "$PWD/scripts:/checks:ro" --entrypoint bash p2p-copilot:ci /checks/check_runtime_image.sh
set -euo pipefail

fail() {
  echo "runtime image check failed: $*" >&2
  exit 1
}

echo "== no -dev packages"
if dpkg-query -W -f='${Package}\n' | grep -qE '(^|-)dev$'; then
  dpkg-query -W -f='${Package}\n' | grep -E '(^|-)dev$' >&2
  fail "dev packages present"
fi

echo "== no compiler or build system"
for tool in g++ gcc cc cmake ninja make pkg-config; do
  if command -v "${tool}" >/dev/null 2>&1; then
    fail "${tool} is present in the runtime image"
  fi
done

echo "== shared libraries resolve"
if ldd /app/bin/p2p-bot /app/bin/p2p-migrate | grep 'not found'; then
  fail "missing shared libraries"
fi

echo "OK: runtime image checks passed"
