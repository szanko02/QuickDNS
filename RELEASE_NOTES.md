### QuickDNS v2.4.0 - Graphite & Glass UI, AI Site Diagnostics and Notification Controls

QuickDNS 2.4.0 adds two interface styles, more precise DNS profile comparisons for AI sites and a quick way to mute notifications.

- **Graphite and Glass.** Switch styles independently of light and dark mode. The main window, profile editor, DNS benchmark, SmartDNS catalog and AI checker share updated layouts, focus indicators and DPI scaling.
- **AI site diagnostics.** QuickDNS checks the public page and samples an application script through the selected DNS profile. It handles large Gemini headers and follows the known Copilot migration to copilot.com. Browser challenges, including those on Claude, appear in amber. A generic HTTP 403 alone no longer implies a regional block.
- **Profile ranking.** Only first-attempt successes count toward the score. Average page response time breaks ties. Partial loads, timeouts and successful retries are shown separately. The check runs without changing Windows DNS, signing in or sending prompts. It cannot verify model generation.
- **Notification controls.** Use the bell next to the theme button or the tray menu to mute QuickDNS notifications. The setting persists across restarts. Error dialogs and confirmation prompts remain visible.

---

### Краткое описание (Русский)

В QuickDNS 2.4.0 можно выбрать стиль интерфейса, точнее сравнить DNS-профили для сайтов ИИ и отключить уведомления.

- **«Графит» и «Стекло».** Оба стиля работают со светлой и тёмной темой. В главном окне, редакторе профилей, тесте DNS, каталоге SmartDNS и проверке ИИ обновлены компоновка, подсветка фокуса и масштабирование.
- **Проверка сайтов ИИ.** QuickDNS запрашивает страницу и начало скрипта приложения через выбранный DNS-профиль. Исправлена обработка больших заголовков Gemini и перехода Copilot на copilot.com. Если Claude запрашивает проверку браузера, появляется жёлтая отметка «Антибот». Для вывода о геоблокировке одного HTTP 403 недостаточно.
- **Рейтинг профилей.** В зачёт идут только успешные проверки с первой попытки. При равном счёте выигрывает профиль с меньшим средним временем ответа страниц. Неполная загрузка, тайм-аут и успех со второй попытки отмечены отдельно. Проверка не меняет DNS Windows, не входит в аккаунт и не отправляет сообщения. Генерация ответов модели остаётся непроверенной.
- **Управление уведомлениями.** Нажмите на колокольчик рядом с кнопкой темы или снимите галочку «Показывать уведомления» в меню трея. Выбор сохраняется после перезапуска. Окна ошибок и запросы подтверждения остаются видимыми.

[Full Changelog / Все изменения](https://github.com/szanko02/QuickDNS/compare/v2.3.1...v2.4.0)
