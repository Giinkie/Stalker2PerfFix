// Stage 7 Subsystem GPU/CPU/Audio/Physics/Foliage/UI Optimizations ([subsys]):
// All 22 CVars binary-verified in Stalker2-Win64-Shipping.exe (TimeDateStamp 0x2B1AEEBF, SizeOfImage 0x0B954000):
// Active zero-visual-loss Stage 7A (16):
//   r.Lighting.ShadingModelSorting.UseForBatchedLights        TcvBool  reg 0x03AF9B40 -> slot data+0x0A14EE38 (reader 0x02996E4)
//   r.VolumetricCloud.EmptySpaceSkipping                      TcvInt   reg 0x03A82F8B -> slot data+0x0A1BBD50 (reader 0x02BA5C9)
//   r.CloudDefaultTexturesNoFastClear                         TcvInt   reg 0x03A833DF -> slot data+0x0A1BD170 (1->0, reader 0x02BC8FB)
//   r.ApproximateOcclusionQueries                             TcvInt   reg 0x02D8D4C4 -> slot data+0x0A24C148 (reader 0x01DB4E2)
//   r.Water.WaterMesh.OcclusionCulling                        TcvInt   reg 0x03B0BC89 -> slot data+0x0B157128 (reader 0x6EFBAE7)
//   r.MorphTarget.SkipLODsWithoutMorphData                    RefFloat reg 0x03A235AC -> var  data+0x0A24FF3C (0->1.0f, reader 0x00A0601)
//   r.DistanceFields.ParallelUpdate                           RefInt   reg 0x03C20F1B -> var  data+0x0A12CB10 (reader 0x23C5F3E)
//   au.DisableParallelSourceProcessing                        RefInt   reg 0x03B6CAFF -> var  data+0x09ED31DC (1->0, reader 0x07D99A5)
//   gsc.Misc.ParticlePooling.ForceEnable                      TcvInt   reg 0x039054FA -> slot data+0x0ADBC690 (reader 0x0A53268)
//   r.Emitter.FastPoolEnable                                  RefInt   reg 0x03AC7694 -> var  data+0x0A2448D8 (reader 0x587FE8D)
//   p.Chaos.AccelerationStructureCacheOverlappingLeaves       RefInt   reg 0x03BF72BA -> var  data+0x0A10AB38 (reader 0x22D7FA5)
//   p.SkipShapeCreationForEmptyBodySetup                      RefBool  reg 0x03B93128 -> var  data+0x0A247600 (reader 0x232DFEB)
//   p.CollisionDisableCulledContacts                          RefInt   reg 0x03BF7771 -> var  data+0x0A10AC80 (reader 0x2E9CED9)
//   grass.GrassMap.UseAsyncFetch                              RefInt   reg 0x03B06C71 -> var  data+0x0A1F7388 (reader 0x502F8A3)
//   Slate.DeferRetainedRenderingRenderThread                  RefInt   reg 0x03B53CAC -> var  data+0x0A20A7D0 (reader 0x019CC74)
//   Slate.WorldWidgetIgnoreNotVisibleWidgets                  RefBool  reg 0x03B53D5F -> var  data+0x0A20A840 (reader 0x533FAE6)
// Opt-in experimental Stage 7B (6, default 0):
//   r.Visibility.FrustumCull.UseOctree                        RefBool  reg 0x03B9AC00 -> var  data+0x0A19D5F0 (reader 0x2465F44)
//   LevelStreaming.AsyncRegisterLevelContext.Enabled          RefBool  reg 0x03D3F496 -> var  data+0x0A21B280 (reader 0x005A735)
//   p.Chaos.EnableAsyncInitBody                               RefBool  reg 0x03BF319F -> var  data+0x0A109040 (reader 0x2187881)
//   gc.AllowIncrementalReachability                           RefInt   reg 0x0105E9F5 -> var  data+0x0A0B9A48 (reader 0x0CF01D8)
//   tick.DoAsyncEndOfFrameTasks                               RefInt   reg 0x03AB3DCB -> var  data+0x0A22B628 (reader 0x112185C)
//   D3D12.PSO.DriverOptimizedDiskCache                        TcvInt   reg 0x03B2E0B9 -> slot data+0x0A1C93C0 (reader 0x3695E2D)
#include "common.h"

#include <algorithm>
#include <cstring>

