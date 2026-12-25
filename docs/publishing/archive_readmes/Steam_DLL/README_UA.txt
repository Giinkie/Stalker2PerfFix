Stalker2PerfFix — Steam (версія version.dll)
============================================

КОРОТКИЙ ОПИС
-------------
Нативний C++20 мод для підвищення продуктивності, стабілізації фреймтайму та зменшення статтерів у S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) для Steam (Stalker2-Win64-Shipping.exe).
Редакція: основна версія-проксі version.dll (перенаправляє всі 17 експортів на System32\version.dll; сторонні завантажувачі не потрібні).

Суворе правило: та сама картинка, той самий геймплей. Жоден із фіксів за замовчуванням не погіршує текстури, тіні, освітлення, LOD, рослинність чи дальність промальовування.

- 71 активних оптимізацій без втрати якості (+ 32 опціональних перемикачів у Stalker2PerfFix.ini): D3D12, GPU culling/pipeline, асинхронні тіки, пріоритети задач, SIMD Chaos AABB, відкладений GC на важких кадрах, гранулярність стрімінгу, авто-кеш IoDispatcher у RAM та батчінг FX/Lumen.
- Незалежне від версії гри динамічне сканування сигнатур: після оновлень гри будь-який фікс із невідповідною сигнатурою безпечно вимикається без вильотів.
- Повна сумісність з OptiScaler (dxgi.dll), S2AE (winmm.dll) та UE4SS (dwmapi.dll); захист від подвійного завантаження; автоматичне поступання іншим Engine.ini/.pak модам; гаряче перезавантаження INI щосекунди.

ВСТАНОВЛЕННЯ
------------
1. Вручну: розпакуйте version.dll і Stalker2PerfFix.ini до теки:
     <Тека гри>\Stalker2\Binaries\Win64\
   (поруч із Stalker2-Win64-Shipping.exe) або розпакуйте теку Stalker2\ у корінь гри.
2. Vortex / MO2: встановіть архів напряму (корінь архіву — Stalker2\Binaries\Win64\).
3. Перевірка конфліктів: якщо version.dll уже зайнятий іншим модом (наприклад, Environment
   Bullet Ricochets або проксі Frame Generation), не перезаписуйте його — скористайтеся
   архівом Steam ASI. Не тримайте одночасно version.dll і Stalker2PerfFix.asi цього мода.
4. Linux / Steam Deck (Proton): додайте в параметри запуску Steam:
     WINEDLLOVERRIDES="version=n,b" %command%
   (За наявності інших DLL-модів додайте їх туди ж, наприклад version,dxgi,winmm,dwmapi=n,b.)

Перевірка роботи:
Запустіть гру та відкрийте Stalker2\Binaries\Win64\Stalker2PerfFix.log.
На початку логу має бути: [core] Stalker2PerfFix vX.Y.Z initialized (proxy: version.dll)

ОНОВЛЕННЯ З БУДЬ-ЯКОЇ СТАРОЇ ВЕРСІЇ
----------------------------------
1. Повністю закрийте гру.
2. Замініть ОБИДВА файли (version.dll і Stalker2PerfFix.ini) файлами з нового
   архіву, щоб нові або активовані за замовчуванням оптимізації увімкнулися одразу.
3. (Опціонально) Якщо ви змінювали opt-in параметри в Stalker2PerfFix.ini, спершу
   зробіть резервну копію та перенесіть свої правки після заміни. У разі переходу з
   Stalker2PerfFix.asi спершу видаліть файл попередньої редакції.

ОПЦІОНАЛЬНІ ТВІКИ (Stalker2PerfFix.ini)
---------------------------------------
Усі налаштування підхоплюються на льоту щосекунди без перезапуску гри:
- Автоналаштування за виробником GPU (секція [Optional] у самому верху Stalker2PerfFix.ini): GameThreadSyncType=-1, SkinCacheParallelDispatch=-1, WpAsyncStreamingUpdate=-1, PostProcessingPreferCompute=-1 (автоматично увімкнені на AMD і вимкнені на NVIDIA / Intel / інших через безпечне DXGI-визначення; задайте 0 або 1 для примусового вибору, або 2 для SwapChain flip у GameThreadSyncType).
- Якщо навантаження впирається в CPU або Frame Generation ВИМКНЕНО: задайте ProjDataCache=1 у секції [Optional] у верху Stalker2PerfFix.ini (попередня секція [CPU] також підтримується; кешує запити проєкції виду з влучанням 99.5% і знижує навантаження CPU Busy приблизно на ~1.9%). За замовчуванням залишено 0, оскільки з FSR Frame Generation при упорі в GPU фреймпейсинг трохи рівніший без кешу.
- Для відеокарт із 8 ГБ VRAM на пресеті High: можна протестувати AdjustTexturePoolToBudget=1 + LimitTexturePoolToVram=1 у секції [Optional] (попередні секції [VRAM] / [Engine] також підтримуються). За замовчуванням залишено 0, оскільки на пресеті Ultra це може спричиняти статтери вивантаження текстур.
- Лише для відеокарт із 12+ ГБ VRAM: спробуйте задати TransientHeapKeepMB=128 (або -1 для авторежиму 256 МБ на >=10 ГБ VRAM) у секції [Optional] — утримує звільнені RHI transient-купи довше 16-кадрового GC із захистом за бюджетом DXGI VRAM і гістерезисом; на відеокартах 6–8 ГБ залиште 0.
- Для відеокарт NVIDIA RTX у разі шлейфів/гостингу DLSS (дощ, темрява, вода): спробуйте задати DlssAutoExposure=1 у секції [Optional] (0 = сток без змін, 1 = примусова внутрішня автоекспозиція DLSS, 2 = примусова експозиція рушія 0). За замовчуванням залишено 0.
- Вимкнути CSV-логування статтерів: задайте HitchLedger=0 у секції [Optional] (попередня секція [Diagnostics] також підтримується).

ВИДАЛЕННЯ
---------
- Видаліть version.dll, Stalker2PerfFix.ini, Stalker2PerfFix.log і
  Stalker2PerfFix-hitches.csv із теки Stalker2\Binaries\Win64\.
- Або тимчасово вимкніть усі фікси на льоту без видалення файлів, задавши
  Enabled=0 у секції [General] файлу Stalker2PerfFix.ini.

ПОСИЛАННЯ
---------
Nexus Mods: https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471
GitHub:     https://github.com/Giinkie/Stalker2PerfFix
