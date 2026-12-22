#pragma once

#include <cstdint>

namespace p2p::domain {

// Идентификатор пользователя во внешней системе (для MVP — Telegram user id).
// Домен не знает про Telegram: адаптер сам маппит update в это значение.
using ExternalUserId = std::int64_t;

}  // namespace p2p::domain
