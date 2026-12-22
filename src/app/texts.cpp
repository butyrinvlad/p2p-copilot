#include "p2p/app/texts.hpp"

namespace p2p::app {

std::string_view tr(TextKey key) noexcept {
  switch (key) {
    case TextKey::start_disclaimer:
      return
          "<b>P2P Risk &amp; Profit Copilot</b>\n"
          "\n"
          "Это аналитический инструмент, а не биржа, не брокер и не инвестиционный советник.\n"
          "\n"
          "Что важно знать до начала:\n"
          "• Бот не исполняет сделки и не хранит ключи от площадок.\n"
          "• Расчёты спреда и прибыли — оценки на основе доступных данных, а не гарантия "
          "результата. Прошлые показатели не предсказывают будущие.\n"
          "• Риск-оценки носят информационный характер и не являются юридической, финансовой "
          "или инвестиционной консультацией.\n"
          "• Мы не помогаем обходить ограничения площадок, банков, KYC/AML и требования "
          "законодательства.\n"
          "• Храним минимум данных: Telegram ID, настройки и журнал сделок, который вы ведёте "
          "сами. Персональные данные не передаются третьим лицам без вашего согласия.\n"
          "• Удалить свои данные можно в любой момент: /settings.\n"
          "\n"
          "Нажимая «Согласен», вы подтверждаете, что ознакомились с этими условиями и "
          "принимаете их. Версия документа: 2026-12-14.1.";

    case TextKey::btn_accept:
      return "Согласен";

    case TextKey::btn_decline:
      return "Не согласен";

    case TextKey::consent_accepted:
      return "Согласие сохранено. Спасибо.";

    case TextKey::consent_declined:
      return "Понятно. Без согласия я не смогу обрабатывать ваши данные и показывать аналитику.\n"
             "Если передумаете — отправьте /start.";

    case TextKey::consent_save_failed:
      return "Не удалось сохранить согласие: сервис временно недоступен. "
             "Попробуйте ещё раз через минуту.";

    case TextKey::access_denied:
      return "Доступ к боту ограничен администратором.";

    case TextKey::service_unavailable:
      return "Сервис временно недоступен. Попробуйте позже.";

    case TextKey::help:
      return "/start — начало работы и дисклеймер\n"
             "/help — эта справка\n"
             "\n"
             "Команды аналитики (/rates, /calc, /risk, /journal, /stats, /alerts) появятся "
             "в следующих версиях.";

    case TextKey::unknown_command:
      return "Не знаю такую команду. /help — список доступных.";

    case TextKey::menu_stub:
      return "Меню готово.\n"
             "\n"
             "Здесь появятся: /rates — ставки, /calc — расчёт прибыли, /risk — оценка риска, "
             "/journal — журнал сделок, /stats — статистика, /alerts — уведомления.\n"
             "\n"
             "Данные на этом этапе демонстрационные. Оценки доходности не являются гарантией.";

    case TextKey::scan_header:
      return "Лучшие связки по текущему снимку рынка:";

    case TextKey::scan_disclaimer:
      return "Расчёт с учётом комиссий и проскальзывания. Это оценка, а не гарантия результата "
             "и не рекомендация совершать сделку.";

    case TextKey::scan_disabled:
      return "Источник рыночных данных отключён администратором. "
             "Включите провайдера (PROVIDER_MOCK_ENABLED) — и /scan заработает.";

    case TextKey::scan_unavailable:
      return "Сканирование сейчас недоступно: сервис рыночных данных не подключён.";

    case TextKey::scan_empty:
      return "Подходящих связок нет: либо рынок пуст, либо ни одна пара не проходит по лимитам "
             "и доступному объёму.";

    case TextKey::spread_unavailable:
      return "Детали связки сейчас недоступны: сервис рыночных данных не подключён.";

    case TextKey::spread_invalid:
      return "Кнопка повреждена или устарела. Запустите /scan заново.";

    case TextKey::spread_not_found:
      return "Ставка не найдена — возможно, снимок уже удалён. Запустите /scan заново.";

    case TextKey::spread_stale:
      return "Связка устарела: рынок уже обновился. Запустите /scan заново.";

    case TextKey::spread_disabled:
      return "Источник рыночных данных отключён администратором. Детали связки недоступны.";

    case TextKey::spread_no_volume:
      return "По этим ставкам нет общего объёма: лимиты покупки и продажи не пересекаются.";

    case TextKey::scan_invalid:
      return "Кнопка устарела или повреждена. Запустите /scan заново.";

    case TextKey::scan_filter_unknown:
      return "Фильтр устарел: такого способа оплаты нет в текущем снимке. Запустите /scan заново.";

    case TextKey::scan_filter_no_data:
      return "Связок с этим способом оплаты нет: подходящих пар по лимитам и объёму не нашлось. "
             "Попробуйте другой фильтр или запустите /scan позже.";

    case TextKey::btn_details:
      return "Детали";

    case TextKey::btn_all_payments:
      return "Все";

    // /risk
    case TextKey::risk_header:
      return "Риск по ставке #{}:";

    case TextKey::risk_not_found:
      return "Ставка не найдена. Проверьте id (можно взять из /scan).";

    case TextKey::risk_stale:
      return "Ставка устарела — снимок уже обновлён. Запустите /scan заново.";

    case TextKey::risk_unavailable:
      return "Риск-модуль недоступен. Попробуйте позже.";

    case TextKey::risk_score_line:
      return "Риск: {}/100";

    case TextKey::risk_factors_header:
      return "Факторы:";

    case TextKey::risk_factor_rating:
      return "• рейтинг {} → +{}";

    case TextKey::risk_factor_orders:
      return "• завершённых ордеров {} → +{}";

    case TextKey::risk_factor_age:
      return "• возраст аккаунта {} дн → +{}";

    case TextKey::risk_factor_kind:
      return "• способ оплаты {} → +{}";

    case TextKey::risk_blacklist_hit:
      return "• способ оплаты в одобренном чёрном списке → +20";

    case TextKey::risk_checklist:
      return "Чек-лист безопасной сделки:\n"
             "1. Сверьте рейтинг и число сделок контрагента в карточке ставки; низкий рейтинг или "
             "мало сделок — повод отказаться.\n"
             "2. Проверьте, что способ оплаты, банк и реквизиты совпадают с условиями ордера.\n"
             "3. Не уходите в сторонние мессенджеры: переписка и подтверждения — только в чате "
             "площадки.\n"
             "4. Не переводите деньги на счёт третьего лица и не платите по ссылкам из чата.\n"
             "5. Не подтверждайте получение или выпуск актива до фактического поступления "
             "средств.\n"
             "6. Не сообщайте коды из SMS/2FA и пароли — сотрудник площадки их не спрашивает.\n"
             "7. При давлении и спешке («подтвердите сейчас же») остановите сделку и обратитесь "
             "в поддержку площадки; сохраните номер ордера, скриншоты и реквизиты.";

    case TextKey::risk_disclaimer:
      return "Риск-скор — эвристика на основе открытых данных ставки, не юридическая "
             "консультация и не гарантия безопасности сделки. Решение о сделке принимаете вы.";

    // /spread
    case TextKey::spread_risk_line:
      return "Риск покупки: {}/100; Риск продажи: {}/100";

    case TextKey::spread_risk_more:
      return "Подробнее: /risk {} и /risk {}";

    // /blacklist
    case TextKey::bl_added:
      return "Добавлено в чёрный список (id {}). Запись ждёт модерации.";

    case TextKey::bl_add_consent_required:
      return "Чтобы добавлять записи в чёрный список, нужно согласие с условиями. Нажмите /start "
             "и подтвердите согласие.";

    case TextKey::bl_add_invalid_code:
      return "Некорректный код способа оплаты: допустимы [a-z0-9_] от 1 до 16 символов.";

    case TextKey::bl_add_duplicate:
      return "Такая запись у вас уже есть.";

    case TextKey::bl_list_empty:
      return "Ваш чёрный список пуст.";

    case TextKey::bl_list_header:
      return "Ваши записи в чёрном списке:";

    case TextKey::bl_list_item:
      return "#{} [{}] {} {}";

    case TextKey::bl_removed:
      return "Запись #{} удалена.";

    case TextKey::bl_remove_forbidden:
      return "Нельзя удалить чужую запись.";

    case TextKey::bl_remove_not_found:
      return "Запись не найдена.";

    case TextKey::bl_remove_consent_required:
      return "Для удаления нужно согласие с условиями. Нажмите /start.";

    case TextKey::bl_usage:
      return "Использование:\n"
             "/blacklist add <код> [причина]\n"
             "/blacklist list\n"
             "/blacklist remove <id>";

    // /admin blacklist
    case TextKey::admin_bl_forbidden:
      return "Команда доступна только админам и модераторам.";

    case TextKey::admin_bl_pending_empty:
      return "Очередь модерации пуста.";

    case TextKey::admin_bl_pending_header:
      return "Ожидают модерации:";

    case TextKey::admin_bl_pending_item:
      return "#{} {} (от {}, причина: {})";

    case TextKey::admin_bl_approved:
      return "Запись #{} одобрена.";

    case TextKey::admin_bl_rejected:
      return "Запись #{} отклонена.";

    case TextKey::admin_bl_not_found:
      return "Запись не найдена.";

    case TextKey::admin_bl_usage:
      return "Использование:\n"
             "/admin blacklist pending\n"
             "/admin blacklist approve <id>\n"
             "/admin blacklist reject <id>";
  }

  return "Ошибка локализации.";
}

std::string_view tr(TextKey key, std::string_view locale) noexcept {
  // На MVP словарь один. Сигнатура уже готова к появлению en.
  (void)locale;
  return tr(key);
}

std::string_view payment_method_label(std::string_view code) noexcept {
  if (code == "sber") return "Сбербанк";
  if (code == "tinkoff") return "Т-Банк";
  if (code == "sbp") return "СБП";
  if (code == "cash") return "Наличные";
  return code;
}

}  // namespace p2p::app
