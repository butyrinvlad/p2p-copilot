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
             "/scan [код оплаты] — лучшие связки по текущему снимку\n"
             "/risk <offer_id> — риск-скор ставки\n"
             "/blacklist add <код> [причина] | list | remove <id> — чёрный список\n"
             "/journal add | list [period] | stats [period] | export — журнал сделок\n"
             "/alerts set | list | off [id] | remove <id> — правила алертов\n"
             "/admin blacklist pending | approve <id> | reject <id> — модерация\n"
             "\n"
             "Периоды: today | week | month | all (UTC, по умолчанию month).";

    case TextKey::unknown_command:
      return "Не знаю такую команду. /help — список доступных.";

    case TextKey::menu_stub:
      return "Меню готово.\n"
             "\n"
             "Доступно: /scan — связки, /risk — риск, /journal — журнал сделок, "
             "/alerts — правила, /blacklist — чёрный список.\n"
             "/help — подробная справка. Расчёты носят информационный характер и не "
             "гарантируют доход.";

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

    // /journal (этап 4b)
    case TextKey::journal_usage:
      return "Журнал сделок:\n"
             "/journal add — добавить сделку\n"
             "/journal list [today|week|month|all] — список\n"
             "/journal stats [today|week|month|all] — статистика\n"
             "/journal export — скачать CSV\n"
             "Периоды считаются по UTC; по умолчанию — месяц.";

    case TextKey::journal_add_started:
      return "Новая сделка. Введите площадку (например, mock или mock→binance).";

    case TextKey::journal_add_ask_platform:
      return "Площадка? Код [a-z0-9_] до 32 символов или маршрут вида mock→binance.";

    case TextKey::journal_add_ask_asset:
      return "Актив? Например, USDT.";

    case TextKey::journal_add_ask_fiat:
      return "Фиат? Например, RUB.";

    case TextKey::journal_add_ask_buy_price:
      return "Цена покупки в {}? Например, 90.18.";

    case TextKey::journal_add_ask_sell_price:
      return "Цена продажи в {}? Например, 92.50.";

    case TextKey::journal_add_ask_volume:
      return "Объём в {}? Например, 100.";

    case TextKey::journal_add_ask_fees:
      return "Издержки в {}? Введите 0, если их нет.";

    case TextKey::journal_add_ask_payment_method:
      return "Способ оплаты? Код [a-z0-9_] (например, sber) или нажмите «Пропустить».";

    case TextKey::journal_add_ask_notes:
      return "Заметка? До 500 символов или нажмите «Пропустить».";

    case TextKey::journal_add_confirm_prompt:
      return "Проверьте сделку и подтвердите сохранение.";

    case TextKey::journal_add_invalid_platform:
      return "Некорректная площадка: код [a-z0-9_] до 32 символов или маршрут из двух "
             "кодов через →. Повторите ввод.";

    case TextKey::journal_add_invalid_asset:
      return "Некорректный актив: буквы и цифры, 2–16 символов (например, USDT). Повторите ввод.";

    case TextKey::journal_add_invalid_fiat:
      return "Некорректный фиат: буквы и цифры, 2–16 символов (например, RUB). Повторите ввод.";

    case TextKey::journal_add_invalid_price:
      return "Некорректная цена: положительное число не более 8 знаков после запятой. "
             "Повторите ввод.";

    case TextKey::journal_add_invalid_volume:
      return "Некорректный объём: положительное число не более 8 знаков после запятой. "
             "Повторите ввод.";

    case TextKey::journal_add_invalid_fees:
      return "Некорректные издержки: неотрицательное число не более 8 знаков после запятой. "
             "Повторите ввод.";

    case TextKey::journal_add_invalid_payment_method:
      return "Некорректный способ оплаты: [a-z0-9_] до 16 символов. Повторите ввод или нажмите "
             "«Пропустить».";

    case TextKey::journal_add_invalid_notes:
      return "Заметка слишком длинная: до 500 символов. Повторите ввод или нажмите «Пропустить».";

    case TextKey::journal_add_confirm_line:
      return "Площадка: {}\n"
             "Актив/фиат: {}/{}\n"
             "Покупка: {} {}\n"
             "Продажа: {} {}\n"
             "Объём: {} {}\n"
             "Издержки: {} {}\n"
             "Способ оплаты: {}\n"
             "Заметка: {}";

    case TextKey::journal_add_saved:
      return "Сделка #{} сохранена.";

    case TextKey::journal_add_failed:
      return "Не удалось сохранить сделку. Попробуйте позже.";

    case TextKey::journal_add_consent_required:
      return "Чтобы вести журнал сделок, нужно согласие с условиями. Нажмите /start и подтвердите "
             "согласие.";

    case TextKey::journal_add_spread_stale:
      return "Ставка не найдена или устарела — запустите /scan заново.";

    case TextKey::journal_add_spread_not_a_pair:
      return "Эти ставки не образуют связку «покупка → продажа» с общим активом и фиатом.";

    case TextKey::journal_list_header:
      return "Журнал сделок ({}):";

    case TextKey::journal_list_empty:
      return "Журнал пуст.";

    case TextKey::journal_list_item:
      return "#{} {} {} {}/{} {} ({}%)";

    case TextKey::journal_list_page_info:
      return "Страница {} из {} (всего {})";

    case TextKey::journal_stats_header:
      return "Статистика журнала ({}):";

    case TextKey::journal_stats_empty:
      return "За выбранный период сделок нет.";

    case TextKey::journal_stats_line:
      return "Итог: {} {} · сделок: {} · средняя доходность: {}%";

    case TextKey::journal_stats_top_worst:
      return "Худшие 3 сделки:";

    case TextKey::journal_stats_top_best:
      return "Лучшие 3 сделки:";

    case TextKey::journal_stats_by_platform:
      return "По площадкам:";

    case TextKey::journal_stats_by_method:
      return "По способам оплаты:";

    case TextKey::journal_export_empty:
      return "Журнал пуст — экспортировать нечего.";

    case TextKey::journal_export_caption:
      return "Журнал сделок: {} записей.";

    case TextKey::journal_export_warning:
      return "Журнал большой (>10000 записей), файл может открываться в Excel медленно.";

    case TextKey::journal_btn_period_today:
      return "Сегодня";

    case TextKey::journal_btn_period_week:
      return "Неделя";

    case TextKey::journal_btn_period_month:
      return "Месяц";

    case TextKey::journal_btn_period_all:
      return "Всё";

    case TextKey::journal_btn_prev:
      return "← Пред";

    case TextKey::journal_btn_next:
      return "След →";

    case TextKey::journal_btn_export:
      return "Экспорт CSV";

    case TextKey::journal_btn_stats:
      return "Статистика";

    case TextKey::journal_btn_add:
      return "В журнал";

    case TextKey::journal_btn_skip:
      return "Пропустить";

    case TextKey::journal_btn_keep:
      return "Оставить";

    case TextKey::journal_confirm_yes:
      return "Сохранить";

    case TextKey::journal_confirm_no:
      return "Не сохранять";

    case TextKey::journal_confirm_cancel:
      return "Отмена";

    case TextKey::journal_cancel_done:
      return "Добавление сделки отменено.";

    case TextKey::journal_unavailable:
      return "Журнал сделок сейчас недоступен. Попробуйте позже.";

    case TextKey::journal_add_ask_confirm:
      return "Подтвердите сохранение сделки кнопками ниже.";

    case TextKey::journal_add_expired:
      return "Черновик сделки устарел или не найден. Начните заново: /journal add.";

    case TextKey::journal_add_payment_prefilled:
      return "Из ставки: {}";

    case TextKey::journal_stats_top_item:
      return "#{}: {} {}";

    case TextKey::journal_stats_platform_item:
      return "{}: {} сделок · {} {}";

    case TextKey::journal_stats_method_item:
      return "{}: {} сделок · {} {}";

    // /alerts (этап 5b)
    case TextKey::alert_usage:
      return "Алерты:\n"
             "/alerts set — создать правило\n"
             "/alerts list — список правил\n"
             "/alerts off [id] — выключить все или одно правило\n"
             "/alerts remove <id> — удалить правило";

    case TextKey::alert_set_ask_min_net_profit:
      return "Мин. чистая прибыль в RUB (например 10.5) или нажмите «Пропустить».";

    case TextKey::alert_set_ask_max_risk:
      return "Макс. риск 0–100 или нажмите «Пропустить».";

    case TextKey::alert_set_ask_assets:
      return "Активы через запятую (например USDT) или нажмите «Пропустить».";

    case TextKey::alert_set_ask_fiats:
      return "Фиаты через запятую (например RUB) или нажмите «Пропустить».";

    case TextKey::alert_set_ask_payment_methods:
      return "Способы оплаты через запятую (например sber,tinkoff) или нажмите «Пропустить».";

    case TextKey::alert_set_ask_quiet_hours:
      return "Тихие часы UTC в формате HH:MM-HH:MM (например 22:00-08:00) или нажмите "
             "«Пропустить».";

    case TextKey::alert_set_ask_confirm:
      return "Проверьте правило и подтвердите сохранение.";

    case TextKey::alert_set_invalid_min_net_profit:
      return "Некорректная сумма: неотрицательное число в RUB до 8 знаков после запятой. "
             "Повторите ввод или нажмите «Пропустить».";

    case TextKey::alert_set_invalid_max_risk:
      return "Некорректный риск: целое число от 0 до 100. Повторите ввод или нажмите "
             "«Пропустить».";

    case TextKey::alert_set_invalid_assets:
      return "Некорректные активы: коды [A-Z0-9] 2–16 символов через запятую. Повторите ввод "
             "или нажмите «Пропустить».";

    case TextKey::alert_set_invalid_fiats:
      return "Некорректные фиаты: коды [A-Z0-9] 2–16 символов через запятую. Повторите ввод "
             "или нажмите «Пропустить».";

    case TextKey::alert_set_invalid_payment_methods:
      return "Некорректные способы оплаты: коды [a-z0-9_] через запятую. Повторите ввод или "
             "нажмите «Пропустить».";

    case TextKey::alert_set_invalid_quiet_hours:
      return "Некорректные тихие часы: нужен формат HH:MM-HH:MM, начало и конец различаются. "
             "Повторите ввод или нажмите «Пропустить».";

    case TextKey::alert_set_confirm_line:
      return "Мин. прибыль: {} RUB\n"
             "Макс. риск: {}\n"
             "Активы: {}\n"
             "Фиаты: {}\n"
             "Оплата: {}\n"
             "Тихие часы: {}";

    case TextKey::alert_set_saved:
      return "Правило #{} сохранено.";

    case TextKey::alert_set_failed:
      return "Не удалось сохранить правило. Попробуйте позже.";

    case TextKey::alert_set_consent_required:
      return "Чтобы создавать алерты, нужно согласие с условиями. Нажмите /start и подтвердите "
             "согласие.";

    case TextKey::alert_set_expired:
      return "Черновик правила устарел или не найден. Начните заново: /alerts set.";

    case TextKey::alert_cancel_done:
      return "Создание правила отменено.";

    case TextKey::alert_list_header:
      return "Ваши правила алертов:";

    case TextKey::alert_list_empty:
      return "Правил алертов нет. Создайте: /alerts set.";

    case TextKey::alert_list_item:
      return "#{} [{}] прибыль ≥ {}, риск ≤ {}, активы: {}, фиаты: {}, оплата: {}, тихие: {}";

    case TextKey::alert_off_all_done:
      return "Выключено правил: {}.";

    case TextKey::alert_off_one_done:
      return "Правило #{} выключено.";

    case TextKey::alert_off_not_found:
      return "Правило не найдено.";

    case TextKey::alert_remove_done:
      return "Правило #{} удалено.";

    case TextKey::alert_remove_not_found:
      return "Правило не найдено.";

    case TextKey::alert_notification:
      return "Алерт #{}: {} · USDT/RUB\n"
             "Покупка: {} RUB · продажа: {} RUB\n"
             "Чистая прибыль: {} RUB ({}%)\n"
             "Риск: {}";

    case TextKey::alert_button_skip:
      return "Пропустить";

    case TextKey::alert_button_save:
      return "Сохранить";

    case TextKey::alert_button_cancel:
      return "Отмена";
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