namespace s2pf {
namespace {

enum class SubsysKind { RefInt, RefBool, RefFloat, TcvInt, TcvBool };

struct SubsysVar {
    const char* logName;
    const wchar_t* cvarName;
    size_t nameBytes;
    SubsysKind kind;
    int32_t stockVal;
    int32_t targetOn;
    void* addr = nullptr;
    bool searched = false;
    bool ours = false;
    int32_t applied = 0;
    bool reportedOther = false;
    bool yielded = false;
};

constexpr wchar_t kShadingModelSort[] = L"r.Lighting.ShadingModelSorting.UseForBatchedLights";
constexpr wchar_t kCloudEmptySpaceSkip[] = L"r.VolumetricCloud.EmptySpaceSkipping";
constexpr wchar_t kCloudNoFastClear[] = L"r.CloudDefaultTexturesNoFastClear";
constexpr wchar_t kApproxOcclusionQueries[] = L"r.ApproximateOcclusionQueries";
constexpr wchar_t kWaterMeshOcclusion[] = L"r.Water.WaterMesh.OcclusionCulling";
constexpr wchar_t kMorphSkipEmptyLods[] = L"r.MorphTarget.SkipLODsWithoutMorphData";
constexpr wchar_t kDfParallelUpdate[] = L"r.DistanceFields.ParallelUpdate";
constexpr wchar_t kAudioDisableParallel[] = L"au.DisableParallelSourceProcessing";
constexpr wchar_t kGscParticlePooling[] = L"gsc.Misc.ParticlePooling.ForceEnable";
constexpr wchar_t kEmitterFastPool[] = L"r.Emitter.FastPoolEnable";
constexpr wchar_t kChaosCacheLeaves[] = L"p.Chaos.AccelerationStructureCacheOverlappingLeaves";
constexpr wchar_t kChaosSkipEmptyBody[] = L"p.SkipShapeCreationForEmptyBodySetup";
constexpr wchar_t kChaosDisableCulledContacts[] = L"p.CollisionDisableCulledContacts";
constexpr wchar_t kGrassMapAsyncFetch[] = L"grass.GrassMap.UseAsyncFetch";
constexpr wchar_t kSlateDeferRetained[] = L"Slate.DeferRetainedRenderingRenderThread";
constexpr wchar_t kSlateIgnoreWorldWidgets[] = L"Slate.WorldWidgetIgnoreNotVisibleWidgets";
constexpr wchar_t kFrustumCullOctree[] = L"r.Visibility.FrustumCull.UseOctree";
constexpr wchar_t kLevelAsyncRegister[] = L"LevelStreaming.AsyncRegisterLevelContext.Enabled";
constexpr wchar_t kChaosAsyncInitBody[] = L"p.Chaos.EnableAsyncInitBody";
constexpr wchar_t kGcIncrementalReach[] = L"gc.AllowIncrementalReachability";
constexpr wchar_t kTickAsyncEndOfFrame[] = L"tick.DoAsyncEndOfFrameTasks";
constexpr wchar_t kD3d12DriverPsoCache[] = L"D3D12.PSO.DriverOptimizedDiskCache";

constexpr int32_t kFloatOneBits = 0x3F800000;

SubsysVar g_subsysVars[] = {
    {"Lighting.ShadingModelSortBatched", kShadingModelSort, sizeof(kShadingModelSort), SubsysKind::TcvBool, 0, 1},
    {"Cloud.EmptySpaceSkipping", kCloudEmptySpaceSkip, sizeof(kCloudEmptySpaceSkip), SubsysKind::TcvInt, 0, 1},
    {"Cloud.DefaultTexturesNoFastClear", kCloudNoFastClear, sizeof(kCloudNoFastClear), SubsysKind::TcvInt, 1, 0},
    {"Occlusion.ApproximateQueries", kApproxOcclusionQueries, sizeof(kApproxOcclusionQueries), SubsysKind::TcvInt, 0, 1},
    {"Water.MeshOcclusionCulling", kWaterMeshOcclusion, sizeof(kWaterMeshOcclusion), SubsysKind::TcvInt, 0, 1},
    {"MorphTarget.SkipEmptyLODs", kMorphSkipEmptyLods, sizeof(kMorphSkipEmptyLods), SubsysKind::RefFloat, 0, kFloatOneBits},
    {"DistanceFields.ParallelUpdate", kDfParallelUpdate, sizeof(kDfParallelUpdate), SubsysKind::RefInt, 0, 1},
    {"Audio.DisableParallelSource", kAudioDisableParallel, sizeof(kAudioDisableParallel), SubsysKind::RefInt, 1, 0},
    {"Gsc.ParticlePoolingForce", kGscParticlePooling, sizeof(kGscParticlePooling), SubsysKind::TcvInt, 0, 1},
    {"Emitter.FastPoolEnable", kEmitterFastPool, sizeof(kEmitterFastPool), SubsysKind::RefInt, 0, 1},
    {"Chaos.CacheOverlappingLeaves", kChaosCacheLeaves, sizeof(kChaosCacheLeaves), SubsysKind::RefInt, 0, 1},
    {"Chaos.SkipEmptyBodySetup", kChaosSkipEmptyBody, sizeof(kChaosSkipEmptyBody), SubsysKind::RefBool, 0, 1},
    {"Chaos.DisableCulledContacts", kChaosDisableCulledContacts, sizeof(kChaosDisableCulledContacts), SubsysKind::RefInt, 0, 1},
    {"Grass.MapAsyncFetch", kGrassMapAsyncFetch, sizeof(kGrassMapAsyncFetch), SubsysKind::RefInt, 0, 1},
    {"Slate.DeferRetainedRenderRT", kSlateDeferRetained, sizeof(kSlateDeferRetained), SubsysKind::RefInt, 0, 1},
    {"Slate.IgnoreInvisibleWorldWidgets", kSlateIgnoreWorldWidgets, sizeof(kSlateIgnoreWorldWidgets), SubsysKind::RefBool, 0, 1},
    {"FrustumCull.UseOctree", kFrustumCullOctree, sizeof(kFrustumCullOctree), SubsysKind::RefBool, 0, 1},
    {"LevelStreaming.AsyncRegisterContext", kLevelAsyncRegister, sizeof(kLevelAsyncRegister), SubsysKind::RefBool, 0, 1},
    {"Chaos.AsyncInitBody", kChaosAsyncInitBody, sizeof(kChaosAsyncInitBody), SubsysKind::RefBool, 0, 1},
    {"GC.IncrementalReachability", kGcIncrementalReach, sizeof(kGcIncrementalReach), SubsysKind::RefInt, 0, 1},
    {"Tick.AsyncEndOfFrameTasks", kTickAsyncEndOfFrame, sizeof(kTickAsyncEndOfFrame), SubsysKind::RefInt, 0, 1},
    {"D3D12.DriverOptimizedPsoCache", kD3d12DriverPsoCache, sizeof(kD3d12DriverPsoCache), SubsysKind::TcvInt, 0, 1},
};

constexpr size_t kSubsysVarCount = sizeof(g_subsysVars) / sizeof(g_subsysVars[0]);

constexpr char kRegCvarRef[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ??";
constexpr char kRegCvarRefNoHelp[] =
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";

constexpr char kRegTcv[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "48 8D ?? 24 ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";
constexpr char kRegTcvDirectR8[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "4C 8D 44 24 ?? "
    "E8 ?? ?? ?? ??";
constexpr char kRegTcvDisp32[] =
    "48 8D 0D ?? ?? ?? ?? "
    "48 8D 15 ?? ?? ?? ?? "
    "4C 8D 0D ?? ?? ?? ?? "
    "48 8D BC 24 ?? ?? ?? ?? "
    "49 89 ?? "
    "E8 ?? ?? ?? ??";

constexpr char kCtorRefFloat[] = "FF 50 30";
constexpr char kCtorRefInt[] = "FF 50 38";
constexpr char kCtorRefBool[] = "FF 50 40";
constexpr char kCtorAsIntStore[] = "FF 50 68 48 89 46 10";
constexpr char kCtorAsBoolStore[] = "FF 50 60 48 89 46 10";

constexpr char kReadCmpDwordZero[] = "83 3D ?? ?? ?? ?? 00";
constexpr char kReadMovEax[] = "8B 05 ?? ?? ?? ??";
constexpr char kReadCmpDwordR13[] = "44 39 2D ?? ?? ?? ??";

constexpr char kReadCmpByteZero[] = "80 3D ?? ?? ?? ?? 00";
constexpr char kReadMovCl[] = "8A 0D ?? ?? ?? ??";
constexpr char kReadMovBl[] = "8A 1D ?? ?? ?? ??";

constexpr char kReadMovssXmm0[] = "F3 0F 10 05 ?? ?? ?? ??";

constexpr char kReadMovRax[] = "48 8B 05 ?? ?? ?? ??";
constexpr char kReadMovRcx[] = "48 8B 0D ?? ?? ?? ??";
constexpr char kReadMovRdi[] = "48 8B 3D ?? ?? ?? ??";
constexpr char kReadMovR13[] = "4C 8B 2D ?? ?? ?? ??";
constexpr char kReadMovR14[] = "4C 8B 35 ?? ?? ?? ??";

ULONGLONG g_initTickMs = 0;

float BitsToFloat(int32_t bits)
{
    float v = 0.0f;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

const uint8_t* FindUniqueUtf16(const Section& sec, const wchar_t* str, size_t byteLen)
{
    if (!sec.begin || !sec.end || sec.Size() < byteLen) return nullptr;
    const uint8_t* hit = nullptr;
    for (const uint8_t* p = sec.begin; p + byteLen <= sec.end; p += 2) {
        if (std::memcmp(p, str, byteLen) != 0) continue;
        if (hit) return nullptr;
        hit = p;
    }
    return hit;
}

bool HasRefIntReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpDwordZero, 2, 7, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovEax, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadCmpDwordR13, 3, 7, varAddr, 1).empty();
}

bool HasRefBoolReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadCmpByteZero, 2, 7, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovCl, 2, 6, varAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovBl, 2, 6, varAddr, 1).empty();
}

bool HasRefFloatReader(const GameModule& game, const uint8_t* varAddr)
{
    return !FindRipRefs(game.text, kReadMovssXmm0, 4, 8, varAddr, 1).empty();
}

bool HasTcvReader(const GameModule& game, const uint8_t* slotAddr)
{
    return !FindRipRefs(game.text, kReadMovRax, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRcx, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovRdi, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR13, 3, 7, slotAddr, 1).empty() ||
           !FindRipRefs(game.text, kReadMovR14, 3, 7, slotAddr, 1).empty();
}

bool FindOneSubsysVar(const GameModule& game, SubsysVar& v)
{
    const uint8_t* const namePtr = FindUniqueUtf16(game.rdata, v.cvarName, v.nameBytes);
    if (!namePtr) {
        Log("[subsys] %s name not found uniquely: disabled", v.logName);
        return false;
    }

    if (v.kind == SubsysKind::RefInt || v.kind == SubsysKind::RefBool || v.kind == SubsysKind::RefFloat) {
        auto regHits = FindRipRefs(game.text, kRegCvarRef, 3, 7, namePtr, 8);
        size_t ctorCallOffset = 21;
        if (regHits.empty()) {
            regHits = FindRipRefs(game.text, kRegCvarRefNoHelp, 3, 7, namePtr, 8);
            ctorCallOffset = 17;
        }
        if (regHits.size() != 1) {
            Log("[subsys] %s Ref reg matched %zu times: disabled", v.logName, regHits.size());
            return false;
        }
        uint8_t* const site = regHits[0];
        uint8_t* const varAddr = RipTarget(site + 7, 3, 7);
        uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
        const size_t valSize = (v.kind == SubsysKind::RefBool) ? sizeof(uint8_t) : sizeof(int32_t);
        if (v.kind != SubsysKind::RefBool && (reinterpret_cast<uintptr_t>(varAddr) & 3u) != 0) {
            Log("[subsys] %s Ref32 var misaligned: disabled", v.logName);
            return false;
        }
        if (!game.data.Contains(varAddr, valSize) || !game.text.Contains(ctor, 0x60)) {
            Log("[subsys] %s Ref pointers out of range: disabled", v.logName);
            return false;
        }

        const Section ctorWindow{ctor, (std::min)(ctor + 0x60, game.text.end)};
        const char* ctorSig = kCtorRefInt;
        if (v.kind == SubsysKind::RefBool) ctorSig = kCtorRefBool;
        else if (v.kind == SubsysKind::RefFloat) ctorSig = kCtorRefFloat;
        if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
            Log("[subsys] %s ctor vtable mismatch: disabled", v.logName);
            return false;
        }

        bool hasReader = false;
        if (v.kind == SubsysKind::RefInt) hasReader = HasRefIntReader(game, varAddr);
        else if (v.kind == SubsysKind::RefBool) hasReader = HasRefBoolReader(game, varAddr);
        else hasReader = HasRefFloatReader(game, varAddr);
        if (!hasReader) {
            Log("[subsys] %s has 0 .text readers at data+0x%zX: disabled",
                v.logName, static_cast<size_t>(varAddr - game.base));
            return false;
        }

        v.addr = varAddr;
        return true;
    }

