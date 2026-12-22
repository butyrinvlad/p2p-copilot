#pragma once

#include <functional>
#include <string>

namespace p2p::adapters::storage {

using HealthProbe = std::function<bool()>;

// Готовит пробу для /readyz: открывает соединение с коротким connect_timeout
// и выполняет SELECT 1. Исключения наружу не выпускаются.
HealthProbe make_postgres_probe(std::string connection_string, unsigned connect_timeout_s);

}  // namespace p2p::adapters::storage
