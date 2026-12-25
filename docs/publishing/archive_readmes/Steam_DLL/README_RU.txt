Stalker2PerfFix — Steam (версия version.dll)
============================================

КРАТКОЕ ОПИСАНИЕ
----------------
Нативный C++20 мод для повышения производительности, стабилизации фреймтайма и снижения статтеров в S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) для Steam (Stalker2-Win64-Shipping.exe).
Редакция: основная версия-прокси version.dll (перенаправляет все 17 экспортов на System32\version.dll; сторонние загрузчики не требуются).

Строгое правило: та же картинка, тот же геймплей. Ни один из фиксов по умолчанию не ухудшает текстуры, тени, освещение, LOD, растительность или дальность прорисовки.

- 71 активных оптимизаций без потери качества (+ 32 опциональных переключателей в Stalker2PerfFix.ini): D3D12, GPU culling/pipeline, асинхронные тики, приоритеты задач, SIMD Chaos AABB, отложенный GC на тяжёлых кадрах, гранулярность стриминга, авто-кэш IoDispatcher в RAM и батчинг FX/Lumen.
- Независимое от версии игры динамическое сканирование сигнатур: при выходе патчей любой несовпавший фикс отключается безопасно без вылетов.
- Полная совместимость с OptiScaler (dxgi.dll), S2AE (winmm.dll) и UE4SS (dwmapi.dll); защита от двойной загрузки; автоматическая уступка другим Engine.ini/.pak модам; горячая перезагрузка INI раз в секунду.

УСТАНОВКА
---------
1. Вручную: извлеките version.dll и Stalker2PerfFix.ini в папку:
     <Папка игры>\Stalker2\Binaries\Win64\
   (рядом с Stalker2-Win64-Shipping.exe) или распакуйте папку Stalker2\ в корень игры.
2. Vortex / MO2: установите архив напрямую (корень архива — Stalker2\Binaries\Win64\).
3. Проверка конфликтов: если version.dll уже занят другим модом (например, Environment
   Bullet Ricochets или прокси Frame Generation), не перезаписывайте его — используйте
   архив Steam ASI. Не держите одновременно version.dll и Stalker2PerfFix.asi этого мода.
4. Linux / Steam Deck (Proton): добавьте в параметры запуска Steam:
     WINEDLLOVERRIDES="version=n,b" %command%
   (При наличии других DLL-модов добавьте их туда же, например version,dxgi,winmm,dwmapi=n,b.)

Проверка работы:
Запустите игру и откройте Stalker2\Binaries\Win64\Stalker2PerfFix.log.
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
- Автонастройка по производителю GPU (секция [Optional] в самом верху Stalker2PerfFix.ini): GameThreadSyncType=-1, SkinCacheParallelDispatch=-1, WpAsyncStreamingUpdate=-1, PostProcessingPreferCompute=-1 (автоматически включены на AMD и отключены на NVIDIA / Intel / прочих через безопасное DXGI-определение; задайте 0 или 1 для принудительного выбора, либо 2 для SwapChain flip у GameThreadSyncType).
- Если упор в CPU или Frame Generation ВЫКЛЮЧЕН: задайте ProjDataCache=1 в секции [Optional] в верху Stalker2PerfFix.ini (прежняя секция [CPU] также поддерживается; кэширует запросы проекции вида с попаданием 99.5% и снижает нагрузку CPU Busy примерно на ~1.9%). По умолчанию оставлено 0, так как с FSR Frame Generation при упоре в GPU фреймпейсинг немного ровнее без кэша.
- Для видеокарт с 8 ГБ VRAM на пресете High: можно протестировать AdjustTexturePoolToBudget=1 + LimitTexturePoolToVram=1 в секции [Optional] (прежние секции [VRAM] / [Engine] также поддерживаются). По умолчанию оставлено 0, так как на пресете Ultra это может вызывать статтеры выгрузки текстур.
- Только для видеокарт с 12+ ГБ VRAM: попробуйте задать TransientHeapKeepMB=128 (или -1 для авторежима 256 МБ на >=10 ГБ VRAM) в секции [Optional] — удерживает освобождённые RHI transient-кучи дольше 16-кадрового GC с защитой по бюджету DXGI VRAM и гистерезисом; на видеокартах 6–8 ГБ оставьте 0.
- Для видеокарт NVIDIA RTX при шлейфах/гостинге DLSS (дождь, темнота, вода): попробуйте задать DlssAutoExposure=1 в секции [Optional] (0 = сток без изменений, 1 = принудительная внутренняя автоэкспозиция DLSS, 2 = принудительная экспозиция движка 0). По умолчанию оставлено 0.
- Отключить CSV-логирование статтеров: задайте HitchLedger=0 в секции [Optional] (прежняя секция [Diagnostics] также поддерживается).

ДЕИНСТАЛЛЯЦИЯ
-------------
- Удалите version.dll, Stalker2PerfFix.ini, Stalker2PerfFix.log и
  Stalker2PerfFix-hitches.csv из папки Stalker2\Binaries\Win64\.
- Либо временно отключите все фиксы на лету без удаления файлов, задав
  Enabled=0 в секции [General] файла Stalker2PerfFix.ini.

ССЫЛКИ
------
Nexus Mods: https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471
GitHub:     https://github.com/Giinkie/Stalker2PerfFix