    auto regHits = FindRipRefs(game.text, kRegTcv, 10, 14, namePtr, 8);
    size_t ctorCallOffset = 29;
    if (regHits.empty()) {
        regHits = FindRipRefs(game.text, kRegTcvDirectR8, 10, 14, namePtr, 8);
        ctorCallOffset = 26;
    }
    if (regHits.empty()) {
        regHits = FindRipRefs(game.text, kRegTcvDisp32, 10, 14, namePtr, 8);
        ctorCallOffset = 32;
    }
    if (regHits.size() != 1) {
        Log("[subsys] %s TCV reg matched %zu times: disabled", v.logName, regHits.size());
        return false;
    }

    uint8_t* const site = regHits[0];
    uint8_t* const autoVar = RipTarget(site, 3, 7);
    uint8_t* const ctor = RipTarget(site + ctorCallOffset, 1, 5);
    uint8_t* const slotAddr = autoVar + 0x10;
    if ((reinterpret_cast<uintptr_t>(autoVar) & 7u) != 0 ||
        !game.data.Contains(slotAddr, sizeof(void*)) ||
        !game.text.Contains(ctor, 0x80)) {
        Log("[subsys] %s TCV pointers out of range: disabled", v.logName);
        return false;
    }

    const Section ctorWindow{ctor, (std::min)(ctor + 0x80, game.text.end)};
    const char* const ctorSig = (v.kind == SubsysKind::TcvInt) ? kCtorAsIntStore : kCtorAsBoolStore;
    if (FindPatternAll(ctorWindow, ctorSig, 4).size() != 1) {
        Log("[subsys] %s ctor vtable store mismatch: disabled", v.logName);
        return false;
    }

