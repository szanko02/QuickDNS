<div align="center">

<img src="res/app_logo.png" width="128" height="128" alt="QuickDNS Logo" />

# QuickDNS

**Быстрый и нативный переключатель DNS для Windows.**  
*Fast, lightweight and native Windows DNS switcher with instant presets, dark mode & tray support.*

[![GitHub Release](https://img.shields.io/github/v/release/szanko02/QuickDNS?style=for-the-badge&logo=github&color=0078D4)](https://github.com/szanko02/QuickDNS/releases/latest)
[![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D6?style=for-the-badge&logo=windows)](https://github.com/szanko02/QuickDNS)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=for-the-badge&logo=c%2B%2B)](https://github.com/szanko02/QuickDNS)
[![Architecture](https://img.shields.io/badge/Arch-x64%20Native-informational?style=for-the-badge)](https://github.com/szanko02/QuickDNS)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg?style=for-the-badge)](LICENSE)

<br/>

### [Скачать релиз v2.4.0 (Portable ZIP / EXE)](https://github.com/szanko02/QuickDNS/releases/latest)
> Не требует установки. Скачайте архив или файл `QuickDNS.exe` и запустите.

</div>

---

## Назначение

В стандартном интерфейсе Windows для смены DNS необходимо открывать цепочку системных меню: «Параметры» -> «Сеть и Интернет» -> «Свойства адаптера» -> «IP версии 4» -> вручную вводить адреса -> подтверждать изменения -> выполнять очистку кэша через командную строку.

QuickDNS автоматизирует этот процесс:
1. Выберите сетевой адаптер и нужный профиль DNS (Comss.one, GeoHide, Без межаў, Zapret, Cloudflare и др.).
2. Нажмите **«Применить DNS в 1 клик»** — настройки применятся мгновенно, а кэш DNS будет очищен.

---

## Возможности

* **Смена DNS в один клик:** Мгновенное применение IPv4/IPv6 настроек к активному сетевому адаптеру (Ethernet / Wi-Fi) через Windows IP Helper API (`SetInterfaceDnsSettings`) без перезагрузки системы и с автоматической очисткой кэша резолвера (`DnsFlushResolverCache`).
* **Проверка доступности ИИ-сервисов.** QuickDNS проверяет страницы и загрузку скриптов ChatGPT, Claude, Gemini и Copilot через каждый профиль с основным IPv4-адресом, кроме DHCP. Системные настройки DNS во время проверки сохраняются. [Как читать результаты](#проверка-сайтов-ии)
* **Каталог SmartDNS с автообновлением IP и DoH:** Встроенное окно с карточками провайдеров, категориями разблокируемых сервисов (нейросети, стриминги, рабочие платформы), поиском в реальном времени, верификатором рабочих IP-нод и проверкой RFC 8484 DoH.
* **Пул альтернативных IP-адресов (`ip_pool`):** Выбор резервных и региональных IP-адресов внутри каждого профиля в один клик с автоматическим продвижением самых быстрых рабочих серверов.
* **Поддержка DNS over HTTPS (DoH):** Настройка и валидация шаблонов DoH (`DohInterfaceSettings` / `DohProfileSettings` для Ethernet и Wi-Fi в Windows 10/11) с редактируемыми и копируемыми полями адресов.
* **Интерактивный DNS Benchmark и мониторинг пинга:** Многопоточный замер задержки всех серверов (UDP/53 с автоматическим переключением на DoH HTTP/2 для шифрованных провайдеров) с фильтрацией `[SmartDNS]`, выбором целевых доменов, непрерывным тестированием и sparkline-графиком стабильности отклика в реальном времени.
* **Предустановленные и пользовательские профили:** 19 готовых пресетов (Comss.one, GeoHide RU/EU/US, Без межаў, Без межаў РФ, Zapret, Malw.link, Astracat, Mafioznik, Shecan, Control D, Akile, DNS-AI (DoH), Cloudflare, Google, Quad9, AdGuard, DHCP), а также добавление и удаление собственных профилей.
* **Уведомления.** Нажмите на колокольчик рядом с кнопкой темы или снимите галочку «Показывать уведомления» в меню значка QuickDNS в трее. Перечёркнутый колокольчик означает, что уведомления отключены. Выбор сохраняется после перезапуска. Ошибки и запросы подтверждения по-прежнему отображаются.
* **Работа в системном трее и быстрый доступ к сети Windows:** Сворачивание в область уведомлений, переключение DNS по правому клику без открытия главного окна и прямая кнопка вызова системных параметров сети Windows.
* **Адаптивный Fluent-интерфейс (Dark / Light):** Плавное масштабирование под High-DPI (`PerMonitorV2`), рендеринг GDI+ со сглаживанием, переключение темной и светлой темы с адаптацией заголовка DWM и микроанимациями элементов управления.
* **Безопасное автообновление и автономность:** Нативный C++20 и Win32 API со статической линковкой C++ Runtime (исполняемый файл ~1.3 МБ, потребление ~8 МБ RAM в фоне) и проверкой обновлений по SHA-256 через Windows BCrypt API.

---

## Проверка сайтов ИИ

Откройте «Доступность сервисов ИИ». Для каждого сайта QuickDNS запрашивает IPv4-адрес у основного DNS, при необходимости пробует резервный адрес и затем настроенный зашифрованный DNS. Метка «резерв» или «DoH/TLS» означает, что такой способ понадобился хотя бы для одного запроса. Для Copilot программа отдельно проверяет переход с copilot.microsoft.com на copilot.com.

Если QuickDNS распознал страницу, он ищет в ней ссылку на один из скриптов приложения и запрашивает его через тот же профиль. Для проверки достаточно первых 4 КБ ответа. Программа проверяет тип и содержимое ответа, не исполняет скрипт, не входит в аккаунт и не отправляет сообщения. **Генерация текста и доступ конкретного аккаунта остаются непроверенными.**

- **Зелёный, время в миллисекундах** — страница и начало скрипта получены с первой попытки. Время измеряется от подключения до первого байта конечной страницы, без DNS и загрузки скрипта.
- **Жёлтый, «Антибот»** — сайт запросил проверку браузера. Например, Claude при этом может работать в вашем браузере.
- **«Только сайт»** — страница открылась, но в полученном фрагменте нет подходящей ссылки. **«DNS скрипта»** или **«Сбой скрипта»** указывают на проблему при загрузке файла. **«Нестабильно»** означает, что страница ответила со второй попытки. При обрыве связи QuickDNS пробует другой IP из ответа DNS или запрашивает его у резервного сервера профиля. Если другого адреса нет, повторяет запрос по исходному IP.
- **«Тайм-аут»** — сайт не ответил вовремя. Это жёлтый результат, доступ остался неподтверждённым.
- **HTTP 403, редирект, неясно, неполный** — данных для вывода недостаточно. Эти результаты тоже отмечены жёлтым.
- **Красный, «Геоблок»** — сервис явно сообщил о региональном ограничении. Страна внешнего IP отображается для справки. **«Сбой DNS», «Сбой TLS», «Нет HTTP»** указывают на этап сбоя соединения.

Выше располагаются профили с большим числом зелёных отметок. При равном счёте выигрывает меньшее среднее время ответа по открывшимся сайтам. После проверки программа выделяет лучший результат, если вы ещё не выбрали строку вручную. В этом окне можно применить только проверенный профиль с результатом от 1/4. Для ручного выбора любого профиля используйте главное окно.

---

## Предустановленные профили DNS

| Профиль | Тип | Основной DNS (IPv4) | Дополнительный DNS (IPv4) | DNS over HTTPS (DoH) URL | Официальный сайт | Разблокируемые сервисы |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Comss.one DNS** | `[SmartDNS]` | `83.220.169.155` | `212.109.195.93` | `https://dns.comss.one/dns-query` | [dns.comss.one](https://dns.comss.one/) | ChatGPT, Copilot, Claude, Spotify, Canva, Notion, Instagram, Twitter/X |
| **GeoHide DNS** | `[SmartDNS]` | `193.233.112.67` | `193.233.112.88` | `https://dns.geohide.ru/dns-query` | [geohide.ru](https://geohide.ru/) | ChatGPT, Claude, Gemini, Grok, Cursor, DeepL, Spotify, Notion, Canva, Autodesk |
| **GeoHide EU (Европа)** | `[SmartDNS]` | `45.13.237.213` | `5.175.161.3` | `https://eu.geohide.ru/dns-query` | [geohide.ru](https://geohide.ru/) | Европейские ноды: ChatGPT, Claude, Gemini, Grok, Deezer, Spotify, Canva, Notion, JetBrains |
| **GeoHide US (США)** | `[SmartDNS]` | `192.255.159.241` | `192.3.233.253` | `https://us.geohide.ru/dns-query` | [geohide.ru](https://geohide.ru/) | Серверы США: ChatGPT, Claude, Gemini, Copilot, Grok, Spotify, Netflix US, Notion |
| **Без межаў DNS** | `[SmartDNS]` | `181.215.40.49` | `143.20.64.55` | `https://dns.bezmezhau.com/dns-query` | [bezmezhau.com](https://bezmezhau.com/) | ChatGPT, YouTube, Discord, Spotify, Twitter/X, Instagram, Reddit, TikTok |
| **Без межаў DNS (РФ)** | `[SmartDNS]` | `185.236.10.189` | `31.58.216.201` | `https://sync.bezmezhau.com/dns-query` | [bezmezhau.com](https://bezmezhau.com/) | Выделенный сервер для РФ: ChatGPT, YouTube, Discord, Spotify, Twitter/X, Instagram, Reddit, TikTok |
| **Zapret DNS** | `[SmartDNS]` | `83.217.211.149` | — | `https://dns.zapret.moe/dns-query` | [zapret.moe](https://zapret.moe/) | Discord, YouTube, ChatGPT, Claude, Instagram, Twitter/X, RuTracker |
| **Malw.link DNS** | `[SmartDNS]` | `179.254.166.171` | `164.5.224.81` | `https://dns.malw.link/dns-query` | [info.dns.malw.link](https://info.dns.malw.link/) | ChatGPT, Gemini, Spotify, Discord, Instagram, Twitter/X, Notion, Canva |
| **Astracat DNS** | `[SmartDNS]` | `135.106.217.200` | `185.139.69.24` | `https://dns.astracat.ru/dns-query` | [astracat.ru](https://astracat.ru/) | ChatGPT, Claude, Discord, YouTube, Spotify, Twitter/X, Instagram, Notion |
| **Mafioznik DNS** | `[SmartDNS]` | `103.27.157.38` | `103.27.157.100` | `https://dns.mafioznik.xyz/dns-query` | [dns.mafioznik.xyz](https://dns.mafioznik.xyz/) | ChatGPT, Discord, YouTube, Steam, Spotify, Instagram, Twitter/X |
| **Shecan DNS** | `[SmartDNS]` | `178.22.122.100` | `185.51.200.2` | `https://free.shecan.ir/dns-query` | [shecan.ir](https://shecan.ir/) | Антисанкционный: Docker Hub, Android Dev, Oracle, NVIDIA, Gradle, Google Services, AMD |
| **Control D (ControlID)** | `[SmartDNS]` | `76.76.2.0` | `76.76.10.0` | `https://freedns.controld.com/p0` | [controld.com](https://controld.com/) | Anycast SmartDNS от Windscribe: ChatGPT, Claude, стриминги, защита от трекеров и фишинга |
| **Akile DNS (AKDNS)** | `[SmartDNS]` | `66.66.66.66` | `108.160.138.51` | `https://dns.akile.ai/dns-query` | [dns.akile.ai](https://dns.akile.ai/) | Разблокировка стримингов: Netflix, Disney+, YouTube, ChatGPT, Spotify, TikTok |
| **DNS-AI (DoH)** | `[SmartDNS]` | `194.87.196.13` | `45.151.102.219` | `https://dns.dns-ai.ru/dns-query` | [dns-ai.ru](https://dns-ai.ru/) | Шифрованный DoH (Win11+): ChatGPT, OpenAI, Claude, Gemini, AI Studio, Copilot, Grok, Cursor + AdBlock |
| **Cloudflare (1.1.1.1)** | Публичный | `1.1.1.1` | `1.0.0.1` | `https://cloudflare-dns.com/dns-query` | [1.1.1.1](https://1.1.1.1/) | Высокая скорость отклика и повышенная приватность |
| **Google Public DNS** | Публичный | `8.8.8.8` | `8.8.4.4` | `https://dns.google/dns-query` | [developers.google.com](https://developers.google.com/speed/public-dns) | Общедоступный стабильный глобальный DNS-резолвер |
| **Quad9 DNS** | Безопасность | `9.9.9.9` | `149.112.112.112` | `https://dns.quad9.net/dns-query` | [quad9.net](https://quad9.net/) | Блокировка вредоносных и фишинговых ресурсов |
| **AdGuard DNS** | Фильтрация | `94.140.14.14` | `94.140.15.15` | `https://dns.adguard-dns.com/dns-query` | [adguard-dns.io](https://adguard-dns.io/) | Фильтрация рекламы и счетчиков аналитики |
| **Автоматически (DHCP)** | Системный | *Авто* | *Авто* | — | — | Сброс параметров на стандартный DNS роутера или провайдера |

> **Предупреждение о приватности при использовании SmartDNS:**  
> При выборе стороннего SmartDNS весь ваш незашифрованный DNS-трафик (список посещаемых доменов) становится виден оператору этого сервиса. Используйте только те профили, операторам которых вы доверяете.

---

## Инструкция по использованию

1. Скачайте [`QuickDNS.exe`](https://github.com/szanko02/QuickDNS/releases/latest) или архив `QuickDNS-v2.4.0-Portable.zip` со страницы последнего релиза.
2. Запустите **`QuickDNS.exe`** (при запуске подтвердите стандартный запрос UAC для доступа к сетевым параметрам).
3. Программа автоматически определит ваш активный адаптер (Wi-Fi или Ethernet).
4. Выберите нужный DNS-профиль из выпадающего списка (при необходимости выберите альтернативную ноду из пула IP).
5. Нажмите кнопку **«Применить DNS в 1 клик»** — настройки применятся мгновенно.
6. Для быстрого переключения сверните программу в трей: кликните правой кнопкой мыши по значку возле часов и выберите нужный сервер.

---

## Вопросы и ответы (FAQ)

<details>
<summary><b>Нужно ли устанавливать дополнительные библиотеки (.NET, Visual C++ Redistributable)?</b></summary>
Нет. QuickDNS скомпилирован со статической линковкой C++ Runtime (UCRT). В системе не требуется наличие сторонних библиотек или сред выполнения.
</details>

<details>
<summary><b>Зачем программе требуются права Администратора?</b></summary>
Изменение системных параметров сетевых адаптеров в Windows является привилегированной операцией. Без прав Администратора операционная система блокирует вызовы API настройки сетевых интерфейсов. В исполняемый файл встроен манифест <code>requireAdministrator</code>, поэтому запрос UAC появляется автоматически при запуске.
</details>

<details>
<summary><b>Где сохраняются добавленные профили?</b></summary>
Пользовательские профили сохраняются в системной директории пользователя в формате JSON:<br/>
<code>%APPDATA%\QuickDNS\profiles.json</code><br/>
Файл создается автоматически и синхронизируется в потокобезопасном атомарном режиме.
</details>

<details>
<summary><b>Как вернуть настройки DNS по умолчанию?</b></summary>
Выберите профиль <b>«Автоматически (DHCP)»</b> и нажмите «Применить DNS в 1 клик». Программа переведет адаптер в автоматический режим получения DNS от вашего роутера или провайдера.
</details>

<details>
<summary><b>Как проверяется целостность и безопасность при автообновлении?</b></summary>
Обновления скачиваются исключительно по HTTPS с официальных доменов GitHub с проверкой сертификатов TLS и целевых редиректов. Перед заменой исполняемого файла программа загружает файл <code>QuickDNS.exe.sha256</code> из релиза и сверяет контрольную сумму через Windows BCrypt API. При несовпадении хэша или отсутствии файла подписи обновление блокируется.
</details>

---

## Архитектура и стек технологий

* **Язык разработки:** C++20 (Win32 API, STL).
* **Сетевые интерфейсы:** Windows **IP Helper API** (`GetAdaptersAddresses`, `SetInterfaceDnsSettings` для Windows 10 1809+ / Windows 11 с fallback на `netsh` и реестр), прямой RFC 1035 UDP резолвер и клиент TLS **Schannel / SSPI**.
* **Очистка кэша:** Windows **DNS API** (`DnsFlushResolverCache` из `dnsapi.dll`).
* **Графика и стиль:** Windows **DWM API** (`DwmSetWindowAttribute`), **GDI+** с субпиксельным сглаживанием (`SmoothingModeAntiAlias`), **Common Controls v6**, `PerMonitorV2` DPI.
* **Хранилище настроек:** JSON в `%APPDATA%\QuickDNS\profiles.json` (`nlohmann/json`, потокобезопасная атомарная запись UTF-8).
* **Система сборки:** CMake 3.20+ (MSVC / Clang / MinGW) и автономный скрипт `build.bat` (LLVM-MinGW / MSYS2).

---

## Структура проекта

```
QuickDNS/
├── .github/
│   └── workflows/
│       └── build.yml                  # CI/CD сборка, CTest и публикация релизов
├── include/
│   ├── ai_http.h                      # Оценка HTTP-ответов сайтов ИИ
│   ├── ai_checker.h                   # Движок проверки доступности ИИ (ChatGPT, Claude, Gemini, Copilot)
│   ├── app_updater.h                  # Защищенная загрузка и проверка SHA-256 обновлений
│   ├── background_tasks.h             # Пул фоновых потоков с контролируемым завершением
│   ├── config_manager.h               # Управление профилями, пулами IP и JSON-персистентность
│   ├── dialog_add_profile.h           # Модальное окно добавления пользовательских DNS-профилей
│   ├── dialog_ai_check.h              # Модальное окно проверки доступности ИИ-сервисов
│   ├── dialog_benchmark.h             # Диалог многопоточного тестирования скорости DNS
│   ├── dialog_smartdns.h              # Каталог SmartDNS и автообновления рабочих нод
│   ├── dns_benchmark.h                # Движок замера задержки серверов
│   ├── dns_manager.h                  # Сетевое ядро, Win32 IPHlpApi, DoH и сброс кэша
│   ├── encoding_utils.h               # Безопасное преобразование UTF-8 <-> UTF-16
│   ├── resource.h                     # Идентификаторы ресурсов и контролов
│   ├── smartdns_verifier.h            # Верификация SmartDNS-нод и RFC 8484 DoH
│   ├── ui_main.h                      # Архитектура главного окна и системного трея
│   ├── ui_palette.h                   # Цветовая палитра темной и светлой тем
│   └── winsock_init.h                 # Потокобезопасная инициализация Winsock
├── res/
│   ├── app.manifest                   # Манифест UAC requireAdministrator + PerMonitorV2 DPI
│   ├── app_icon.ico                   # Иконка приложения (16x16 - 256x256)
│   ├── app_logo.png                   # Прозрачный логотип приложения
│   ├── default_profiles.json          # Эталонные предустановленные профили DNS
│   ├── diag_icon.ico                  # Иконка диагностических утилит
│   ├── resource.rc                    # Ресурсы главного приложения
│   └── resource_diag.rc               # Ресурсы диагностических тестов
├── scripts/
│   ├── make_icons.ps1                 # Генерация мультиразмерных .ico из PNG/JPG
│   └── package_release.ps1            # Сборка и валидация Portable ZIP архива релиза
├── src/
│   ├── ai_checker.cpp                 # Прямой UDP DNS-резолв (RFC 1035) и TLS/HTTPS Schannel пробинг
│   ├── app_updater.cpp                # Обновление через GitHub API, валидация URL и BCrypt SHA-256
│   ├── config_manager.cpp             # Реализация JSON-хранилища, миграции и встроенных пресетов
│   ├── dialog_add_profile.cpp         # Реализация модального диалога добавления профиля
│   ├── dialog_ai_check.cpp            # Графический интерфейс проверки доступности ИИ
│   ├── dialog_benchmark.cpp           # Реализация окна тестирования скорости DNS
│   ├── dialog_smartdns.cpp            # Реализация каталога SmartDNS с поиском и карточками
│   ├── dns_benchmark.cpp              # Реализация многопоточного движка бенчмарка
│   ├── dns_manager.cpp                # Системные сетевые вызовы Windows и настройка DoH
│   ├── main.cpp                       # Точка входа wWinMain, single-instance, GDI+ и COM
│   ├── smartdns_verifier.cpp          # DNS wireformat запросы, парсинг и HTTP DoH проверка
│   └── ui_main.cpp                    # Главное окно, трей, sparkline-мониторинг
├── tests/
│   ├── fixtures/
│   │   └── profiles_v201.json         # Фикстура миграции конфигурации v2.0.1
│   ├── test_ai_checker.cpp            # Модульные тесты парсинга DNS wireformat и агрегации ИИ
│   ├── test_benchmark.cpp             # Тесты санитизации доменов и движка бенчмарка
│   ├── test_config.cpp                # Тесты конфигураций, миграции и четности пресетов
│   ├── test_dns.cpp                   # Тесты валидации IPv4/IPv6/DoH и сетевых адаптеров
│   ├── test_smartdns_verifier.cpp     # Тесты верификатора SmartDNS и пула лучших IP
│   └── test_updater.cpp               # Тесты SemVer, URL allowlist и SHA-256 BCrypt
├── third_party/
│   └── nlohmann/
│       └── json.hpp                   # Библиотека сериализации JSON
├── tools/                             # Утилиты генерации графических ассетов
├── build.bat                          # Автономная сборка через LLVM-MinGW / MSYS2
├── CMakeLists.txt                     # Конфигурация сборки CMake и тестов CTest
├── LICENSE                            # Лицензия MIT
├── README.md                          # Основная документация проекта
├── README.txt                         # Краткая справка для Portable-архива
└── RELEASE_NOTES.md                   # Примечания к текущему релизу (EN / RU)
```

---

## Сборка из исходников

### Вариант 1: Сборка и запуск тестов через CMake (Visual Studio 2022)
```cmd
git clone https://github.com/szanko02/QuickDNS.git
cd QuickDNS
cmake -B build -S . -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure -LE network
```

### Вариант 2: Быстрая сборка через `build.bat` (LLVM-MinGW / MSYS2)
```cmd
git clone https://github.com/szanko02/QuickDNS.git
cd QuickDNS
build.bat
```
*Скрипт скомпилирует ресурсы, сетевое ядро, GUI, модульные тесты и создаст готовый `QuickDNS.exe`.*

---

## Права доступа (UAC)

Смена DNS в операционных системах семейства Windows затрагивает общесистемные параметры сетевых адаптеров. В исполняемый файл встроен манифест `requireAdministrator`, поэтому Windows автоматически запрашивает подтверждение запуска с повышенными правами.

---

## Лицензия

Проект распространяется под лицензией **[MIT](LICENSE)**.  
Автор: **Stanislav (sweety)**.  
Вы можете свободно использовать, модифицировать и распространять его.
