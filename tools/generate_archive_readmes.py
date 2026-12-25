#!/usr/bin/env python3
"""Generate 12 localized plain-text archive READMEs from Nexus_Description.txt.

Builds tailored README.txt (EN), README_RU.txt (RU), and README_UA.txt (UA)
for each of the 4 distribution archives:
  - Steam_DLL  (Stalker2\\Binaries\\Win64\\version.dll)
  - Steam_ASI  (Stalker2\\Binaries\\Win64\\plugins\\Stalker2PerfFix.asi)
  - Xbox_DLL   (Content\\Stalker2\\Binaries\\WinGDK\\version.dll)
  - Xbox_ASI   (Content\\Stalker2\\Binaries\\WinGDK\\plugins\\Stalker2PerfFix.asi)
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import re
import sys

NEXUS_MOD_URL = "https://www.nexusmods.com/stalker2heartofchornobyl/mods/3471"
EDITIONS = ("Steam_DLL", "Steam_ASI", "Xbox_DLL", "Xbox_ASI")
LANGUAGES = ("en", "ru", "ua")
LANG_FILENAMES = {
    "en": "README.txt",
    "ru": "README_RU.txt",
    "ua": "README_UA.txt",
}

REQUIRED_NEXUS_INVARIANTS = (
    "Updating from any older version:",
    "LoadAsiPlugins = true",
    'WINEDLLOVERRIDES="version=n,b" %command%',
    'WINEDLLOVERRIDES="version,dsound=n,b" %command%',
    "Stalker2-Win64-Shipping.exe",
    "Stalker2-WinGDK-Shipping.exe",
)

# Deterministic RU/UA translations keyed by canonical identifier substring in the
# Optional Tweaks bullet parsed from Nexus_Description.txt.
TWEAK_TRANSLATIONS: tuple[tuple[str, dict[str, str]], ...] = (
    (
        "GameThreadSyncType=-1",
        {
            "ru": (
                "Автонастройка по производителю GPU (секция [Optional] в самом верху "
                "Stalker2PerfFix.ini): GameThreadSyncType=-1, SkinCacheParallelDispatch=-1, "
                "WpAsyncStreamingUpdate=-1, PostProcessingPreferCompute=-1 (автоматически "
                "включены на AMD и отключены на NVIDIA / Intel / прочих через безопасное "
                "DXGI-определение; задайте 0 или 1 для принудительного выбора, либо 2 для "
                "SwapChain flip у GameThreadSyncType)."
            ),
            "ua": (
                "Автоналаштування за виробником GPU (секція [Optional] у самому верху "
                "Stalker2PerfFix.ini): GameThreadSyncType=-1, SkinCacheParallelDispatch=-1, "
                "WpAsyncStreamingUpdate=-1, PostProcessingPreferCompute=-1 (автоматично "
                "увімкнені на AMD і вимкнені на NVIDIA / Intel / інших через безпечне "
                "DXGI-визначення; задайте 0 або 1 для примусового вибору, або 2 для "
                "SwapChain flip у GameThreadSyncType)."
            ),
        },
    ),
    (
        "ProjDataCache=1",
        {
            "ru": (
                "Если упор в CPU или Frame Generation ВЫКЛЮЧЕН: задайте ProjDataCache=1 "
                "в секции [Optional] в верху Stalker2PerfFix.ini (прежняя секция [CPU] "
                "также поддерживается; кэширует запросы проекции вида с попаданием 99.5% "
                "и снижает нагрузку CPU Busy примерно на ~1.9%). По умолчанию оставлено 0, "
                "так как с FSR Frame Generation при упоре в GPU фреймпейсинг немного ровнее "
                "без кэша."
            ),
            "ua": (
                "Якщо навантаження впирається в CPU або Frame Generation ВИМКНЕНО: "
                "задайте ProjDataCache=1 у секції [Optional] у верху Stalker2PerfFix.ini "
                "(попередня секція [CPU] також підтримується; кешує запити проєкції виду "
                "з влучанням 99.5% і знижує навантаження CPU Busy приблизно на ~1.9%). "
                "За замовчуванням залишено 0, оскільки з FSR Frame Generation при упорі "
                "в GPU фреймпейсинг трохи рівніший без кешу."
            ),
        },
    ),
    (
        "AdjustTexturePoolToBudget=1",
        {
            "ru": (
                "Для видеокарт с 8 ГБ VRAM на пресете High: можно протестировать "
                "AdjustTexturePoolToBudget=1 + LimitTexturePoolToVram=1 в секции [Optional] "
                "(прежние секции [VRAM] / [Engine] также поддерживаются). По умолчанию "
                "оставлено 0, так как на пресете Ultra это может вызывать статтеры выгрузки "
                "текстур."
            ),
            "ua": (
                "Для відеокарт із 8 ГБ VRAM на пресеті High: можна протестувати "
                "AdjustTexturePoolToBudget=1 + LimitTexturePoolToVram=1 у секції [Optional] "
                "(попередні секції [VRAM] / [Engine] також підтримуються). За замовчуванням "
                "залишено 0, оскільки на пресеті Ultra це може спричиняти статтери "
                "вивантаження текстур."
            ),
        },
    ),
    (
        "TransientHeapKeepMB=128",
        {
            "ru": (
                "Только для видеокарт с 12+ ГБ VRAM: попробуйте задать "
                "TransientHeapKeepMB=128 (или -1 для авторежима 256 МБ на >=10 ГБ VRAM) "
                "в секции [Optional] — удерживает освобождённые RHI transient-кучи дольше "
                "16-кадрового GC с защитой по бюджету DXGI VRAM и гистерезисом; на "
                "видеокартах 6–8 ГБ оставьте 0."
            ),
            "ua": (
                "Лише для відеокарт із 12+ ГБ VRAM: спробуйте задати "
                "TransientHeapKeepMB=128 (або -1 для авторежиму 256 МБ на >=10 ГБ VRAM) "
                "у секції [Optional] — утримує звільнені RHI transient-купи довше "
                "16-кадрового GC із захистом за бюджетом DXGI VRAM і гістерезисом; на "
                "відеокартах 6–8 ГБ залиште 0."
            ),
        },
    ),
    (
        "DlssAutoExposure=1",
        {
            "ru": (
                "Для видеокарт NVIDIA RTX при шлейфах/гостинге DLSS (дождь, темнота, вода): "
                "попробуйте задать DlssAutoExposure=1 в секции [Optional] (0 = сток без "
                "изменений, 1 = принудительная внутренняя автоэкспозиция DLSS, "
                "2 = принудительная экспозиция движка 0). По умолчанию оставлено 0."
            ),
            "ua": (
                "Для відеокарт NVIDIA RTX у разі шлейфів/гостингу DLSS (дощ, темрява, вода): "
                "спробуйте задати DlssAutoExposure=1 у секції [Optional] (0 = сток без змін, "
                "1 = примусова внутрішня автоекспозиція DLSS, 2 = примусова експозиція "
                "рушія 0). За замовчуванням залишено 0."
            ),
        },
    ),
    (
        "HitchLedger=0",
        {
            "ru": (
                "Отключить CSV-логирование статтеров: задайте HitchLedger=0 в секции "
                "[Optional] (прежняя секция [Diagnostics] также поддерживается)."
            ),
            "ua": (
                "Вимкнути CSV-логування статтерів: задайте HitchLedger=0 у секції "
                "[Optional] (попередня секція [Diagnostics] також підтримується)."
            ),
        },
    ),
)


@dataclass(frozen=True)
class NexusParsed:
    """Structured data extracted from Nexus_Description.txt."""

    active_count: int
    optin_count: int
    github_url: str
    strict_rule_headline: str
    strict_rule_detail: str
    optional_tweaks_en: list[str]
    optional_tweaks_ru: list[str]
    optional_tweaks_ua: list[str]


def strip_bbcode(text: str) -> str:
    """Convert Nexus BBCode snippet into clean plain text."""
    cleaned = re.sub(r"\[url=([^\]]+)\](.*?)\[/url\]", r"\2 (\1)", text)
    cleaned = re.sub(r"\[/?(?:b|i|u|s|code|size(?:=[^\]]+)?|list(?:=[^\]]+)?|line|\*)\]", "", cleaned)
    cleaned = re.sub(r"[ \t]+", " ", cleaned)
    return cleaned.strip()


def translate_tweak(bullet_en: str, lang: str) -> str:
    """Return RU/UA translation for an Optional Tweaks bullet or fail fast."""
    for needle, mapping in TWEAK_TRANSLATIONS:
        if needle in bullet_en:
            return mapping[lang]
    raise ValueError(
        f"Unrecognized Optional Tweaks bullet in Nexus_Description.txt has no RU/UA "
        f"translation yet: {bullet_en!r}. Add an entry to TWEAK_TRANSLATIONS in "
        f"tools/generate_archive_readmes.py."
    )


def parse_nexus_description(nexus_path: Path) -> NexusParsed:
    """Parse counts, links, strict rule, and optional tweaks from Nexus_Description.txt."""
    if not nexus_path.is_file():
        raise FileNotFoundError(f"Nexus description not found: {nexus_path}")

    raw = nexus_path.read_text(encoding="utf-8")

    for inv in REQUIRED_NEXUS_INVARIANTS:
        if inv not in raw:
            raise ValueError(
                f"Expected invariant {inv!r} missing from {nexus_path}"
            )

    counts_match = re.search(
        r"\[b\](\d+)\s+active zero-loss optimizations\[/b\]\s*\(\+\s*(\d+)\s+optional opt-in switches",
        raw,
    )
    if not counts_match:
        raise ValueError(
            "Could not parse active/opt-in optimization counts from Key Features "
            "in Nexus_Description.txt"
        )
    active_count = int(counts_match.group(1))
    optin_count = int(counts_match.group(2))

    github_match = re.search(
        r"\[url=(https://github\.com/[^\]]+)\]GitHub Repository\[/url\]",
        raw,
    )
    if not github_match:
        raise ValueError("Could not parse GitHub Repository URL from Nexus_Description.txt")
    github_url = github_match.group(1).strip()

    rule_match = re.search(
        r"\[b\](Strict rule:[^\[]+)\[/b\]\s*\r?\n([^\r\n]+)",
        raw,
    )
    if not rule_match:
        raise ValueError("Could not parse strict visual/gameplay rule from Description")
    strict_rule_headline = strip_bbcode(rule_match.group(1))
    strict_rule_detail = strip_bbcode(rule_match.group(2))

    tweaks_sec_match = re.search(
        r"\[size=4\]\[b\]Optional Tweaks \(Stalker2PerfFix\.ini\)\[/b\]\[/size\]\s*\r?\n"
        r"\[list\]\s*\r?\n(.*?)\r?\n\[/list\]",
        raw,
        flags=re.DOTALL,
    )
    if not tweaks_sec_match:
        raise ValueError("Could not locate Optional Tweaks section in Nexus_Description.txt")

    tweaks_en: list[str] = []
    tweaks_ru: list[str] = []
    tweaks_ua: list[str] = []
    for line in tweaks_sec_match.group(1).splitlines():
        stripped = line.strip()
        if not stripped:
            continue
        if not stripped.startswith("[*]"):
            raise ValueError(f"Unexpected line inside Optional Tweaks list: {stripped!r}")
        plain_en = strip_bbcode(stripped[3:])
        tweaks_en.append(plain_en)
        tweaks_ru.append(translate_tweak(plain_en, "ru"))
        tweaks_ua.append(translate_tweak(plain_en, "ua"))

    if not tweaks_en:
        raise ValueError("Optional Tweaks list in Nexus_Description.txt is empty")

    return NexusParsed(
        active_count=active_count,
        optin_count=optin_count,
        github_url=github_url,
        strict_rule_headline=strict_rule_headline,
        strict_rule_detail=strict_rule_detail,
        optional_tweaks_en=tweaks_en,
        optional_tweaks_ru=tweaks_ru,
        optional_tweaks_ua=tweaks_ua,
    )


def format_banner(title: str) -> list[str]:
    """Return a clean two-line ASCII underline banner."""
    return [title, "=" * len(title)]


def render_short_description(
    parsed: NexusParsed,
    edition: str,
    lang: str,
    version_label: str,
) -> list[str]:
    """Render the edition-specific title banner and Short Description section."""
    is_xbox = edition.startswith("Xbox_")
    is_asi = edition.endswith("_ASI")
    ver_suffix = f" {version_label}" if version_label else ""

    if lang == "en":
        platform_label = "Xbox / MS Store" if is_xbox else "Steam"
        type_label = "ASI Edition / Stalker2PerfFix.asi" if is_asi else "version.dll Edition"
        title = f"Stalker2PerfFix{ver_suffix} — {platform_label} ({type_label})"
        binary_desc = (
            "dedicated zero-export ASI plugin (KERNEL32.dll only) for OptiScaler, "
            "OptiScaler forks, or Ultimate ASI Loader when another mod already uses version.dll"
            if is_asi
            else "standard version.dll proxy (forwards all 17 exports to System32\\version.dll; no extra mod loaders required)"
        )
        target_desc = (
            "Xbox App / Microsoft Store (Stalker2-WinGDK-Shipping.exe)"
            if is_xbox
            else "Steam (Stalker2-Win64-Shipping.exe)"
        )
        lines = format_banner(title)
        lines.extend([
            "",
            "SHORT DESCRIPTION",
            "-----------------",
            "Native C++20 performance, frame-pacing, and stutter-reduction mod for",
            f"S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) on {target_desc}.",
            f"Edition: {binary_desc}.",
            "",
            f"{parsed.strict_rule_headline} {parsed.strict_rule_detail}",
            "",
            f"- {parsed.active_count} active zero-loss optimizations (+ {parsed.optin_count} optional "
            "opt-in switches in Stalker2PerfFix.ini) across D3D12, GPU culling/pipeline, async ticks, "
            "task priorities, SIMD Chaos AABB, busy-frame GC deferral, streaming granularity, "
            "auto-tiered RAM IoDispatcher cache, subsystem threading, and FX/Lumen batching.",
            "- Version-independent fail-safe signature scanning: locates every CVar, offset, and hook "
            "dynamically and safely disables any mismatched fix across game updates.",
            "- Clean coexistence with OptiScaler (dxgi.dll), S2AE (winmm.dll), and UE4SS (dwmapi.dll); "
            "built-in duplicate-load guard; automatic yield if Engine.ini/.pak overrides a CVar; "
            "live 1-second INI hot-reload.",
        ])
        return lines

    if lang == "ru":
        platform_label = "Xbox / MS Store" if is_xbox else "Steam"
        type_label = "ASI-версия / Stalker2PerfFix.asi" if is_asi else "версия version.dll"
        title = f"Stalker2PerfFix{ver_suffix} — {platform_label} ({type_label})"
        binary_desc = (
            "отдельный ASI-плагин без экспортов (только KERNEL32.dll) для OptiScaler, "
            "форков OptiScaler или Ultimate ASI Loader, если version.dll уже занят другим модом"
            if is_asi
            else "основная версия-прокси version.dll (перенаправляет все 17 экспортов на System32\\version.dll; сторонние загрузчики не требуются)"
        )
        target_desc = (
            "Xbox App / Microsoft Store (Stalker2-WinGDK-Shipping.exe)"
            if is_xbox
            else "Steam (Stalker2-Win64-Shipping.exe)"
        )
        lines = format_banner(title)
        lines.extend([
            "",
            "КРАТКОЕ ОПИСАНИЕ",
            "----------------",
            f"Нативный C++20 мод для повышения производительности, стабилизации фреймтайма и "
            f"снижения статтеров в S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) для {target_desc}.",
            f"Редакция: {binary_desc}.",
            "",
            "Строгое правило: та же картинка, тот же геймплей. Ни один из фиксов по умолчанию не "
            "ухудшает текстуры, тени, освещение, LOD, растительность или дальность прорисовки.",
            "",
            f"- {parsed.active_count} активных оптимизаций без потери качества (+ {parsed.optin_count} "
            "опциональных переключателей в Stalker2PerfFix.ini): D3D12, GPU culling/pipeline, "
            "асинхронные тики, приоритеты задач, SIMD Chaos AABB, отложенный GC на тяжёлых кадрах, "
            "гранулярность стриминга, авто-кэш IoDispatcher в RAM и батчинг FX/Lumen.",
            "- Независимое от версии игры динамическое сканирование сигнатур: при выходе патчей "
            "любой несовпавший фикс отключается безопасно без вылетов.",
            "- Полная совместимость с OptiScaler (dxgi.dll), S2AE (winmm.dll) и UE4SS (dwmapi.dll); "
            "защита от двойной загрузки; автоматическая уступка другим Engine.ini/.pak модам; "
            "горячая перезагрузка INI раз в секунду.",
        ])
        return lines

    # Ukrainian (ua)
    platform_label = "Xbox / MS Store" if is_xbox else "Steam"
    type_label = "ASI-версія / Stalker2PerfFix.asi" if is_asi else "версія version.dll"
    title = f"Stalker2PerfFix{ver_suffix} — {platform_label} ({type_label})"
    binary_desc = (
        "окремий ASI-плагін без експортів (лише KERNEL32.dll) для OptiScaler, "
        "форків OptiScaler або Ultimate ASI Loader, якщо version.dll уже зайнятий іншим модом"
        if is_asi
        else "основна версія-проксі version.dll (перенаправляє всі 17 експортів на System32\\version.dll; сторонні завантажувачі не потрібні)"
    )
    target_desc = (
        "Xbox App / Microsoft Store (Stalker2-WinGDK-Shipping.exe)"
        if is_xbox
        else "Steam (Stalker2-Win64-Shipping.exe)"
    )
    lines = format_banner(title)
    lines.extend([
        "",
        "КОРОТКИЙ ОПИС",
        "-------------",
        f"Нативний C++20 мод для підвищення продуктивності, стабілізації фреймтайму та "
        f"зменшення статтерів у S.T.A.L.K.E.R. 2: Heart of Chornobyl (UE 5.5.4) для {target_desc}.",
        f"Редакція: {binary_desc}.",
        "",
        "Суворе правило: та сама картинка, той самий геймплей. Жоден із фіксів за замовчуванням не "
        "погіршує текстури, тіні, освітлення, LOD, рослинність чи дальність промальовування.",
        "",
        f"- {parsed.active_count} активних оптимізацій без втрати якості (+ {parsed.optin_count} "
        "опціональних перемикачів у Stalker2PerfFix.ini): D3D12, GPU culling/pipeline, "
        "асинхронні тіки, пріоритети задач, SIMD Chaos AABB, відкладений GC на важких кадрах, "
        "гранулярність стрімінгу, авто-кеш IoDispatcher у RAM та батчінг FX/Lumen.",
        "- Незалежне від версії гри динамічне сканування сигнатур: після оновлень гри будь-який "
        "фікс із невідповідною сигнатурою безпечно вимикається без вильотів.",
        "- Повна сумісність з OptiScaler (dxgi.dll), S2AE (winmm.dll) та UE4SS (dwmapi.dll); "
        "захист від подвійного завантаження; автоматичне поступання іншим Engine.ini/.pak модам; "
        "гаряче перезавантаження INI щосекунди.",
    ])
    return lines


def render_installation(edition: str, lang: str, verify_ver: str) -> list[str]:
    """Render edition-specific Installation & Verify steps."""
    if edition == "Steam_DLL":
        if lang == "en":
            return [
                "INSTALLATION",
                "------------",
                "1. Manual: Extract version.dll and Stalker2PerfFix.ini into:",
                "     <GameFolder>\\Stalker2\\Binaries\\Win64\\",
                "   (next to Stalker2-Win64-Shipping.exe), OR extract the archive's Stalker2\\",
                "   folder straight into your game root directory.",
                "2. Vortex / MO2: Install this archive directly (archive root is Stalker2\\Binaries\\Win64\\).",
                "3. Conflict check: If another mod already uses version.dll (e.g. Environment Bullet Ricochets",
                "   or a Frame Generation proxy), do NOT overwrite it — use the Steam ASI archive instead.",
                "   Never keep both version.dll and Stalker2PerfFix.asi installed from this mod.",
                "4. Linux / Steam Deck (Proton): Set Steam Launch Options to:",
                '     WINEDLLOVERRIDES="version=n,b" %command%',
                "   (Include siblings in the same list if installed, e.g. version,dxgi,winmm,dwmapi=n,b.)",
                "",
                "How to Verify:",
                "Launch the game and open Stalker2\\Binaries\\Win64\\Stalker2PerfFix.log.",
                f"You should see: [core] Stalker2PerfFix {verify_ver} initialized (proxy: version.dll)",
            ]
        if lang == "ru":
            return [
                "УСТАНОВКА",
                "---------",
                "1. Вручную: извлеките version.dll и Stalker2PerfFix.ini в папку:",
                "     <Папка игры>\\Stalker2\\Binaries\\Win64\\",
                "   (рядом с Stalker2-Win64-Shipping.exe) или распакуйте папку Stalker2\\ в корень игры.",
                "2. Vortex / MO2: установите архив напрямую (корень архива — Stalker2\\Binaries\\Win64\\).",
                "3. Проверка конфликтов: если version.dll уже занят другим модом (например, Environment",
                "   Bullet Ricochets или прокси Frame Generation), не перезаписывайте его — используйте",
                "   архив Steam ASI. Не держите одновременно version.dll и Stalker2PerfFix.asi этого мода.",
                "4. Linux / Steam Deck (Proton): добавьте в параметры запуска Steam:",
                '     WINEDLLOVERRIDES="version=n,b" %command%',
                "   (При наличии других DLL-модов добавьте их туда же, например version,dxgi,winmm,dwmapi=n,b.)",
                "",
                "Проверка работы:",
                "Запустите игру и откройте Stalker2\\Binaries\\Win64\\Stalker2PerfFix.log.",
                f"В начале лога должно быть: [core] Stalker2PerfFix {verify_ver} initialized (proxy: version.dll)",
            ]
        return [
            "ВСТАНОВЛЕННЯ",
            "------------",
            "1. Вручну: розпакуйте version.dll і Stalker2PerfFix.ini до теки:",
            "     <Тека гри>\\Stalker2\\Binaries\\Win64\\",
            "   (поруч із Stalker2-Win64-Shipping.exe) або розпакуйте теку Stalker2\\ у корінь гри.",
            "2. Vortex / MO2: встановіть архів напряму (корінь архіву — Stalker2\\Binaries\\Win64\\).",
            "3. Перевірка конфліктів: якщо version.dll уже зайнятий іншим модом (наприклад, Environment",
            "   Bullet Ricochets або проксі Frame Generation), не перезаписуйте його — скористайтеся",
            "   архівом Steam ASI. Не тримайте одночасно version.dll і Stalker2PerfFix.asi цього мода.",
            "4. Linux / Steam Deck (Proton): додайте в параметри запуску Steam:",
            '     WINEDLLOVERRIDES="version=n,b" %command%',
            "   (За наявності інших DLL-модів додайте їх туди ж, наприклад version,dxgi,winmm,dwmapi=n,b.)",
            "",
            "Перевірка роботи:",
            "Запустіть гру та відкрийте Stalker2\\Binaries\\Win64\\Stalker2PerfFix.log.",
            f"На початку логу має бути: [core] Stalker2PerfFix {verify_ver} initialized (proxy: version.dll)",
        ]

    if edition == "Steam_ASI":
        if lang == "en":
            return [
                "INSTALLATION",
                "------------",
                "Use this edition if another mod already uses version.dll in Win64\\ (e.g. Environment",
                "Bullet Ricochets or a Frame Generation version.dll proxy).",
                "",
                "IMPORTANT:",
                "- Keep ONLY ONE edition (do NOT keep both version.dll and Stalker2PerfFix.asi from this mod).",
                '- Do NOT append "-loadlate" to the filename — startup CVars require early injection.',
                "- Keep Stalker2PerfFix.ini next to Stalker2PerfFix.asi (or in Win64\\ as fallback).",
                "",
                "Method A — Via OptiScaler & OptiScaler Forks (e.g. HelixSR / custom builds):",
                "1. Standard OptiScaler: Place Stalker2PerfFix.asi and Stalker2PerfFix.ini in:",
                "     <GameFolder>\\Stalker2\\Binaries\\Win64\\plugins\\",
                "   (Or install this archive directly via Vortex / MO2.)",
                "2. OptiScaler Forks (when [Plugins] Path = auto points to .\\OptiScaler\\plugins\\):",
                "   Place both files in:",
                "     <GameFolder>\\Stalker2\\Binaries\\Win64\\OptiScaler\\plugins\\",
                "   (or whichever folder [Plugins] -> Path points to in OptiScaler.ini).",
                "3. Open OptiScaler.ini and under [Plugins] set:",
                "     LoadAsiPlugins = true",
                "",
                "Method B — Via Ultimate ASI Loader (x64) (No OptiScaler needed):",
                "1. Keep the other mod's version.dll in <GameFolder>\\Stalker2\\Binaries\\Win64\\.",
                "2. Download Ultimate ASI Loader (x64) (dinput8-x64.zip from ThirteenAG's GitHub),",
                "   extract it into Win64\\, and rename the loader DLL to dsound.dll (or winhttp.dll —",
                "   avoids OptiScaler dxgi.dll, S2AE winmm.dll, and UE4SS dwmapi.dll).",
                "3. Place Stalker2PerfFix.asi and Stalker2PerfFix.ini in Win64\\plugins\\ (or scripts\\ / Win64\\).",
                "4. Linux / Steam Deck (Proton): Set Steam Launch Options to:",
                '     WINEDLLOVERRIDES="version,dsound=n,b" %command%',
                "",
                "How to Verify:",
                "Launch the game and open Stalker2PerfFix.log next to Stalker2PerfFix.asi (or in Win64\\).",
                f"You should see: [core] Stalker2PerfFix {verify_ver} initialized (mode: asi)",
            ]
        if lang == "ru":
            return [
                "УСТАНОВКА",
                "---------",
                "Используйте эту редакцию, если version.dll в Win64\\ уже занят другим модом",
                "(например, Environment Bullet Ricochets или прокси Frame Generation).",
                "",
                "ВАЖНО:",
                "- Не держите одновременно version.dll и Stalker2PerfFix.asi этого мода.",
                '- Не добавляйте "-loadlate" к имени файла — стартовые CVar требуют ранней инъекции.',
                "- Храните Stalker2PerfFix.ini рядом с Stalker2PerfFix.asi (или в Win64\\ как запасной путь).",
                "",
                "Вариант А — Через OptiScaler и форки OptiScaler (например, HelixSR):",
                "1. Обычный OptiScaler: поместите Stalker2PerfFix.asi и Stalker2PerfFix.ini в:",
                "     <Папка игры>\\Stalker2\\Binaries\\Win64\\plugins\\",
                "   (или установите архив напрямую через Vortex / MO2).",
                "2. Форки OptiScaler (где [Plugins] Path = auto указывает на .\\OptiScaler\\plugins\\):",
                "   поместите оба файла в:",
                "     <Папка игры>\\Stalker2\\Binaries\\Win64\\OptiScaler\\plugins\\",
                "   (или в папку, указанную в параметре Path секции [Plugins] в OptiScaler.ini).",
                "3. Откройте OptiScaler.ini и в секции [Plugins] задайте:",
                "     LoadAsiPlugins = true",
                "",
                "Вариант Б — Через Ultimate ASI Loader (x64) (если OptiScaler не используется):",
                "1. Оставьте чужой version.dll в <Папка игры>\\Stalker2\\Binaries\\Win64\\.",
                "2. Скачайте Ultimate ASI Loader (x64) (dinput8-x64.zip с GitHub ThirteenAG), распакуйте",
                "   в Win64\\ и переименуйте в dsound.dll (или winhttp.dll — не конфликтует с OptiScaler",
                "   dxgi.dll, S2AE winmm.dll и UE4SS dwmapi.dll).",
                "3. Поместите Stalker2PerfFix.asi и Stalker2PerfFix.ini в Win64\\plugins\\ (или scripts\\ / Win64\\).",
                "4. Linux / Steam Deck (Proton): добавьте в параметры запуска Steam:",
                '     WINEDLLOVERRIDES="version,dsound=n,b" %command%',
                "",
                "Проверка работы:",
                "Запустите игру и откройте Stalker2PerfFix.log рядом с Stalker2PerfFix.asi (или в Win64\\).",
                f"В начале лога должно быть: [core] Stalker2PerfFix {verify_ver} initialized (mode: asi)",
            ]
        return [
            "ВСТАНОВЛЕННЯ",
            "------------",
            "Використовуйте цю редакцію, якщо version.dll у Win64\\ уже зайнятий іншим модом",
            "(наприклад, Environment Bullet Ricochets або проксі Frame Generation).",
            "",
            "ВАЖЛИВО:",
            "- Не тримайте одночасно version.dll і Stalker2PerfFix.asi цього мода.",
            '- Не додавайте "-loadlate" до назви файлу — стартові CVar потребують ранньої ін\'єкції.',
            "- Тримайте Stalker2PerfFix.ini поруч із Stalker2PerfFix.asi (або у Win64\\ як запасний шлях).",
            "",
            "Варіант А — Через OptiScaler і форки OptiScaler (наприклад, HelixSR):",
            "1. Звичайний OptiScaler: помістіть Stalker2PerfFix.asi та Stalker2PerfFix.ini до:",
            "     <Тека гри>\\Stalker2\\Binaries\\Win64\\plugins\\",
            "   (або встановіть архів напряму через Vortex / MO2).",
            "2. Форки OptiScaler (де [Plugins] Path = auto веде до .\\OptiScaler\\plugins\\):",
            "   помістіть обидва файли до:",
            "     <Тека гри>\\Stalker2\\Binaries\\Win64\\OptiScaler\\plugins\\",
            "   (або до теки, зазначеної в параметрі Path секції [Plugins] в OptiScaler.ini).",
            "3. Відкрийте OptiScaler.ini та в секції [Plugins] задайте:",
            "     LoadAsiPlugins = true",
            "",
            "Варіант Б — Через Ultimate ASI Loader (x64) (якщо OptiScaler не використовується):",
            "1. Залиште чужий version.dll у <Тека гри>\\Stalker2\\Binaries\\Win64\\.",
            "2. Завантажте Ultimate ASI Loader (x64) (dinput8-x64.zip із GitHub ThirteenAG), розпакуйте",
            "   до Win64\\ і перейменуйте на dsound.dll (або winhttp.dll — не конфліктує з OptiScaler",
            "   dxgi.dll, S2AE winmm.dll та UE4SS dwmapi.dll).",
            "3. Помістіть Stalker2PerfFix.asi та Stalker2PerfFix.ini до Win64\\plugins\\ (або scripts\\ / Win64\\).",
            "4. Linux / Steam Deck (Proton): додайте в параметри запуску Steam:",
            '     WINEDLLOVERRIDES="version,dsound=n,b" %command%',
            "",
            "Перевірка роботи:",
            "Запустіть гру та відкрийте Stalker2PerfFix.log поруч із Stalker2PerfFix.asi (або у Win64\\).",
            f"На початку логу має бути: [core] Stalker2PerfFix {verify_ver} initialized (mode: asi)",
        ]

    if edition == "Xbox_DLL":
        if lang == "en":
            return [
                "INSTALLATION",
                "------------",
                "1. Manual: Extract version.dll and Stalker2PerfFix.ini into:",
                "     C:\\XboxGames\\S.T.A.L.K.E.R. 2- Heart of Chornobyl\\Content\\Stalker2\\Binaries\\WinGDK\\",
                "   (next to Stalker2-WinGDK-Shipping.exe), OR extract the archive's Stalker2\\ folder",
                "   into the game's Content\\ directory.",
                "2. Vortex / MO2: Install this archive pointing the mod root at ...\\Content\\",
                "   (archive root is Stalker2\\Binaries\\WinGDK\\).",
                "3. Conflict check: If another mod already uses version.dll in WinGDK\\ (for example a",
                "   Frame Generation proxy or Environment Bullet Ricochets), do NOT overwrite it — use",
                "   the Xbox ASI archive instead. Never keep both version.dll and Stalker2PerfFix.asi.",
                "",
                "How to Verify:",
                "Launch the game and open ...\\Content\\Stalker2\\Binaries\\WinGDK\\Stalker2PerfFix.log.",
                f"You should see: [core] Stalker2PerfFix {verify_ver} initialized (proxy: version.dll)",
            ]
        if lang == "ru":
            return [
                "УСТАНОВКА",
                "---------",
                "1. Вручную: извлеките version.dll и Stalker2PerfFix.ini в папку:",
                "     C:\\XboxGames\\S.T.A.L.K.E.R. 2- Heart of Chornobyl\\Content\\Stalker2\\Binaries\\WinGDK\\",
                "   (рядом с Stalker2-WinGDK-Shipping.exe) или распакуйте папку Stalker2\\ в папку Content\\.",
                "2. Vortex / MO2: установите архив с корнем мода в ...\\Content\\",
                "   (корень архива — Stalker2\\Binaries\\WinGDK\\).",
                "3. Проверка конфликтов: если version.dll в WinGDK\\ уже занят другим модом (например,",
                "   прокси Frame Generation или Environment Bullet Ricochets), не перезаписывайте его —",
                "   используйте архив Xbox ASI. Не держите одновременно version.dll и Stalker2PerfFix.asi.",
                "",
                "Проверка работы:",
                "Запустите игру и откройте ...\\Content\\Stalker2\\Binaries\\WinGDK\\Stalker2PerfFix.log.",
                f"В начале лога должно быть: [core] Stalker2PerfFix {verify_ver} initialized (proxy: version.dll)",
            ]
        return [
            "ВСТАНОВЛЕННЯ",
            "------------",
            "1. Вручну: розпакуйте version.dll і Stalker2PerfFix.ini до теки:",
            "     C:\\XboxGames\\S.T.A.L.K.E.R. 2- Heart of Chornobyl\\Content\\Stalker2\\Binaries\\WinGDK\\",
            "   (поруч із Stalker2-WinGDK-Shipping.exe) або розпакуйте теку Stalker2\\ до теки Content\\.",
            "2. Vortex / MO2: встановіть архів із коренем мода в ...\\Content\\",
            "   (корінь архіву — Stalker2\\Binaries\\WinGDK\\).",
            "3. Перевірка конфліктів: якщо version.dll у WinGDK\\ уже зайнятий іншим модом (наприклад,",
            "   проксі Frame Generation або Environment Bullet Ricochets), не перезаписуйте його —",
            "   скористайтеся архівом Xbox ASI. Не тримайте одночасно version.dll і Stalker2PerfFix.asi.",
            "",
            "Перевірка роботи:",
            "Запустіть гру та відкрийте ...\\Content\\Stalker2\\Binaries\\WinGDK\\Stalker2PerfFix.log.",
            f"На початку логу має бути: [core] Stalker2PerfFix {verify_ver} initialized (proxy: version.dll)",
        ]

    # Xbox_ASI
    if lang == "en":
        return [
            "INSTALLATION",
            "------------",
            "Use this edition for Xbox App / MS Store (WinGDK) when another mod already uses",
            "version.dll (for example: a Frame Generation version.dll proxy or Bullet Ricochets).",
            "",
            "IMPORTANT:",
            "- Keep ONLY ONE edition (do NOT keep both version.dll and Stalker2PerfFix.asi from this mod).",
            '- Do NOT append "-loadlate" to the filename — startup CVars require early injection.',
            "- Keep Stalker2PerfFix.ini next to Stalker2PerfFix.asi (or in WinGDK\\ as fallback).",
            "",
            "Method A — Via OptiScaler & OptiScaler Forks (e.g. HelixSR / custom builds):",
            "1. Standard OptiScaler: Place Stalker2PerfFix.asi and Stalker2PerfFix.ini in:",
            "     C:\\XboxGames\\S.T.A.L.K.E.R. 2- Heart of Chornobyl\\Content\\Stalker2\\Binaries\\WinGDK\\plugins\\",
            "   (Or install this archive via Vortex / MO2 targeting ...\\Content\\.)",
            "2. OptiScaler Forks (when [Plugins] Path = auto points to .\\OptiScaler\\plugins\\):",
            "   Place both files in:",
            "     ...\\Content\\Stalker2\\Binaries\\WinGDK\\OptiScaler\\plugins\\",
            "   (or whichever folder [Plugins] -> Path points to in OptiScaler.ini).",
            "3. Open OptiScaler.ini and under [Plugins] set:",
            "     LoadAsiPlugins = true",
            "",
            "Method B — Via Ultimate ASI Loader (x64) (No OptiScaler needed):",
            "1. Keep the other mod's version.dll in ...\\Content\\Stalker2\\Binaries\\WinGDK\\.",
            "2. Download Ultimate ASI Loader (x64) (dinput8-x64.zip from ThirteenAG's GitHub),",
            "   extract it into WinGDK\\, and rename the loader DLL to dsound.dll (or winhttp.dll —",
            "   avoids OptiScaler dxgi.dll, S2AE winmm.dll, and UE4SS dwmapi.dll).",
            "3. Place Stalker2PerfFix.asi and Stalker2PerfFix.ini in WinGDK\\plugins\\ (or scripts\\ / WinGDK\\).",
            "",
            "How to Verify:",
            "Launch the game and open Stalker2PerfFix.log next to Stalker2PerfFix.asi (or in WinGDK\\).",
            f"You should see: [core] Stalker2PerfFix {verify_ver} initialized (mode: asi)",
        ]
    if lang == "ru":
        return [
            "УСТАНОВКА",
            "---------",
            "Используйте эту редакцию для Xbox App / MS Store (WinGDK), если version.dll в папке",
            "WinGDK\\ уже занят другим модом (например, прокси Frame Generation или Bullet Ricochets).",
            "",
            "ВАЖНО:",
            "- Не держите одновременно version.dll и Stalker2PerfFix.asi этого мода.",
            '- Не добавляйте "-loadlate" к имени файла — стартовые CVar требуют ранней инъекции.',
            "- Храните Stalker2PerfFix.ini рядом с Stalker2PerfFix.asi (или в WinGDK\\ как запасной путь).",
            "",
            "Вариант А — Через OptiScaler и форки OptiScaler (например, HelixSR):",
            "1. Обычный OptiScaler: поместите Stalker2PerfFix.asi и Stalker2PerfFix.ini в:",
            "     C:\\XboxGames\\S.T.A.L.K.E.R. 2- Heart of Chornobyl\\Content\\Stalker2\\Binaries\\WinGDK\\plugins\\",
            "   (или установите архив через Vortex / MO2 с корнем в ...\\Content\\).",
            "2. Форки OptiScaler (где [Plugins] Path = auto указывает на .\\OptiScaler\\plugins\\):",
            "   поместите оба файла в:",
            "     ...\\Content\\Stalker2\\Binaries\\WinGDK\\OptiScaler\\plugins\\",
            "   (или в папку, указанную в параметре Path секции [Plugins] в OptiScaler.ini).",
            "3. Откройте OptiScaler.ini и в секции [Plugins] задайте:",
            "     LoadAsiPlugins = true",
            "",
            "Вариант Б — Через Ultimate ASI Loader (x64) (если OptiScaler не используется):",
            "1. Оставьте чужой version.dll в ...\\Content\\Stalker2\\Binaries\\WinGDK\\.",
            "2. Скачайте Ultimate ASI Loader (x64) (dinput8-x64.zip с GitHub ThirteenAG), распакуйте",
            "   в WinGDK\\ и переименуйте в dsound.dll (или winhttp.dll — не конфликтует с OptiScaler",
            "   dxgi.dll, S2AE winmm.dll и UE4SS dwmapi.dll).",
            "3. Поместите Stalker2PerfFix.asi и Stalker2PerfFix.ini в WinGDK\\plugins\\ (или scripts\\ / WinGDK\\).",
            "",
            "Проверка работы:",
            "Запустите игру и откройте Stalker2PerfFix.log рядом с Stalker2PerfFix.asi (или в WinGDK\\).",
            f"В начале лога должно быть: [core] Stalker2PerfFix {verify_ver} initialized (mode: asi)",
        ]
    return [
        "ВСТАНОВЛЕННЯ",
        "------------",
        "Використовуйте цю редакцію для Xbox App / MS Store (WinGDK), якщо version.dll у теці",
        "WinGDK\\ уже зайнятий іншим модом (наприклад, проксі Frame Generation або Bullet Ricochets).",
        "",
        "ВАЖЛИВО:",
        "- Не тримайте одночасно version.dll і Stalker2PerfFix.asi цього мода.",
        '- Не додавайте "-loadlate" до назви файлу — стартові CVar потребують ранньої ін\'єкції.',
        "- Тримайте Stalker2PerfFix.ini поруч із Stalker2PerfFix.asi (або у WinGDK\\ як запасний шлях).",
        "",
        "Варіант А — Через OptiScaler і форки OptiScaler (наприклад, HelixSR):",
        "1. Звичайний OptiScaler: помістіть Stalker2PerfFix.asi та Stalker2PerfFix.ini до:",
        "     C:\\XboxGames\\S.T.A.L.K.E.R. 2- Heart of Chornobyl\\Content\\Stalker2\\Binaries\\WinGDK\\plugins\\",
        "   (або встановіть архів через Vortex / MO2 із коренем у ...\\Content\\).",
        "2. Форки OptiScaler (де [Plugins] Path = auto веде до .\\OptiScaler\\plugins\\):",
        "   помістіть обидва файли до:",
        "     ...\\Content\\Stalker2\\Binaries\\WinGDK\\OptiScaler\\plugins\\",
        "   (або до теки, зазначеної в параметрі Path секції [Plugins] в OptiScaler.ini).",
        "3. Відкрийте OptiScaler.ini та в секції [Plugins] задайте:",
        "     LoadAsiPlugins = true",
        "",
        "Варіант Б — Через Ultimate ASI Loader (x64) (якщо OptiScaler не використовується):",
        "1. Залиште чужий version.dll у ...\\Content\\Stalker2\\Binaries\\WinGDK\\.",
        "2. Завантажте Ultimate ASI Loader (x64) (dinput8-x64.zip із GitHub ThirteenAG), розпакуйте",
        "   до WinGDK\\ і перейменуйте на dsound.dll (або winhttp.dll — не конфліктує з OptiScaler",
        "   dxgi.dll, S2AE winmm.dll та UE4SS dwmapi.dll).",
        "3. Помістіть Stalker2PerfFix.asi та Stalker2PerfFix.ini до WinGDK\\plugins\\ (або scripts\\ / WinGDK\\).",
        "",
        "Перевірка роботи:",
        "Запустіть гру та відкрийте Stalker2PerfFix.log поруч із Stalker2PerfFix.asi (або у WinGDK\\).",
        f"На початку логу має бути: [core] Stalker2PerfFix {verify_ver} initialized (mode: asi)",
    ]


def render_updating(edition: str, lang: str) -> list[str]:
    """Render Updating from ANY older version instructions for this binary type."""
    is_asi = edition.endswith("_ASI")
    binary_name = "Stalker2PerfFix.asi" if is_asi else "version.dll"
    other_name = "version.dll" if is_asi else "Stalker2PerfFix.asi"

    if lang == "en":
        return [
            "UPDATING FROM ANY OLDER VERSION",
            "-------------------------------",
            "1. Close the game completely.",
            f"2. Overwrite BOTH {binary_name} and Stalker2PerfFix.ini with the files from",
            "   this archive so newly added or promoted optimizations activate automatically.",
            "3. (Optional) If you edited opt-in flags in Stalker2PerfFix.ini, back it up first",
            "   and re-apply your custom values afterward. If switching from",
            f"   {other_name}, delete that older edition's binary first.",
        ]
    if lang == "ru":
        return [
            "ОБНОВЛЕНИЕ С ЛЮБОЙ СТАРОЙ ВЕРСИИ",
            "--------------------------------",
            "1. Полностью закройте игру.",
            f"2. Замените ОБА файла ({binary_name} и Stalker2PerfFix.ini) файлами из нового",
            "   архива, чтобы новые или продвинутые по умолчанию оптимизации включились сразу.",
            "3. (Опционально) Если вы меняли opt-in параметры в Stalker2PerfFix.ini, сначала",
            "   сделайте резервную копию и перенесите свои правки после замены. При переходе с",
            f"   {other_name} сначала удалите файл прежней редакции.",
        ]
    return [
        "ОНОВЛЕННЯ З БУДЬ-ЯКОЇ СТАРОЇ ВЕРСІЇ",
        "----------------------------------",
        "1. Повністю закрийте гру.",
        f"2. Замініть ОБИДВА файли ({binary_name} і Stalker2PerfFix.ini) файлами з нового",
        "   архіву, щоб нові або активовані за замовчуванням оптимізації увімкнулися одразу.",
        "3. (Опціонально) Якщо ви змінювали opt-in параметри в Stalker2PerfFix.ini, спершу",
        "   зробіть резервну копію та перенесіть свої правки після заміни. У разі переходу з",
        f"   {other_name} спершу видаліть файл попередньої редакції.",
    ]


def render_optional_tweaks(parsed: NexusParsed, lang: str) -> list[str]:
    """Render Optional Tweaks section parsed from Nexus_Description.txt."""
    if lang == "en":
        lines = [
            "OPTIONAL TWEAKS (Stalker2PerfFix.ini)",
            "-------------------------------------",
            "Every setting reloads live every second without restarting the game:",
        ]
        lines.extend(f"- {item}" for item in parsed.optional_tweaks_en)
        return lines

    if lang == "ru":
        lines = [
            "ОПЦИОНАЛЬНЫЕ ТВИКИ (Stalker2PerfFix.ini)",
            "----------------------------------------",
            "Все настройки подхватываются на лету каждую секунду без перезапуска игры:",
        ]
        lines.extend(f"- {item}" for item in parsed.optional_tweaks_ru)
        return lines

    lines = [
        "ОПЦІОНАЛЬНІ ТВІКИ (Stalker2PerfFix.ini)",
        "---------------------------------------",
        "Усі налаштування підхоплюються на льоту щосекунди без перезапуску гри:",
    ]
    lines.extend(f"- {item}" for item in parsed.optional_tweaks_ua)
    return lines


def render_uninstallation(edition: str, lang: str) -> list[str]:
    """Render edition-specific Uninstallation section."""
    is_xbox = edition.startswith("Xbox_")
    is_asi = edition.endswith("_ASI")
    if is_xbox:
        base_dir = "...\\Content\\Stalker2\\Binaries\\WinGDK\\"
        plugin_dirs = "WinGDK\\plugins\\ (or WinGDK\\OptiScaler\\plugins\\)"
        plugin_dirs_ru = "WinGDK\\plugins\\ (или WinGDK\\OptiScaler\\plugins\\)"
        plugin_dirs_ua = "WinGDK\\plugins\\ (або WinGDK\\OptiScaler\\plugins\\)"
    else:
        base_dir = "Stalker2\\Binaries\\Win64\\"
        plugin_dirs = "Win64\\plugins\\ (or Win64\\OptiScaler\\plugins\\)"
        plugin_dirs_ru = "Win64\\plugins\\ (или Win64\\OptiScaler\\plugins\\)"
        plugin_dirs_ua = "Win64\\plugins\\ (або Win64\\OptiScaler\\plugins\\)"

    if not is_asi:
        if lang == "en":
            return [
                "UNINSTALLATION",
                "--------------",
                "- Delete version.dll, Stalker2PerfFix.ini, Stalker2PerfFix.log, and",
                f"  Stalker2PerfFix-hitches.csv from {base_dir}.",
                "- Or temporarily disable everything live without removing files by setting",
                "  Enabled=0 under [General] in Stalker2PerfFix.ini.",
            ]
        if lang == "ru":
            return [
                "ДЕИНСТАЛЛЯЦИЯ",
                "-------------",
                "- Удалите version.dll, Stalker2PerfFix.ini, Stalker2PerfFix.log и",
                f"  Stalker2PerfFix-hitches.csv из папки {base_dir}.",
                "- Либо временно отключите все фиксы на лету без удаления файлов, задав",
                "  Enabled=0 в секции [General] файла Stalker2PerfFix.ini.",
            ]
        return [
            "ВИДАЛЕННЯ",
            "---------",
            "- Видаліть version.dll, Stalker2PerfFix.ini, Stalker2PerfFix.log і",
            f"  Stalker2PerfFix-hitches.csv із теки {base_dir}.",
            "- Або тимчасово вимкніть усі фікси на льоту без видалення файлів, задавши",
            "  Enabled=0 у секції [General] файлу Stalker2PerfFix.ini.",
        ]

    # ASI edition
    if lang == "en":
        return [
            "UNINSTALLATION",
            "--------------",
            "- Delete Stalker2PerfFix.asi, Stalker2PerfFix.ini, Stalker2PerfFix.log, and",
            f"  Stalker2PerfFix-hitches.csv from {plugin_dirs}, or from {base_dir}.",
            "- If you installed Ultimate ASI Loader (dsound.dll / winhttp.dll) solely for this",
            f"  mod, you may also remove that loader DLL from {base_dir}.",
            "- Or temporarily disable everything live without removing files by setting",
            "  Enabled=0 under [General] in Stalker2PerfFix.ini.",
        ]
    if lang == "ru":
        return [
            "ДЕИНСТАЛЛЯЦИЯ",
            "-------------",
            "- Удалите Stalker2PerfFix.asi, Stalker2PerfFix.ini, Stalker2PerfFix.log и",
            f"  Stalker2PerfFix-hitches.csv из папки {plugin_dirs_ru}, либо из {base_dir}.",
            "- Если Ultimate ASI Loader (dsound.dll / winhttp.dll) ставился только ради этого",
            f"  мода, его также можно удалить из {base_dir}.",
            "- Либо временно отключите все фиксы на лету без удаления файлов, задав",
            "  Enabled=0 в секции [General] файла Stalker2PerfFix.ini.",
        ]
    return [
        "ВИДАЛЕННЯ",
        "---------",
        "- Видаліть Stalker2PerfFix.asi, Stalker2PerfFix.ini, Stalker2PerfFix.log і",
        f"  Stalker2PerfFix-hitches.csv із теки {plugin_dirs_ua}, або з {base_dir}.",
        "- Якщо Ultimate ASI Loader (dsound.dll / winhttp.dll) встановлювався лише для цього",
        f"  мода, його також можна видалити з {base_dir}.",
        "- Або тимчасово вимкніть усі фікси на льоту без видалення файлів, задавши",
        "  Enabled=0 у секції [General] файлу Stalker2PerfFix.ini.",
    ]


def render_links(parsed: NexusParsed, lang: str) -> list[str]:
    """Render footer links section."""
    if lang == "en":
        return [
            "LINKS",
            "-----",
            f"Nexus Mods: {NEXUS_MOD_URL}",
            f"GitHub:     {parsed.github_url}",
        ]
    if lang == "ru":
        return [
            "ССЫЛКИ",
            "------",
            f"Nexus Mods: {NEXUS_MOD_URL}",
            f"GitHub:     {parsed.github_url}",
        ]
    return [
        "ПОСИЛАННЯ",
        "---------",
        f"Nexus Mods: {NEXUS_MOD_URL}",
        f"GitHub:     {parsed.github_url}",
    ]


def render_readme(
    parsed: NexusParsed,
    edition: str,
    lang: str,
    version_tag: str | None,
) -> str:
    """Assemble one complete plain-text README with CRLF line endings."""
    version_label = f"v{version_tag.lstrip('v')}" if version_tag else ""
    verify_ver = version_label if version_label else "vX.Y.Z"

    blocks = [
        render_short_description(parsed, edition, lang, version_label),
        render_installation(edition, lang, verify_ver),
        render_updating(edition, lang),
        render_optional_tweaks(parsed, lang),
        render_uninstallation(edition, lang),
        render_links(parsed, lang),
    ]
    lines: list[str] = []
    for idx, block in enumerate(blocks):
        if idx > 0:
            lines.append("")
        lines.extend(block)
    return "\r\n".join(lines) + "\r\n"


def main(argv: list[str] | None = None) -> int:
    repo_root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(
        description="Generate 12 archive READMEs (4 editions x 3 languages) from Nexus_Description.txt"
    )
    parser.add_argument(
        "--nexus",
        type=Path,
        default=repo_root / "docs" / "publishing" / "Nexus_Description.txt",
        help="Path to Nexus_Description.txt",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=repo_root / "docs" / "publishing" / "archive_readmes",
        help="Output root directory containing Steam_DLL/Steam_ASI/Xbox_DLL/Xbox_ASI",
    )
    parser.add_argument(
        "--version",
        type=str,
        default=None,
        help="Optional release version (e.g. 1.2.0) to stamp into headers and log verify line",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Verify all 12 files on disk match freshly generated output without writing",
    )
    args = parser.parse_args(argv)

    parsed = parse_nexus_description(args.nexus)
    mismatches: list[Path] = []
    written = 0

    for edition in EDITIONS:
        edition_dir = args.out / edition
        if not args.check:
            edition_dir.mkdir(parents=True, exist_ok=True)
        for lang in LANGUAGES:
            target = edition_dir / LANG_FILENAMES[lang]
            rendered = render_readme(parsed, edition, lang, args.version).encode("utf-8")
            if args.check:
                if not target.is_file() or target.read_bytes() != rendered:
                    mismatches.append(target)
            else:
                target.write_bytes(rendered)
                written += 1

    if args.check:
        if mismatches:
            print("Archive README drift detected:", file=sys.stderr)
            for path in mismatches:
                print(f"  - {path}", file=sys.stderr)
            return 1
        print(
            f"OK: all 12 archive READMEs match {args.nexus.name} "
            f"({parsed.active_count} active / +{parsed.optin_count} opt-in, "
            f"{len(parsed.optional_tweaks_en)} optional tweaks)"
        )
        return 0

    print(
        f"Generated {written} archive READMEs in {args.out} "
        f"({parsed.active_count} active / +{parsed.optin_count} opt-in, "
        f"{len(parsed.optional_tweaks_en)} optional tweaks)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