    if (!HasTcvReader(game, slotAddr)) {
        Log("[subsys] %s has 0 .text readers at data+0x%zX: disabled",
            v.logName, static_cast<size_t>(slotAddr - game.base));
        return false;
    }

    v.addr = slotAddr;
    return true;
}

void EnsureSubsysEntrySearched(SubsysVar& v)
{
    if (v.searched) return;
    v.searched = true;
    if (g_initTickMs == 0) g_initTickMs = GetTickCount64();
    if (FindOneSubsysVar(Game(), v)) {
        Log("[subsys] located %s at data+0x%zX",
            v.logName, static_cast<size_t>(static_cast<uint8_t*>(v.addr) - Game().base));
    }
}

void WriteRefBool(volatile uint8_t* slot, uint8_t val)
{
    *slot = val;
    MemoryBarrier();
}

void WriteTcvInt(int32_t* values, int32_t val)
{
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[0]), val);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&values[1]), val);
}

void WriteTcvBool(volatile uint8_t* values, uint8_t val)
{
    values[0] = val;
    values[1] = val;
    MemoryBarrier();
}

void LogRef32Set(const SubsysVar& v, const char* verb, int32_t a, int32_t b, bool hasTwo)
{
    if (v.kind == SubsysKind::RefFloat) {
        if (hasTwo) {
            Log("[subsys] %s %s %.1f (was %.1f)", v.logName, verb, BitsToFloat(a), BitsToFloat(b));
        } else {
            Log("[subsys] %s %s %.1f", v.logName, verb, BitsToFloat(a));
        }
    } else {
        if (hasTwo) {
            Log("[subsys] %s %s %d (was %d)", v.logName, verb, a, b);
        } else {
            Log("[subsys] %s %s %d", v.logName, verb, a);
        }
    }
}

