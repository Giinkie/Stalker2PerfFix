# Правила публикаций и обновлений (`Nexus Mods` и `GitHub`)

> **Зафиксировано:** `2026-12-17` (после релиза `v1.1.0`)
> **Файлы шаблонов:**
> - [`Nexus_Description.txt`](Nexus_Description.txt) — **чистый BBCode** для Nexus Mods (`Mod Details -> Description`). Никаких лишних комментариев: открыл -> `Ctrl+A` -> `Ctrl+C` -> вставил на Nexus Mods.
> - [`GitHub_Description.md`](GitHub_Description.md) — **чистый Markdown** для GitHub (полностью синхронизирован с корневым [`README.md`](../../README.md)).
>
> **Главное правило синхронизации:** `README.md` в корне репозитория должен оставаться **байт-в-байт идентичным** `docs/publishing/GitHub_Description.md`.

---

## Рабочий процесс при каждом новом релизе (`v1.2.0+`)

1. Прогнать все 4 пресета (`Low`, `Medium`, `High`, `Ultra`) на 30-минутных тестах (`Sweep` + `Run`) и зафиксировать результаты в [`docs/STATUS.md`](../STATUS.md).
2. Проверить по таблице ниже, какие секции разрешено менять в текущем релизе.
3. Обновить [`Nexus_Description.txt`](Nexus_Description.txt) и [`GitHub_Description.md`](GitHub_Description.md), затем скопировать `GitHub_Description.md` в [`README.md`](../../README.md) без расхождений.
4. Перегенерировать 12 архивных README из `Nexus_Description.txt` (начиная с **`v1.2.0`**):
   ```powershell
   # Обновить 12 эталонных README в docs\publishing\archive_readmes\
   python tools\generate_archive_readmes.py
   # При сборке ZIP-архивов конкретного релиза можно проставить версию (например v1.2.0):
   # python tools\generate_archive_readmes.py --version 1.2.0 --out <staging_dir>
   ```
5. Перенести содержимое `Nexus_Description.txt` (`Ctrl+A -> Ctrl+C -> Ctrl+V`) в **Mod Details -> Description** на Nexus Mods и при необходимости обновить короткое поле **About this mod** + **Changelog** + **Version**.
6. Запушить `README.md` + `docs/publishing/` на GitHub и опубликовать GitHub Release с архивами.

---

## Многоязычные README для архивов (начиная с `v1.2.0`)

Начиная с версии **`v1.2.0`**, каждый из 4 релизных архивов включает три отдельных текстовых файла с инструкциями конкретно под свою платформу и редакцию: `README.txt` (EN), `README_RU.txt` (RU) и `README_UA.txt` (UA).

