#!/usr/bin/env bash
# Границы слоёв (ADR-001) и полнота CMake-списков. Падает с ненулевым кодом,
# если domain или app начали зависеть от адаптеров/БД/Telegram или исходник
# не попал в свой target (такое ловится до сборки, а не undefined reference).
set -euo pipefail

fail=0

report() {
  echo "ERROR: $*" >&2
  fail=1
}

echo "== domain не включает адаптерные и инфраструктурные заголовки"
while IFS= read -r -d '' file; do
  if grep -nE '#include[[:space:]]*[<"](pqxx/|tgbot/|httplib|boost/|curl/|spdlog/|p2p/(adapters|infra|app)/)' "${file}" >/dev/null 2>&1; then
    grep -nE '#include[[:space:]]*[<"](pqxx/|tgbot/|httplib|boost/|curl/|spdlog/|p2p/(adapters|infra|app)/)' "${file}" >&2
    report "domain зависит от внешнего слоя: ${file}"
  fi
done < <(find include/p2p/domain src/domain -type f \( -name '*.hpp' -o -name '*.cpp' \) -print0)

echo "== app не зависит от adapters/infra и внешних SDK"
while IFS= read -r -d '' file; do
  if grep -nE '#include[[:space:]]*[<"]((pqxx/|tgbot/|httplib)|p2p/(adapters|infra)/)' "${file}" >/dev/null 2>&1; then
    grep -nE '#include[[:space:]]*[<"]((pqxx/|tgbot/|httplib)|p2p/(adapters|infra)/)' "${file}" >&2
    report "app зависит от внешнего слоя: ${file}"
  fi
done < <(find include/p2p/app src/app -type f \( -name '*.hpp' -o -name '*.cpp' \) -print0)

echo "== каждый .cpp из src/ включён в свой target CMake"
check_target_sources() {
  local target="$1"
  local dir="$2"
  local block
  block="$(awk -v start="add_library(${target} " 'index($0, start) == 1 {inside=1} inside {print} inside && /\)/ {exit}' CMakeLists.txt)"
  if [[ -z "${block}" ]]; then
    report "в CMakeLists.txt не найден блок add_library(${target} ...)"
    return
  fi
  while IFS= read -r -d '' file; do
    local rel="${file#./}"
    if ! grep -qF -- "${rel}" <<<"${block}"; then
      report "${rel} не включён в target ${target}"
    fi
  done < <(find "${dir}" -maxdepth 1 -type f -name '*.cpp' -print0)
}

check_target_sources p2p_domain src/domain
check_target_sources p2p_app src/app
check_target_sources p2p_infra src/infra
check_target_sources p2p_storage src/adapters/storage
check_target_sources p2p_scanners src/adapters/scanners
check_target_sources p2p_http src/adapters/http
check_target_sources p2p_telegram src/adapters/telegram

echo "== каждый .cpp из src/ упоминается в CMakeLists.txt ровно один раз"
while IFS= read -r -d '' file; do
  rel="${file#./}"
  count="$(grep -cF -- "${rel}" CMakeLists.txt || true)"
  if [[ "${count}" -ne 1 ]]; then
    report "${rel} упоминается в CMakeLists.txt ${count} раз(а), ожидается ровно 1"
  fi
done < <(find src -type f -name '*.cpp' -print0)

echo "== каждый тестовый .cpp включён в tests/CMakeLists.txt ровно один раз"
while IFS= read -r -d '' file; do
  rel="${file#tests/}"
  count="$(grep -cF -- "${rel}" tests/CMakeLists.txt || true)"
  if [[ "${count}" -ne 1 ]]; then
    report "tests/${rel} упоминается в tests/CMakeLists.txt ${count} раз(а), ожидается ровно 1"
  fi
done < <(find tests -type f -name '*.cpp' -print0)

echo "== проверка ADR-001 в CMake остаётся фатальной"
if ! grep -q 'ADR-001 violated' CMakeLists.txt; then
  report "в CMakeLists.txt нет проверки ADR-001"
fi
if ! grep -q 'message(FATAL_ERROR' CMakeLists.txt; then
  report "проверка ADR-001 в CMakeLists.txt не фатальна"
fi

if [[ "${fail}" -ne 0 ]]; then
  echo "boundaries check failed" >&2
  exit 1
fi

echo "OK: границы слоёв и CMake-списки согласованы"