void ApplyOneSubsysVar(SubsysVar& v, bool enabled)
{
    if (!v.addr) return;
    if (!enabled) v.yielded = false;

    const bool canReapplyStartup = (g_initTickMs != 0 && (GetTickCount64() - g_initTickMs) < kStartupReapplyWindowMs);
    const int32_t targetVal = v.targetOn;

    if (v.kind == SubsysKind::RefInt || v.kind == SubsysKind::RefFloat) {
        auto* const slot = static_cast<volatile LONG*>(v.addr);
        const LONG cur = *slot;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (cur == v.applied) {
                    InterlockedExchange(slot, v.stockVal);
                    v.applied = 0;
                    LogRef32Set(v, "restored to", v.stockVal, 0, false);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == v.stockVal) {
                InterlockedExchange(slot, targetVal);
                v.ours = true;
                v.applied = targetVal;
                LogRef32Set(v, "set to", targetVal, v.stockVal, true);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                LogRef32Set(v, "already set externally to", cur, 0, false);
            }
        } else if (v.ours) {
            if (cur != v.applied) {
                if (cur == v.stockVal && canReapplyStartup) {
                    InterlockedExchange(slot, targetVal);
                    v.applied = targetVal;
                    LogRef32Set(v, "re-applied to", targetVal, 0, false);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    LogRef32Set(v, "changed externally, yielding at", cur, 0, false);
                }
            }
        }
        return;
    }

    if (v.kind == SubsysKind::RefBool) {
        auto* const slot = static_cast<volatile uint8_t*>(v.addr);
        const uint8_t cur = *slot;
        const uint8_t stockB = static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0);
        const uint8_t targetB = static_cast<uint8_t>(targetVal != 0 ? 1 : 0);
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (cur == static_cast<uint8_t>(v.applied)) {
                    WriteRefBool(slot, stockB);
                    v.applied = 0;
                    Log("[subsys] %s restored to %u", v.logName, static_cast<unsigned>(stockB));
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (cur == stockB) {
                WriteRefBool(slot, targetB);
                v.ours = true;
                v.applied = targetB;
                Log("[subsys] %s set to %u (was %u)",
                    v.logName, static_cast<unsigned>(targetB), static_cast<unsigned>(stockB));
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[subsys] %s is already %u (external config): left untouched",
                    v.logName, static_cast<unsigned>(cur));
            }
        } else if (v.ours) {
            if (cur != static_cast<uint8_t>(v.applied)) {
                if (cur == stockB && canReapplyStartup) {
                    WriteRefBool(slot, targetB);
                    v.applied = targetB;
                    Log("[subsys] %s re-applied to %u after engine startup init",
                        v.logName, static_cast<unsigned>(targetB));
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[subsys] %s changed externally to %u: yielding",
                        v.logName, static_cast<unsigned>(cur));
                }
            }
        }
        return;
    }

    if (v.kind == SubsysKind::TcvInt) {
        int32_t* const values = *static_cast<int32_t* volatile*>(v.addr);
        if (!values) return;
        if (!enabled) {
            if (v.ours) {
                v.ours = false;
                if (values[0] == v.applied && values[1] == v.applied) {
                    WriteTcvInt(values, v.stockVal);
                    v.applied = 0;
                    Log("[subsys] %s restored to %d", v.logName, v.stockVal);
                }
            }
            return;
        }
        if (!v.ours && !v.yielded) {
            if (values[0] == v.stockVal && values[1] == v.stockVal) {
                WriteTcvInt(values, targetVal);
                v.ours = true;
                v.applied = targetVal;
                Log("[subsys] %s set to %d (was %d)", v.logName, targetVal, v.stockVal);
            } else if (!v.reportedOther) {
                v.reportedOther = true;
                Log("[subsys] %s is already %d/%d (external config): left untouched",
                    v.logName, values[0], values[1]);
            }
        } else if (v.ours) {
            if (values[0] != v.applied || values[1] != v.applied) {
                if (values[0] == v.stockVal && values[1] == v.stockVal && canReapplyStartup) {
                    WriteTcvInt(values, targetVal);
                    v.applied = targetVal;
                    Log("[subsys] %s re-applied to %d after engine startup init", v.logName, targetVal);
                } else {
                    v.ours = false;
                    v.yielded = true;
                    v.applied = 0;
                    Log("[subsys] %s changed externally to %d/%d: yielding",
                        v.logName, values[0], values[1]);
                }
            }
        }
        return;
    }

    auto* const values = *static_cast<volatile uint8_t* volatile*>(v.addr);
    if (!values) return;
    const uint8_t stockB = static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0);
    const uint8_t targetB = static_cast<uint8_t>(targetVal != 0 ? 1 : 0);
    if (!enabled) {
        if (v.ours) {
            v.ours = false;
            if (values[0] == static_cast<uint8_t>(v.applied) &&
                values[1] == static_cast<uint8_t>(v.applied)) {
                WriteTcvBool(values, stockB);
                v.applied = 0;
                Log("[subsys] %s restored to %u", v.logName, static_cast<unsigned>(stockB));
            }
        }
        return;
    }
    if (!v.ours && !v.yielded) {
        if (values[0] == stockB && values[1] == stockB) {
            WriteTcvBool(values, targetB);
            v.ours = true;
            v.applied = targetB;
            Log("[subsys] %s set to %u (was %u)",
                v.logName, static_cast<unsigned>(targetB), static_cast<unsigned>(stockB));
        } else if (!v.reportedOther) {
            v.reportedOther = true;
            Log("[subsys] %s is already %u/%u (external config): left untouched",
                v.logName, static_cast<unsigned>(values[0]), static_cast<unsigned>(values[1]));
        }
    } else if (v.ours) {
        if (values[0] != static_cast<uint8_t>(v.applied) ||
            values[1] != static_cast<uint8_t>(v.applied)) {
            if (values[0] == stockB && values[1] == stockB && canReapplyStartup) {
                WriteTcvBool(values, targetB);
                v.applied = targetB;
                Log("[subsys] %s re-applied to %u after engine startup init",
                    v.logName, static_cast<unsigned>(targetB));
            } else {
                v.ours = false;
                v.yielded = true;
                v.applied = 0;
                Log("[subsys] %s changed externally to %u/%u: yielding",
                    v.logName, static_cast<unsigned>(values[0]), static_cast<unsigned>(values[1]));
            }
        }
    }
}

