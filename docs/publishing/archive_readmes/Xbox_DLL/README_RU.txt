Stalker2PerfFix — Xbox / MS Store (версия version.dll)
======================================================

КРАТКОЕ ОПИСАНИЕ
----------------
Нативный C++20 мод для повышения производительности, стабилизации фреймтайма и снижения статтеров в S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) для Xbox App / Microsoft Store (Stalker2-WinGDK-Shipping.exe).
Редакция: основная версия-прокси version.dll (перенаправляет все 17 экспортов на System32\version.dll; сторонние загрузчики не требуются).

Строгое правило: та же картинка, тот же геймплей. Ни один из фиксов по умолчанию не ухудшает текстуры, тени, освещение, LOD, растительность или дальность прорисовки.

- 69 активных оптимизаций без потери качества (+ 25 опциональных переключателей в Stalker2PerfFix.ini): D3D12, GPU culling/pipeline, асинхронные тики, приоритеты задач, SIMD Chaos AABB, отложенный GC на тяжёлых кадрах, гранулярность стриминга, авто-кэш IoDispatcher в RAM и батчинг FX/Lumen.
- Независимое от версии игры динамическое сканирование сигнатур: при выходе патчей любой несовпавший фикс отключается безопасно без вылетов.
- Полная совместимость с OptiScaler (dxgi.dll), S2AE (winmm.dll) и UE4SS (dwmapi.dll); защита от двойной загрузки; автоматическая уступка другим Engine.ini/.pak модам; горячая перезагрузка INI раз в секунду.

УСТАНОВКА
---------
1. Вручную: извлеките version.dll и Stalker2PerfFix.ini в папку:
     C:\XboxGames\S.T.A.L.K.E.R. 2- Heart of Chornobyl\Content\Stalker2\Binaries\WinGDK\
   (рядом с Stalker2-WinGDK-Shipping.exe) или распакуйте папку Stalker2\ в папку Content\.
2. Vortex / MO2: установите архив с корнем мода в ...\Content\
   (корень архива — Stalker2\Binaries\WinGDK\).
3. Проверка конфликтов: если version.dll в WinGDK\ уже занят другим модом (например,
   прокси Frame Generation или Environment Bullet Ricochets), не перезаписывайте его —
   используйте архив Xbox ASI. Не держите одновременно version.dll и Stalker2PerfFix.asi.

Проверка работы:
Запустите игру и откройте ...\Content\Stalker2\Binaries\WinGDK\Stalker2PerfFix.log.
В начале лога должно быть: [core] Stalker2PerfFix vX.Y.Z initialized (proxy: version.dll)

ОБНОВЛЕНИЕ С ЛЮБОЙ СТАРОЙ ВЕРСИИ
--------------------------------
1. Полностью закройте игру.
2. Замените ОБА файла (version.dll и Stalker2PerfFix.ini) файлами из нового
   архива, чтобы новые или продвинутые по умолчанию оптимизации включились сразу.
3. (Опционально) Если вы меняли opt-in параметры в Stalker2PerfFix.ini, сначала
   сделайте резервную копию и перенесите свои правки после замены. При переходе с
   Stalker2PerfFix.asi сначала удалите файл прежней редакции.

ОПЦИОНАЛЬНЫЕ ТВИКИ (Stalker2PerfFix.ini)
----------------------------------------
Все настройки подхватываются на лету каждую секунду без перезапуска игры:
- Если упор в CPU или Frame Generation ВЫКЛЮЧЕН: попробуйте задать ProjDataCache=1 в секции [CPU] (кэширует запросы проекции вида с попаданием 99.5% и снижает нагрузку CPU Busy примерно на ~1.9%). По умолчанию оставлено 0, так как с FSR Frame Generation при упоре в GPU фреймпейсинг немного ровнее без кэша.
- Для видеокарт с 8 ГБ VRAM на пресете High: можно протестировать AdjustTexturePoolToBudget=1 ([VRAM]) + LimitTexturePoolToVram=1 ([Engine]). По умолчанию оставлено 0, так как на пресете Ultra это может вызывать статтеры выгрузки текстур.
- Отключить CSV-логирование статтеров: задайте HitchLedger=0 в секции [Diagnostics].

ДЕИНСТАЛЛЯЦИЯ
-------------
- Удалите version.dll, Stalker2PerfFix.ini, Stalker2PerfFix.log и
  Stalker2PerfFix-hitches.csv из папки ...\Content\Stalker2\Binaries\WinGDK\.
- Либо временно отключите все фиксы на лету без удаления файлов, задав
  Enabled=0 в секции [General] файла Stalker2PerfFix.ini.

ССЫЛКИ
------
Nexus Mods: https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471
GitHub:     https://github.com/Giinkie/Stalker2PerfFix
