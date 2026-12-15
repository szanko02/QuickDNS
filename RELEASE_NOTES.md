### QuickDNS v2.4.2 - Updated AI SmartDNS Profiles, Dead Profile Cleanup and Default IP Reset

- Added 5 live-verified AI SmartDNS profiles tested for ChatGPT, Claude and Gemini: **Перевал DNS**, **WL DNS (WLRus)**, **WebShift DNS**, **MagicDNS (DoH)** and **Lunemi DNS (DoH)**.
- Updated addresses and DoH templates for 7 active profiles: **GeoHide DNS**, **GeoHide EU**, **GeoHide US**, **Без межаў DNS**, **Без межаў DNS (РФ)**, **DNS-AI (DoH)** (now via `cf.dns-ai.ru`) and **Zapret DNS (DoH)**. **Без межаў DNS (РФ)** and the global profile now use separate IP pools.
- Removed 7 dead or non-AI SmartDNS presets: Comss.one, Malw.link, Astracat, Mafioznik, Shecan, Control D and Akile. Retired presets and stale IPs are cleaned up automatically in your existing `profiles.json`.
- The **«Пул IP»** menu (main window and SmartDNS Catalog) has a new **«По умолчанию (...)»** item. It shows the factory IPs and restores the default primary and secondary addresses and the IP pool in one click.
- The AI checker now ranks profiles without hard geo-blocks ahead of geo-blocked public resolvers when scores are equal.
- The Windows 10 DoH-only warning now covers all profiles marked `(DoH)`.

---

### QuickDNS v2.4.2 — Актуальные SmartDNS для ИИ, очистка нерабочих профилей и сброс IP по умолчанию

- Добавлены 5 проверенных вживую SmartDNS-профилей для ИИ, протестированных на ChatGPT, Claude и Gemini: **Перевал DNS**, **WL DNS (WLRus)**, **WebShift DNS**, **MagicDNS (DoH)** и **Lunemi DNS (DoH)**.
- Обновлены адреса и шаблоны DoH у 7 действующих профилей: **GeoHide DNS**, **GeoHide EU**, **GeoHide US**, **Без межаў DNS**, **Без межаў DNS (РФ)**, **DNS-AI (DoH)** (теперь через `cf.dns-ai.ru`) и **Zapret DNS (DoH)**. У **Без межаў DNS (РФ)** и глобального профиля теперь раздельные пулы IP.
- Удалены 7 нерабочих или не подходящих для ИИ пресетов SmartDNS: Comss.one, Malw.link, Astracat, Mafioznik, Shecan, Control D и Akile. Устаревшие пресеты и старые IP автоматически убираются из вашего `profiles.json`.
- В меню **«Пул IP»** (главное окно и «Каталог SmartDNS») появился пункт **«По умолчанию (...)»**. Он показывает заводские IP и одним щелчком возвращает основной и запасной адреса и пул IP по умолчанию.
- Проверка ИИ при равных баллах ставит профили без жёстких гео-блокировок выше публичных резолверов с гео-блокировками.
- Предупреждение для Windows 10 про только DoH теперь относится ко всем профилям с пометкой `(DoH)`.

[Full Changelog / Все изменения](https://github.com/szanko02/QuickDNS/compare/v2.4.1...v2.4.2)