void BuildEnabledArray(const Config& cfg, bool active, bool (&out)[kSubsysVarCount])
{
    out[0] = active && cfg.shadingModelSortBatchedLights;
    out[1] = active && cfg.cloudEmptySpaceSkipping;
    out[2] = active && cfg.cloudDefaultFastClear;
    out[3] = active && cfg.approximateOcclusionQueries;
    out[4] = active && cfg.waterMeshOcclusionCulling;
    out[5] = active && cfg.skipMorphTargetEmptyLODs;
    out[6] = active && cfg.distanceFieldParallelUpdate;
    out[7] = active && cfg.audioParallelSourceProcessing;
    out[8] = active && cfg.gscParticlePoolingForce;
    out[9] = active && cfg.emitterFastPool;
    out[10] = active && cfg.chaosCacheOverlappingLeaves;
    out[11] = active && cfg.chaosSkipEmptyBodySetup;
    out[12] = active && cfg.chaosDisableCulledContacts;
    out[13] = active && cfg.grassMapAsyncFetch;
    out[14] = active && cfg.slateDeferRetainedRender;
    out[15] = active && cfg.slateIgnoreInvisibleWorldWidgets;
    out[16] = active && cfg.frustumCullUseOctree;
    out[17] = active && cfg.asyncRegisterLevelContext;
    out[18] = active && cfg.chaosAsyncInitBody;
    out[19] = active && cfg.gcIncrementalReachability;
    out[20] = active && cfg.asyncEndOfFrameTasks;
    out[21] = active && cfg.d3d12DriverOptimizedPsoCache;
}

}  // namespace

