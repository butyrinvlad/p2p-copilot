#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "p2p/domain/ids.hpp"

namespace p2p::app {

struct InlineButton {
  std::string text;
  std::string callback_data;
};

struct OutgoingMessage {
  std::int64_t chat_id{0};
  std::string text;
  std::vector<std::vector<InlineButton>> keyboard;
};

// Нормализованный апдейт: адаптер уже разобрал платформенные типы,
// дальше по слоям ничего Telegram-специфичного не идёт.
struct IncomingUpdate {
  std::int64_t update_id{0};
  std::int64_t chat_id{0};
  domain::ExternalUserId user_id{0};
  std::optional<std::string> username;

  bool is_callback{false};
  std::string command;             // "/start" для команд, пусто для callback
  std::vector<std::string> args;   // аргументы команды без "@botname"
  std::string callback_data;       // "consent:accept:<version>" и подобные
};

}  // namespace p2p::app
