Stalker2PerfFix — Xbox / MS Store (ASI-версія / Stalker2PerfFix.asi)
====================================================================

КОРОТКИЙ ОПИС
-------------
Нативний C++20 мод для підвищення продуктивності, стабілізації фреймтайму та зменшення статтерів у S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) для Xbox App / Microsoft Store (Stalker2-WinGDK-Shipping.exe).
Редакція: окремий ASI-плагін без експортів (лише KERNEL32.dll) для OptiScaler, форків OptiScaler або Ultimate ASI Loader, якщо version.dll уже зайнятий іншим модом.

Суворе правило: та сама картинка, той самий геймплей. Жоден із фіксів за замовчуванням не погіршує текстури, тіні, освітлення, LOD, рослинність чи дальність промальовування.

- 71 активних оптимізацій без втрати якості (+ 32 опціональних перемикачів у Stalker2PerfFix.ini): D3D12, GPU culling/pipeline, асинхронні тіки, пріоритети задач, SIMD Chaos AABB, відкладений GC на важких кадрах, гранулярність стрімінгу, авто-кеш IoDispatcher у RAM та батчінг FX/Lumen.
- Незалежне від версії гри динамічне сканування сигнатур: після оновлень гри будь-який фікс із невідповідною сигнатурою безпечно вимикається без вильотів.
- Повна сумісність з OptiScaler (dxgi.dll), S2AE (winmm.dll) та UE4SS (dwmapi.dll); захист від подвійного завантаження; автоматичне поступання іншим Engine.ini/.pak модам; гаряче перезавантаження INI щосекунди.

ВСТАНОВЛЕННЯ
------------
Використовуйте цю редакцію для Xbox App / MS Store (WinGDK), якщо version.dll у теці
WinGDK\ уже зайнятий іншим модом (наприклад, проксі Frame Generation або Bullet Ricochets).

ВАЖЛИВО:
- Не тримайте одночасно version.dll і Stalker2PerfFix.asi цього мода.
- Не додавайте "-loadlate" до назви файлу — стартові CVar потребують ранньої ін'єкції.
- Тримайте Stalker2PerfFix.ini поруч із Stalker2PerfFix.asi (або у WinGDK\ як запасний шлях).

Варіант А — Через OptiScaler і форки OptiScaler (наприклад, HelixSR):
1. Звичайний OptiScaler: помістіть Stalker2PerfFix.asi та Stalker2PerfFix.ini до:
     C:\XboxGames\S.T.A.L.K.E.R. 2- Heart of Chornobyl\Content\Stalker2\Binaries\WinGDK\plugins\
   (або встановіть архів через Vortex / MO2 із коренем у ...\Content\).
2. Форки OptiScaler (де [Plugins] Path = auto веде до .\OptiScaler\plugins\):
   помістіть обидва файли до:
     ...\Content\Stalker2\Binaries\WinGDK\OptiScaler\plugins\
   (або до теки, зазначеної в параметрі Path секції [Plugins] в OptiScaler.ini).
3. Відкрийте OptiScaler.ini та в секції [Plugins] задайте:
     LoadAsiPlugins = true

Варіант Б — Через Ultimate ASI Loader (x64) (якщо OptiScaler не використовується):
1. Залиште чужий version.dll у ...\Content\Stalker2\Binaries\WinGDK\.
2. Завантажте Ultimate ASI Loader (x64) (dinput8-x64.zip із GitHub ThirteenAG), розпакуйте
   до WinGDK\ і перейменуйте на dsound.dll (або winhttp.dll — не конфліктує з OptiScaler
   dxgi.dll, S2AE winmm.dll та UE4SS dwmapi.dll).
3. Помістіть Stalker2PerfFix.asi та Stalker2PerfFix.ini до WinGDK\plugins\ (або scripts\ / WinGDK\).

Перевірка роботи:
Запустіть гру та відкрийте Stalker2PerfFix.log поруч із Stalker2PerfFix.asi (або у WinGDK\).
На початку логу має бути: [core] Stalker2PerfFix vX.Y.Z initialized (mode: asi)

ОНОВЛЕННЯ З БУДЬ-ЯКОЇ СТАРОЇ ВЕРСІЇ
----------------------------------
1. Повністю закрийте гру.
2. Замініть ОБИДВА файли (Stalker2PerfFix.asi і Stalker2PerfFix.ini) файлами з нового
   архіву, щоб нові або активовані за замовчуванням оптимізації увімкнулися одразу.
3. (Опціонально) Якщо ви змінювали opt-in параметри в Stalker2PerfFix.ini, спершу
   зробіть резервну копію та перенесіть свої правки після заміни. У разі переходу з
   version.dll спершу видаліть файл попередньої редакції.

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
- Видаліть Stalker2PerfFix.asi, Stalker2PerfFix.ini, Stalker2PerfFix.log і
  Stalker2PerfFix-hitches.csv із теки WinGDK\plugins\ (або WinGDK\OptiScaler\plugins\), або з ...\Content\Stalker2\Binaries\WinGDK\.
- Якщо Ultimate ASI Loader (dsound.dll / winhttp.dll) встановлювався лише для цього
  мода, його також можна видалити з ...\Content\Stalker2\Binaries\WinGDK\.
- Або тимчасово вимкніть усі фікси на льоту без видалення файлів, задавши
  Enabled=0 у секції [General] файлу Stalker2PerfFix.ini.

ПОСИЛАННЯ
---------
Nexus Mods: https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471
GitHub:     https://github.com/Giinkie/Stalker2PerfFix