bool FindSubsystemTweaks()
{
    int found = 0;
    for (auto& v : g_subsysVars) {
        EnsureSubsysEntrySearched(v);
        if (v.addr) ++found;
    }
    Log("[subsys] located %d/%zu subsystem CVars", found, kSubsysVarCount);
    return found > 0;
}

void ApplySubsystemTweaks(const Config& cfg, bool active)
{
    bool enabled[kSubsysVarCount]{};
    BuildEnabledArray(cfg, active, enabled);

    for (size_t i = 0; i < kSubsysVarCount; ++i) {
        if (enabled[i] && !g_subsysVars[i].searched) {
            EnsureSubsysEntrySearched(g_subsysVars[i]);
        }
        ApplyOneSubsysVar(g_subsysVars[i], enabled[i]);
    }
}

#ifdef S2PF_SELFTEST
size_t SubsystemTweaksFoundCountForTest()
{
    size_t n = 0;
    for (const auto& v : g_subsysVars) {
        if (v.addr) ++n;
    }
    return n;
}

bool SubsystemTweaksVerifyDynamicForTest(const GameModule& game)
{
    for (size_t i = 0; i < kSubsysVarCount; ++i) {
        const auto& v = g_subsysVars[i];
        const size_t sz = (v.kind == SubsysKind::RefBool) ? sizeof(uint8_t)
                          : (v.kind == SubsysKind::RefInt || v.kind == SubsysKind::RefFloat) ? sizeof(LONG)
                                                                                             : sizeof(void*);
        if (!v.addr || !game.data.Contains(v.addr, sz)) return false;
        for (size_t j = 0; j < i; ++j) {
            if (g_subsysVars[j].addr == v.addr) return false;
        }
        if (v.kind == SubsysKind::RefInt || v.kind == SubsysKind::RefFloat) {
            if (!v.ours || *static_cast<const volatile LONG*>(v.addr) != v.applied || v.applied == v.stockVal) return false;
        } else if (v.kind == SubsysKind::RefBool) {
            if (!v.ours ||
                *static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.applied) ||
                v.applied == v.stockVal) {
                return false;
            }
        }
    }
    return true;
}