| Архив | Папка шаблонов | Включённые разделы |
|---|---|---|
| **Steam DLL** (`version.dll`) | [`archive_readmes/Steam_DLL/`](archive_readmes/Steam_DLL/README.txt) | Краткое описание, установка (`Win64\`, Proton), обновление с любой старой версии, опциональные твики, удаление (`Win64\`), ссылки |
| **Steam ASI** (`Stalker2PerfFix.asi`) | [`archive_readmes/Steam_ASI/`](archive_readmes/Steam_ASI/README.txt) | Краткое описание, установка (OptiScaler / форки / Ultimate ASI Loader + Proton), обновление, опциональные твики, удаление, ссылки |
| **Xbox DLL** (`version.dll`) | [`archive_readmes/Xbox_DLL/`](archive_readmes/Xbox_DLL/README.txt) | Краткое описание, установка (`Content\...\WinGDK\`), обновление с любой старой версии, опциональные твики, удаление (`WinGDK\`), ссылки |
| **Xbox ASI** (`Stalker2PerfFix.asi`) | [`archive_readmes/Xbox_ASI/`](archive_readmes/Xbox_ASI/README.txt) | Краткое описание, установка (OptiScaler / форки / Ultimate ASI Loader для `WinGDK\`), обновление, опциональные твики, удаление, ссылки |

- **Единый источник истины:** генератор [`tools/generate_archive_readmes.py`](../../tools/generate_archive_readmes.py) считывает число активных/opt-in оптимизаций, ссылки, строгое правило визуала и список `Optional Tweaks` напрямую из [`Nexus_Description.txt`](Nexus_Description.txt).
- **Защита от рассинхрона:** если в `Nexus_Description.txt` добавлен новый опциональный твик без RU/UA перевода в `TWEAK_TRANSLATIONS`, скрипт завершится с ошибкой и укажет, какую строку перевести. Команда `python tools\generate_archive_readmes.py --check` проверяет актуальность всех 12 файлов.
- **Существующие архивы `v1.1.0` не пересобираются** — многоязычные `README` впервые войдут в пакеты `v1.2.0`.

---

## Политика редактирования по секциям

| # | Секция | Где есть | Правило | Когда менять |
|---|---|---|---|---|
| 1 | **Description** *(заголовок и вводный абзац)* | Nexus + GitHub | **ЗАМОРОЖЕНО** | Только при добавлении нового магазина (например, GOG / Epic) или при смене версии Unreal Engine у игры. |
| 2 | **Key Features** | Nexus + GitHub | **ОБНОВЛЯТЬ ПРИ ИЗМЕНЕНИЯХ** | При добавлении/продвижении фиксов (число активных и opt-in переключателей, ключевые оптимизации, новые пакеты/архитектурные улучшения). |
| 3 | **Verified 30-Minute PresentMon v2 Benchmarks** | Nexus + GitHub | **ТОЛЬКО ДОПОЛНЕНИЕ НА MEDIUM** | Базовый блок `Stock (Enabled=0) vs v1.0.0` (все 4 пресета) **не удалять** и пояснение про `Medium` сохранять. В конец секции дописывать новое компактное сравнение `vPrev -> vNew` на `Medium` (`Run` + `Sweep`). *(Все 4 пресета по-прежнему обязательно тестируются перед каждым релизом и пишутся в `docs/STATUS.md`.)* |
| 4 | **What It Optimizes** | Только GitHub | **ОБНОВЛЯТЬ ПРИ ФИЧА-РЕЛИЗАХ** | Синхронно с `Key Features`, когда появляются новые категории/фиксы. |
| 5 | **Installation** *(включая обновление с ЛЮБОЙ старой версии)* | Nexus + GitHub | **ЗАМОРОЖЕНО (без привязки к номеру версии)** | Только при добавлении поддержки нового магазина (например, GOG) или нового загрузчика/редакции мода. Использует универсальный `<BinDir>` (`Win64` / `WinGDK`) и инструкцию обновления с любой старой версии. |
| 6 | **Optional Tweaks (`Stalker2PerfFix.ini`)** | Nexus + GitHub | **ЗАМОРОЖЕНО** | Только при добавлении, удалении или изменении нестабильных / ситуативных opt-in твиков. |
| 7 | **Uninstallation** | Nexus + GitHub | **ЗАМОРОЖЕНО** | Только при добавлении нового магазина или нового пути установки. Уже включает и Steam `Win64\`, и Xbox `WinGDK\`. |
| 8 | **Building From Source** | Только GitHub | **ПО НЕОБХОДИМОСТИ** | Только если меняются команды сборки/деплоя, число проверок `selftest` или число паттернов `find_patterns.py`. |
| 9 | **Recommended mod authors / Mods i use and recommend** | Nexus + GitHub | **СТРОГО ЗАМОРОЖЕНО** | Менять **только по прямой команде пользователя перед релизом**. |
| 10 | **Credits & References / License** | Только GitHub *(+ вкладка Credits на Nexus)* | **ЗАМОРОЖЕНО** | Только при добавлении новых внешних референсов, благодарностей или смене лицензии. |

---

## Чеклист метаданных площадок (вне основного описания)

### Nexus Mods (`https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471`)
- **Mod Title:** `Stalker2PerfFix - Zero-Loss Engine Performance and Stutter Fix`
- **About this mod (короткое описание в шапке):**
  > На живой странице Nexus до обновления `v1.1.0` здесь ещё указано `64`. Готовая актуальная строка для замены (`69`):
  ```text
  Open-source native version.dll/ASI mod unlocking 69 verified zero-visual-loss UE 5.5.4 / D3D12 CPU, GPU, streaming, and GC optimizations. Improves FPS, 1% lows, and frame-time stability without downgrading graphics.
  ```
- **Permissions and credits -> Author's instructions:**
  `Source code is open-source under the MIT License on GitHub; please link back to this page if sharing forks or modified builds.`
- **Permissions and credits -> File credits:**
  `Oblivion Remastered Performance Fix` -> `https://www.nexusmods.com/oblivionremastered/mods/5709`
- **AI disclosure:** `AI-Generated` — `The idea, tests, and verification are mine. The code is AI-generated.`

### GitHub (`https://github.com/Giinkie/Stalker2PerfFix`)
- **About description:**
  ```text
  Zero-loss native C++20 performance, frame-pacing, and stutter-reduction DLL/ASI mod for S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4).
  ```
- **Website URL:** `https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471`
- **Topics / Tags:** `asi`, `cpp20`, `dll`, `dx12`, `modding`, `performance`, `stalker2`, `stutter-fix`, `unreal-engine-5`, `win64`

---

## Заметка по базовому снимку (`2026-12-17`)

При создании этого комплекта были сняты полные тексты живых страниц Nexus Mods и GitHub и устранены расхождения:
1. На живой странице Nexus Mods в `Key Features`, `About this mod` и `Installation` оставались хвосты от `v1.0.1` (`64` фикса / `+26` opt-in, имена архивов `v1.0.1`, проверка лога `v1.0.1`, только путь `Win64`). В `Nexus_Description.txt` всё приведено к `v1.1.0` (`69` активных / `25` opt-in, поддержка Steam `Win64` + Xbox `WinGDK`, универсальное обновление с **любой** старой версии и формулировки без привязки к конкретной версии для замороженных секций).
2. В сравнении `v1.0.0 -> v1.1.0` на `Medium` зафиксированы точные цифры напрямую из `tools/analyze_bench.py` (`Run` Max FrameTime `48.32 ms`, `Sweep` Max FrameTime `47.00 ms`; исправлена старая опечатка `44.36 ms` в прежнем `README.md`).
3. Текст блока `Description` (шапка/правило `Same image, same gameplay.`), секция `Optional Tweaks (Stalker2PerfFix.ini)`, а также `Recommended mod authors:` и `Mods i use and recommend:` (включая все 6 точных ссылок) сохранены **дословно без изменений**.