bool SubsystemTweaksVerifyRestoredForTest()
{
    for (const auto& v : g_subsysVars) {
        if (v.ours) return false;
        if (v.kind == SubsysKind::RefInt || v.kind == SubsysKind::RefFloat) {
            if (*static_cast<const volatile LONG*>(v.addr) != v.stockVal) return false;
        } else if (v.kind == SubsysKind::RefBool) {
            if (*static_cast<const volatile uint8_t*>(v.addr) != static_cast<uint8_t>(v.stockVal != 0 ? 1 : 0)) {
                return false;
            }
        }
    }
    return true;
}

bool SubsystemTweaksUnitTest()
{
    uint8_t tcvBoolBuf[4] = {0, 0, 0xAA, 0xBB};
    uint8_t* volatile tcvBoolSlot = tcvBoolBuf;
    int32_t cloudNoFastVals[2] = {1, 1};
    int32_t* volatile cloudNoFastSlot = cloudNoFastVals;
    volatile LONG morphFloatBits = 0;
    volatile LONG audioDisableVal = 1;
    uint8_t refBoolBuf[4] = {0, 0x11, 0x22, 0x33};
    volatile LONG dfParallelVal = 0;

    SubsysVar saved[kSubsysVarCount]{};
    std::memcpy(saved, g_subsysVars, sizeof(g_subsysVars));
    const ULONGLONG savedInit = g_initTickMs;

    auto restoreState = [&]() {
        std::memcpy(g_subsysVars, saved, sizeof(g_subsysVars));
        g_initTickMs = savedInit;
    };

    for (auto& v : g_subsysVars) {
        v.addr = nullptr;
        v.searched = true;
        v.ours = false;
        v.applied = 0;
        v.reportedOther = false;
        v.yielded = false;
    }
    // 0: TcvBool (0->1), 2: TcvInt inverted (1->0), 5: RefFloat (0->1.0f bits),
    // 6: RefInt (0->1), 7: RefInt inverted (1->0), 11: RefBool (0->1).
    g_subsysVars[0].addr = const_cast<void*>(static_cast<const volatile void*>(&tcvBoolSlot));
    g_subsysVars[2].addr = const_cast<void*>(static_cast<const volatile void*>(&cloudNoFastSlot));
    g_subsysVars[5].addr = const_cast<void*>(static_cast<const volatile void*>(&morphFloatBits));
    g_subsysVars[6].addr = const_cast<void*>(static_cast<const volatile void*>(&dfParallelVal));
    g_subsysVars[7].addr = const_cast<void*>(static_cast<const volatile void*>(&audioDisableVal));
    g_subsysVars[11].addr = const_cast<void*>(static_cast<const volatile void*>(refBoolBuf));
    g_initTickMs = 0;

    Config testCfg{};
    ApplySubsystemTweaks(testCfg, true);
    if (tcvBoolBuf[0] != 1 || tcvBoolBuf[1] != 1 || tcvBoolBuf[2] != 0xAA || tcvBoolBuf[3] != 0xBB ||
        cloudNoFastVals[0] != 0 || cloudNoFastVals[1] != 0 ||
        morphFloatBits != kFloatOneBits ||
        dfParallelVal != 1 ||
        audioDisableVal != 0 ||
        refBoolBuf[0] != 1 || refBoolBuf[1] != 0x11 || refBoolBuf[2] != 0x22 || refBoolBuf[3] != 0x33) {
        restoreState();
        return false;
    }

    // External override on dfParallelVal must yield cleanly without disturbing other entries.
    dfParallelVal = 5;
    ApplySubsystemTweaks(testCfg, true);
    if (dfParallelVal != 5 || audioDisableVal != 0 || cloudNoFastVals[0] != 0) {
        restoreState();
        return false;
    }

    // Disable must keep externally overridden dfParallelVal=5 while restoring all others cleanly.
    ApplySubsystemTweaks(testCfg, false);
    if (dfParallelVal != 5 ||
        tcvBoolBuf[0] != 0 || tcvBoolBuf[1] != 0 || tcvBoolBuf[2] != 0xAA || tcvBoolBuf[3] != 0xBB ||
        cloudNoFastVals[0] != 1 || cloudNoFastVals[1] != 1 ||
        morphFloatBits != 0 ||
        audioDisableVal != 1 ||
        refBoolBuf[0] != 0 || refBoolBuf[1] != 0x11 || refBoolBuf[2] != 0x22 || refBoolBuf[3] != 0x33) {
        restoreState();
        return false;
    }

    restoreState();
    return true;
}
#endif

}  // namespace s2pf
