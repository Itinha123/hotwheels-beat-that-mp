// WinSock2 (dentro de Multiplayer.h) DEVE vir antes de Windows.h
#include "Multiplayer.h"
#include <Windows.h>
#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <share.h>
#include <string>

#include "Config.h"
#include "GameMemory.h"
#include "Mechanics.h"
#include "AIController.h"

namespace {

HMODULE                        g_module           = nullptr;
std::string                    g_diagPath;
HANDLE                         g_thread           = nullptr;
std::atomic<bool>              g_running{ false };
bool                           g_consoleAllocated = false;
bool                           g_minHookInit      = false;
FILE*                          g_telemetryFile    = nullptr;
std::atomic<DWORD>             g_lastLogTick{ 0 };
std::atomic<unsigned int>      g_updateCallCount{ 0 };
std::atomic<uintptr_t>         g_playerVehFallback{ 0 };
std::atomic<uintptr_t>         g_playerActor{ 0 };
std::atomic<bool>              g_maxStatsActive{ true };
bool                           g_prevMaxStatsKey = false;

std::atomic<bool>              g_actorSearchDone{ false };
// Regra v0.7: somente salto vertical (Espaco), somente com Supercharge ativo, uso livre e 3x mais alto.
float g_jumpCooldown = 0.0f;
bool  g_prevJump     = false;

inline bool IsLoggingActive() {
    return g_consoleAllocated || (g_telemetryFile != nullptr);
}

void LogTelemetryLine(const char* line);

// Estado REAL da barra Hot Wheels (Supercharge) no canto superior direito:
// GSHUD_HOTBAR::Update @ 0x004508B0
std::atomic<int32_t> g_hudState{ 0 };       // +0x168 (0..4)
std::atomic<int32_t> g_hudChargedCnt{ 0 };  // +0x148 (qtd carregada)
std::atomic<float>   g_hudBar{ 0.0f };      // +0x14C (valor)
std::atomic<float>   g_hudThresh{ 0.0f };   // +0x150 (atual/alvo)
std::atomic<float>   g_hudMax{ 0.0f };      // +0x154 (max)
std::atomic<uint8_t> g_hudFlag15C{ 0 };     // +0x15C (bool supercharged)
std::atomic<int32_t> g_lastLoggedHudState{ -999 };
std::atomic<int32_t> g_lastLoggedHudCnt{ -999 };

using NxActorGetVecFn  = GameMemory::Vec3*(__thiscall*)(void* actor, GameMemory::Vec3* out);
using NxActorAddForceFn = void(__thiscall*)(void* actor, const GameMemory::Vec3* force, int mode);

bool IsNpActor(uintptr_t ptr) {
    if (!GameMemory::IsValidAddress(ptr)) return false;
    uintptr_t vtbl = 0;
    if (!GameMemory::SafeReadAbsolute<uintptr_t>(ptr, vtbl)) return false;
    return vtbl == GameMemory::Addresses::NpActorVTable;
}

void ApplyPlayerMaxStats(uintptr_t veh, float dt, const ModConfig& cfg) {
    if (!g_maxStatsActive.load()) return;
    if (dt <= 0.0f || dt > 0.25f) dt = 0.016667f;

    float throttle = 0.0f;
    float rSpd = 0.0f;
    GameMemory::SafeRead<float>(veh, GameMemory::VehicleOffsets::SpeedScalar, throttle);
    GameMemory::SafeRead<float>(veh, GameMemory::VehicleOffsets::RealSpeed, rSpd);

    uintptr_t phys = 0;
    uint32_t physGround = 0;
    if (GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::PhysicsController, phys)
        && GameMemory::IsValidAddress(phys)) {
        GameMemory::SafeRead<uint32_t>(phys, GameMemory::VehicleOffsets::PhysGroundFlag, physGround);
    }
    if (physGround != 0) return;

    uintptr_t actor = 0;
    if (!GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::NxActorPtr, actor) || !IsNpActor(actor)) {
        return;
    }

    GameMemory::Vec3 fwd{}, up{ 0.0f, 1.0f, 0.0f };
    if (!GameMemory::SafeRead<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::ForwardVec, fwd)) return;
    GameMemory::SafeRead<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::UpVec, up);
    const float lenSq = fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z;
    if (lenSq < 0.25f || lenSq > 2.25f) return;

    GameMemory::Vec3 impulse{};
    bool apply = false;

    if (throttle > 0.1f && rSpd < cfg.maxStatsTopSpeed) {
        const float boost = cfg.maxStatsAccel * dt;
        impulse.x += fwd.x * boost;
        impulse.y += fwd.y * boost;
        impulse.z += fwd.z * boost;
        apply = true;
    }

    if (rSpd > 15.0f && cfg.maxStatsDownforce > 0.01f) {
        const float down = cfg.maxStatsDownforce * dt;
        impulse.x -= up.x * down;
        impulse.y -= up.y * down;
        impulse.z -= up.z * down;
        apply = true;
    }

    if (!apply) return;

    uintptr_t* vtbl = *reinterpret_cast<uintptr_t**>(actor);
    auto addForceFn = reinterpret_cast<NxActorAddForceFn>(vtbl[0x110 / 4]);
    __try {
        addForceFn(reinterpret_cast<void*>(actor), &impulse, 2); // NX_VELOCITY_CHANGE
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

uintptr_t FindNxActorInStruct(uintptr_t base, uintptr_t maxBytes, const char* tag, uintptr_t& outOff1, uintptr_t& outOff2) {
    outOff1 = 0;
    outOff2 = 0;
    if (!GameMemory::IsValidAddress(base)) return 0;

    // 1) Busca direta: *(base + off) == NxActor*
    for (uintptr_t off = 0; off < maxBytes; off += 4) {
        uintptr_t p = 0;
        if (GameMemory::SafeRead<uintptr_t>(base, off, p) && IsNpActor(p)) {
            outOff1 = off;
            (void)tag;
            return p;
        }
    }
    // 2) Busca 1 nivel indireta: *(*(base + off1) + off2) == NxActor*
    for (uintptr_t off1 = 0; off1 < maxBytes; off1 += 4) {
        uintptr_t sub = 0;
        if (!GameMemory::SafeRead<uintptr_t>(base, off1, sub) || !GameMemory::IsValidAddress(sub)) continue;
        // Ignora ponteiros que apontam para codigo/.rdata
        if (sub >= 0x00400000 && sub <= 0x00990000) continue;
        for (uintptr_t off2 = 0; off2 < 0x100; off2 += 4) {
            uintptr_t p = 0;
            if (GameMemory::SafeRead<uintptr_t>(sub, off2, p) && IsNpActor(p)) {
                outOff1 = off1;
                outOff2 = off2;
                (void)tag;
                return p;
            }
        }
    }
    return 0;
}

void TryResolveNxActor(uintptr_t veh) {
    if (g_actorSearchDone.load()) return;

    uintptr_t off1 = 0, off2 = 0;
    uintptr_t actor = FindNxActorInStruct(veh, 0x1400, "veh", off1, off2);
    const char* where = "veh";
    if (!actor) {
        uintptr_t phys = 0;
        if (GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::PhysicsController, phys) && GameMemory::IsValidAddress(phys)) {
            actor = FindNxActorInStruct(phys, 0x400, "phys", off1, off2);
            where = "phys";
        }
    }
    g_actorSearchDone.store(true);
    if (actor) {
        g_playerActor.store(actor);
        char msg[256]{};
        std::snprintf(msg, sizeof(msg),
            "[NxActor] ENCONTRADO via %s+0x%X (sub+0x%X) -> actor=0x%08X (vtbl=0x%08X)!",
            where, static_cast<unsigned int>(off1), static_cast<unsigned int>(off2),
            static_cast<unsigned int>(actor), static_cast<unsigned int>(GameMemory::Addresses::NpActorVTable));
        LogTelemetryLine(msg);
    } else {
        LogTelemetryLine("[NxActor] NAO encontrado em veh/phys (verifique vtable ou niveis de indirecao).");
    }
}

void HandlePhysXJumpAndSideJump(uintptr_t veh, float dt, const ModConfig& cfg) {
    if (!cfg.jumpEnabled) return;
    if (dt <= 0.0f || dt > 0.25f) dt = 0.016667f;

    if (g_jumpCooldown > 0.0f) {
        g_jumpCooldown = std::max(0.0f, g_jumpCooldown - dt);
    }

    const bool downJump = (cfg.keyJump > 0) && ((GetAsyncKeyState(cfg.keyJump) & 0x8000) != 0);
    const bool pressJump = downJump && !g_prevJump;
    g_prevJump = downJump;

    if (!pressJump) return;

    // Regra final (v1.2): salto vertical (Espaco) SOMENTE quando o Nitro estiver ativo (veh+0x1328 != 0)
    uint8_t boosting = 0;
    GameMemory::SafeRead<uint8_t>(veh, GameMemory::VehicleOffsets::SuperchargeActive, boosting);
    if (boosting == 0) {
        return;
    }

    if (g_jumpCooldown > 0.0f) {
        return;
    }

    // Leitura direta do NxActor* confirmado em veh+0xD0 (com fallback para g_playerActor)
    uintptr_t actor = 0;
    if (!GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::NxActorPtr, actor) || !IsNpActor(actor)) {
        actor = g_playerActor.load();
    }
    if (!IsNpActor(actor)) {
        LogTelemetryLine("[Jump] NxActor invalido.");
        return;
    }

    GameMemory::Vec3 up{ 0.0f, 1.0f, 0.0f };
    GameMemory::SafeRead<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::UpVec, up);
    if (std::fabs(up.x) + std::fabs(up.y) + std::fabs(up.z) < 0.01f) up = { 0.0f, 1.0f, 0.0f };

    // Salto vertical puro (sem pulos laterais)
    GameMemory::Vec3 impulse{};
    impulse.x = up.x * cfg.jumpForce;
    impulse.y = up.y * cfg.jumpForce;
    impulse.z = up.z * cfg.jumpForce;

    // PhysX 2.4 NxActor::addForce (vtable +0x110), mode 2 = NX_VELOCITY_CHANGE
    uintptr_t* vtbl = *reinterpret_cast<uintptr_t**>(actor);
    auto addForceFn = reinterpret_cast<NxActorAddForceFn>(vtbl[0x110 / 4]);
    __try {
        addForceFn(reinterpret_cast<void*>(actor), &impulse, 2);
        g_jumpCooldown = cfg.jumpCooldownSec;
        if (IsLoggingActive()) {
            char msg[160]{};
            std::snprintf(msg, sizeof(msg),
                "[Jump] NITRO JUMP! impulse=(%.2f,%.2f,%.2f)",
                impulse.x, impulse.y, impulse.z);
            LogTelemetryLine(msg);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LogTelemetryLine("[Jump] Excecao capturada ao chamar NxActor::addForce!");
    }
}

ConfigManager                  g_config;
Mechanics::MechanicsController g_mechanics;
AI::AIController               g_ai;
Multiplayer::MultiplayerManager g_multiplayer;

// Assinatura REAL confirmada em HOT.exe (0x00458580):
// void __thiscall Vehicle::UpdateSubsystems(Vehicle* this)
// (termina com `ret`, usando g_deltaTime global em 0x00960B14)
using VehicleUpdateFn   = void(__thiscall*)(void* vehicleThis);
using HudBoostUpdateFn  = void(__thiscall*)(void* hudThis);
using ReadAIParamsFn    = void(__thiscall*)(void* aiParamsThis, void* parser);
using ReadCatchupFn     = void(__thiscall*)(void* catchupThis, void* parser);
using AIUpdateFn        = void(__thiscall*)(void* aiThis, float dt);
using GetFlamesFn       = int(__thiscall*)(void* progThis, int arg);
using RewardIsLockedFn  = bool(__thiscall*)(void* rewardThis);
using IsItemUnlockedFn  = int(__cdecl*)(int itemId);

VehicleUpdateFn  g_origUpdatePhysics  = nullptr;
HudBoostUpdateFn g_origHudBoost       = nullptr;
ReadAIParamsFn   g_origReadAIParams   = nullptr;
ReadCatchupFn    g_origReadCatchup    = nullptr;
AIUpdateFn       g_origAIUpdate       = nullptr;
GetFlamesFn      g_origGetFlames      = nullptr;
RewardIsLockedFn g_origRewardIsLocked = nullptr;
IsItemUnlockedFn g_origIsItemUnlocked = nullptr;
bool             g_itemDefPatched     = false;

void ApplyUnlockMemoryState(const ModConfig& cfg) {
    // 1) Flag mestre global 0x00953D70 (libera zonas, pistas, modos de menu e carro supremo)
    if (GameMemory::IsValidAddress(GameMemory::Addresses::MasterUnlockFlag)) {
        __try {
            auto* flagPtr = reinterpret_cast<uint8_t*>(GameMemory::Addresses::MasterUnlockFlag);
            const uint8_t desired = cfg.unlockAllEnabled ? 1 : 0;
            if (*flagPtr != desired) {
                *flagPtr = desired;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    // 2) Patch seguro em RAM para ItemDefinition::IsLocked @ 0x00460460 (4 bytes: 8A 41 60 C3 <-> 32 C0 C3 90)
    if (cfg.unlockAllEnabled != g_itemDefPatched
        && GameMemory::IsValidAddress(GameMemory::Addresses::ItemDefIsLockedPatch)) {
        auto* p = reinterpret_cast<uint8_t*>(GameMemory::Addresses::ItemDefIsLockedPatch);
        DWORD oldProt = 0;
        if (VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &oldProt)) {
            if (cfg.unlockAllEnabled) {
                if (p[0] == 0x8A && p[1] == 0x41 && p[2] == 0x60 && p[3] == 0xC3) {
                    p[0] = 0x32; p[1] = 0xC0; p[2] = 0xC3; p[3] = 0x90; // xor al, al; ret; nop
                    g_itemDefPatched = true;
                }
            } else if (g_itemDefPatched) {
                p[0] = 0x8A; p[1] = 0x41; p[2] = 0x60; p[3] = 0xC3; // mov al, [ecx+60h]; ret
                g_itemDefPatched = false;
            }
            DWORD dummy = 0;
            VirtualProtect(p, 4, oldProt, &dummy);
            FlushInstructionCache(GetCurrentProcess(), p, 4);
        }
    }
}

int __fastcall Hooked_GetTotalFlameWheels(void* progThis, void* /*edx*/, int arg) {
    const ModConfig& cfg = g_config.Get();
    if (cfg.unlockAllEnabled) {
        return cfg.unlockFlameWheels; // 781 Rodas de Fogo!
    }
    return g_origGetFlames ? g_origGetFlames(progThis, arg) : 0;
}

bool __fastcall Hooked_FlameRewardIsLocked(void* rewardThis, void* /*edx*/) {
    if (g_config.Get().unlockAllEnabled) {
        return false; // Nao bloqueado (100% liberado!)
    }
    return g_origRewardIsLocked ? g_origRewardIsLocked(rewardThis) : false;
}

int __cdecl Hooked_IsProfileItemUnlocked(int itemId) {
    if (g_config.Get().unlockAllEnabled) {
        return 1; // Item de torneio/evento secreto desbloqueado!
    }
    return g_origIsItemUnlocked ? g_origIsItemUnlocked(itemId) : 0;
}

void LogTelemetryLine(const char* line) {
    if (g_consoleAllocated) {
        std::printf("%s\n", line);
    }
    if (g_telemetryFile) {
        std::fprintf(g_telemetryFile, "%s\n", line);
        std::fflush(g_telemetryFile);
    }
}

void EmitTelemetrySnapshot(uintptr_t vehiclePtr) {
    if (!IsLoggingActive()) {
        return;
    }
    const DWORD now = GetTickCount();
    const DWORD prev = g_lastLogTick.load();
    if (now - prev < 750) {
        return;
    }
    g_lastLogTick.store(now);

    float dt = 0.016667f;
    GameMemory::SafeReadAbsolute<float>(GameMemory::Addresses::GlobalDeltaTime, dt);

    GameMemory::Vec3 pos{};
    GameMemory::Vec3 vel{};
    float realSpeed = 0.0f;
    float boostTimer = 0.0f;
    uint8_t boosting = 0;
    float throttle = 0.0f;
    uintptr_t physPtr = 0x0;
    uint32_t physGround = 0;
    uint8_t physBoost = 0;
    int32_t boostLevel = -1;
    int32_t boostTrig = 0;
    uint8_t p304 = 0;

    GameMemory::SafeRead<GameMemory::Vec3>(vehiclePtr, GameMemory::VehicleOffsets::Position, pos);
    GameMemory::SafeRead<GameMemory::Vec3>(vehiclePtr, GameMemory::VehicleOffsets::Velocity, vel);
    GameMemory::SafeRead<float>(vehiclePtr, GameMemory::VehicleOffsets::RealSpeed, realSpeed);
    GameMemory::SafeRead<float>(vehiclePtr, GameMemory::VehicleOffsets::Supercharge, boostTimer);
    GameMemory::SafeRead<uint8_t>(vehiclePtr, GameMemory::VehicleOffsets::SuperchargeActive, boosting);
    GameMemory::SafeRead<float>(vehiclePtr, GameMemory::VehicleOffsets::SpeedScalar, throttle);
    GameMemory::SafeRead<int32_t>(vehiclePtr, 0x0F28, boostLevel);
    GameMemory::SafeRead<int32_t>(vehiclePtr, 0x0F2C, boostTrig);
    GameMemory::SafeRead<uintptr_t>(vehiclePtr, GameMemory::VehicleOffsets::PhysicsController, physPtr);
    if (GameMemory::IsValidAddress(physPtr)) {
        GameMemory::SafeRead<uint32_t>(physPtr, GameMemory::VehicleOffsets::PhysGroundFlag, physGround);
        GameMemory::SafeRead<uint8_t>(physPtr, GameMemory::VehicleOffsets::PhysBoostFlag, physBoost);
        GameMemory::SafeRead<uint8_t>(physPtr, 0x0304, p304);
    }

    char buf[448]{};
    std::snprintf(
        buf, sizeof(buf),
        "[Tel #%u] veh=0x%08X pos=(%.1f,%.1f,%.1f) rSpd=%.2f boost=%.2f act=%u bLvl=%d bTrig=%d p304=%u pBst=%u gnd=%u",
        g_updateCallCount.load(),
        static_cast<unsigned int>(vehiclePtr),
        pos.x, pos.y, pos.z,
        realSpeed,
        boostTimer,
        static_cast<unsigned int>(boosting),
        boostLevel,
        boostTrig,
        static_cast<unsigned int>(p304),
        static_cast<unsigned int>(physBoost),
        static_cast<unsigned int>(physGround)
    );
    LogTelemetryLine(buf);
}

void ApplyAISpeedBoost(uintptr_t veh, uintptr_t playerVeh, float dt, const ModConfig& cfg) {
    if (!cfg.aiEnabled || cfg.aggressionScale <= 0.01f) return;
    if (dt <= 0.0f || dt > 0.25f) dt = 0.016667f;

    float rSpd = 0.0f;
    GameMemory::SafeRead<float>(veh, GameMemory::VehicleOffsets::RealSpeed, rSpd);
    if (rSpd < 12.0f || rSpd > 102.0f) return;

    // So aplica no solo (evita jogar bots para fora em rampas/loops)
    uintptr_t phys = 0;
    uint32_t physGround = 0;
    if (GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::PhysicsController, phys)
        && GameMemory::IsValidAddress(phys)) {
        GameMemory::SafeRead<uint32_t>(phys, GameMemory::VehicleOffsets::PhysGroundFlag, physGround);
        if (physGround != 0) return;
    }

    uintptr_t actor = 0;
    if (!GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::NxActorPtr, actor) || !IsNpActor(actor)) {
        return;
    }

    GameMemory::Vec3 fwd{};
    if (!GameMemory::SafeRead<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::ForwardVec, fwd)) return;
    const float lenSq = fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z;
    if (lenSq < 0.25f || lenSq > 2.25f) return;

    // Ritmo v1.7: levemente mais forte que v1.6, mas totalmente controlado nas curvas
    float baseAccel = (rSpd >= 45.0f) ? 17.5f : 9.5f;

    // Agressividade extra SOMENTE quando o jogador estiver perto ameacando ultrapassar!
    if (GameMemory::IsValidAddress(playerVeh)) {
        GameMemory::Vec3 aiPos{}, plPos{};
        if (GameMemory::SafeRead<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::Position, aiPos)
            && GameMemory::SafeRead<GameMemory::Vec3>(playerVeh, GameMemory::VehicleOffsets::Position, plPos)) {
            const float dx = aiPos.x - plPos.x;
            const float dy = aiPos.y - plPos.y;
            const float dz = aiPos.z - plPos.z;
            const float distSq = dx * dx + dy * dy + dz * dz;
            if (distSq < (40.0f * 40.0f)) {
                baseAccel *= 1.40f; // Defesa forte e limpa na disputa roda-a-roda!
            }
        }
    }

    const float accelPerSec = baseAccel * std::max(0.0f, std::min(cfg.aggressionScale, 2.5f));
    GameMemory::Vec3 impulse{
        fwd.x * (accelPerSec * dt),
        fwd.y * (accelPerSec * dt),
        fwd.z * (accelPerSec * dt)
    };

    uintptr_t* vtbl = *reinterpret_cast<uintptr_t**>(actor);
    auto addForceFn = reinterpret_cast<NxActorAddForceFn>(vtbl[0x110 / 4]);
    __try {
        addForceFn(reinterpret_cast<void*>(actor), &impulse, 2); // NX_VELOCITY_CHANGE
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void __fastcall Hooked_UpdatePhysics(void* vehicleThis, void* /*edx*/) {
    if (g_origUpdatePhysics) {
        g_origUpdatePhysics(vehicleThis);
    }
    const uintptr_t veh = reinterpret_cast<uintptr_t>(vehicleThis);
    g_updateCallCount.fetch_add(1);

    float dt = 0.016667f;
    GameMemory::SafeReadAbsolute<float>(GameMemory::Addresses::GlobalDeltaTime, dt);

    const ModConfig& cfg = g_config.Get();
    bool isPlayerVeh = false;
    const bool controlledByNetwork = g_multiplayer.OnVehiclePhysicsTick(veh, dt, cfg, isPlayerVeh);

    if (isPlayerVeh) {
        g_playerVehFallback.store(veh);
        if (IsLoggingActive()) {
            EmitTelemetrySnapshot(veh);
        }
        TryResolveNxActor(veh);
        HandlePhysXJumpAndSideJump(veh, dt, cfg);
        ApplyPlayerMaxStats(veh, dt, cfg);
    } else if (!controlledByNetwork) {
        ApplyAISpeedBoost(veh, g_playerVehFallback.load(), dt, cfg);
    }
}

void __fastcall Hooked_HudBoostUpdate(void* hudThis, void* /*edx*/) {
    if (g_origHudBoost) {
        g_origHudBoost(hudThis);
    }
    const uintptr_t hud = reinterpret_cast<uintptr_t>(hudThis);
    int32_t state = 0, cnt = 0;
    float val = 0.0f, cur = 0.0f, maxBar = 0.0f;
    uint8_t flag = 0;
    GameMemory::SafeRead<int32_t>(hud, 0x0168, state);
    GameMemory::SafeRead<int32_t>(hud, 0x0148, cnt);
    GameMemory::SafeRead<float>(hud, 0x014C, val);
    GameMemory::SafeRead<float>(hud, 0x0150, cur);
    GameMemory::SafeRead<float>(hud, 0x0154, maxBar);
    GameMemory::SafeRead<uint8_t>(hud, 0x015C, flag);

    g_hudState.store(state);
    g_hudChargedCnt.store(cnt);
    g_hudBar.store(val);
    g_hudThresh.store(cur);
    g_hudMax.store(maxBar);
    g_hudFlag15C.store(flag);

    if (state != g_lastLoggedHudState.load() || cnt != g_lastLoggedHudCnt.load()) {
        g_lastLoggedHudState.store(state);
        g_lastLoggedHudCnt.store(cnt);
        char msg[200]{};
        std::snprintf(msg, sizeof(msg),
            "[HOTBAR] st=%d cnt=%d flag=%u val=%.2f cur=%.2f max=%.2f",
            state, cnt, static_cast<unsigned int>(flag), val, cur, maxBar);
        LogTelemetryLine(msg);
    }
}

void TuneAIParamsStruct(uintptr_t ai, const ModConfig& cfg) {
    if (!cfg.aiEnabled || !GameMemory::IsValidAddress(ai)) return;

    auto scaleField = [ai](uintptr_t off, float mult, float minVal, float maxVal) {
        float v = 0.0f;
        if (GameMemory::SafeRead<float>(ai, off, v) && v > 0.0001f && v < 1000.0f) {
            float nv = std::max(minVal, std::min(v * mult, maxVal));
            GameMemory::SafeWrite<float>(ai, off, nv);
        }
    };

    // 1) Melhor tracado e velocidade maxima (apex mais fechado, drift/freada limpa e tracao forte)
    const float lookMult  = 1.18f;
    const float brakeMult = 1.20f;
    const float turnMult  = 1.25f;
    const float tracMult  = 1.20f;
    scaleField(0x00, lookMult,  0.0f, 500.0f);
    scaleField(0x04, lookMult,  0.0f, 500.0f);
    scaleField(0x08, lookMult,  0.0f, 500.0f);
    scaleField(0x0C, lookMult,  0.0f, 500.0f);
    scaleField(0x10, lookMult,  0.0f, 500.0f);
    scaleField(0x14, lookMult,  0.0f, 500.0f);

    scaleField(0x18, brakeMult, 0.1f, 1.50f); // BRAKING-EFFORT
    scaleField(0x1C, brakeMult, 0.1f, 1.50f);
    scaleField(0x20, turnMult,  0.1f, 1.50f); // TURNING-EFFORT
    scaleField(0x24, turnMult,  0.1f, 1.50f);
    scaleField(0x40, tracMult,  0.1f, 1.50f); // LONG-TRACTION-EFFORT
    scaleField(0x44, tracMult,  0.1f, 1.50f);

    // 2) Quebrar paredes de atalhos sem hesitar/frear antes do impacto
    const float fearFrontMult = 0.15f; // FEAR-OF-COLLISION-FRONT
    const float fearSideMult  = 0.50f; // FEAR-OF-COLLISION-SIDE
    scaleField(0x50, fearFrontMult, 0.0f, 1.0f);
    scaleField(0x54, fearFrontMult, 0.0f, 1.0f);
    scaleField(0x58, fearSideMult,  0.0f, 1.0f);
    scaleField(0x5C, fearSideMult,  0.0f, 1.0f);

    if (IsLoggingActive()) {
        float look0 = 0.0f, turn = 0.0f, trac = 0.0f, fearF = 0.0f, fearS = 0.0f;
        GameMemory::SafeRead<float>(ai, 0x00, look0);
        GameMemory::SafeRead<float>(ai, 0x20, turn);
        GameMemory::SafeRead<float>(ai, 0x40, trac);
        GameMemory::SafeRead<float>(ai, 0x50, fearF);
        GameMemory::SafeRead<float>(ai, 0x58, fearS);

        char msg[220]{};
        std::snprintf(msg, sizeof(msg),
            "[AI] AIParams aprimorado @ 0x%08X | LookAhead=%.2f Turn=%.2f Trac=%.2f FearFront=%.2f FearSide=%.2f",
            static_cast<unsigned int>(ai), look0, turn, trac, fearF, fearS);
        LogTelemetryLine(msg);
    }
}

void __fastcall Hooked_ReadAIParams(void* aiParamsThis, void* /*edx*/, void* parser) {
    if (g_origReadAIParams) {
        g_origReadAIParams(aiParamsThis, parser);
    }
    g_multiplayer.NotifyTrackReloading();
    TuneAIParamsStruct(reinterpret_cast<uintptr_t>(aiParamsThis), g_config.Get());
}

void __fastcall Hooked_ReadCatchupParams(void* catchupThis, void* /*edx*/, void* parser) {
    if (g_origReadCatchup) {
        g_origReadCatchup(catchupThis, parser);
    }
    g_multiplayer.NotifyTrackReloading();
    const ModConfig& cfg = g_config.Get();
    if (!cfg.aiEnabled || !cfg.reduceRubberBanding) return;

    const uintptr_t base = reinterpret_cast<uintptr_t>(catchupThis);
    if (!GameMemory::IsValidAddress(base)) return;

    // v1.7: mantem bots na frente SEM frear (front = 0.00) e da um leve folego
    // controlado para quem ficar para tras (back = 0.35, sem aceleracao absurda).
    const float zero = 0.0f;
    const float mildBack = 0.35f;
    GameMemory::SafeWrite<float>(base, 0x10, zero);     // CatchupSizeVariation
    GameMemory::SafeWrite<float>(base, 0x14, mildBack); // CatchupSpeedBack
    GameMemory::SafeWrite<float>(base, 0x18, zero);     // CatchupSpeedFront
}

void __fastcall Hooked_AIUpdate(void* aiThis, void* /*edx*/, float dt) {
    if (g_origAIUpdate) {
        g_origAIUpdate(aiThis, dt);
    }
    const int total = GameMemory::VehicleAccessor::GetVehicleCount();
    g_ai.OnUpdateAI(reinterpret_cast<uintptr_t>(aiThis), 0, total > 0 ? total : 6, dt, g_config.Get());
}

std::string GetDirOfDll(HMODULE mod) {
    char pathBuf[MAX_PATH]{};
    DWORD len = GetModuleFileNameA(mod, pathBuf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return "";
    }
    std::string fullPath(pathBuf, len);
    const size_t slash = fullPath.find_last_of("\\/");
    if (slash == std::string::npos) {
        return "";
    }
    return fullPath.substr(0, slash + 1);
}

void OpenDebugConsole() {
    if (g_consoleAllocated) return;
    if (AllocConsole()) {
        g_consoleAllocated = true;
        FILE* fpOut = nullptr;
        FILE* fpErr = nullptr;
        freopen_s(&fpOut, "CONOUT$", "w", stdout);
        freopen_s(&fpErr, "CONOUT$", "w", stderr);
        SetConsoleTitleA("BeatThatMod v3.1 (Win32-x86) - Zero-Lag Async MP 3P + Auto-Sync Start + 781 Flames");
    }
}

void CloseDebugConsole() {
    if (!g_consoleAllocated) return;
    std::fflush(stdout);
    std::fflush(stderr);
    FreeConsole();
    g_consoleAllocated = false;
}

void InstallHooksIfReady() {
    const MH_STATUS initStatus = MH_Initialize();
    if (initStatus != MH_OK) {
        std::printf("[MinHook] ERRO ao inicializar: %s\n", MH_StatusToString(initStatus));
        return;
    }
    g_minHookInit = true;
    std::printf("[MinHook] Inicializado com sucesso.\n");

    int activeHooks = 0;

    if (GameMemory::IsValidAddress(GameMemory::Addresses::UpdatePhysics)) {
        void* target = reinterpret_cast<void*>(GameMemory::Addresses::UpdatePhysics);
        if (MH_CreateHook(target, reinterpret_cast<void*>(&Hooked_UpdatePhysics),
                          reinterpret_cast<void**>(&g_origUpdatePhysics)) == MH_OK
            && MH_EnableHook(target) == MH_OK) {
            std::printf("[Hook] UpdatePhysics (0x%08X) ATIVO com telemetria segura!\n",
                        static_cast<unsigned int>(GameMemory::Addresses::UpdatePhysics));
            ++activeHooks;
        } else {
            std::printf("[Hook] FALHA ao instalar UpdatePhysics.\n");
        }
    } else {
        std::printf("[Hook] UpdatePhysics = 0x0 -> ignorado com seguranca.\n");
    }

    if (GameMemory::IsValidAddress(GameMemory::Addresses::ReadAIParams)) {
        void* target = reinterpret_cast<void*>(GameMemory::Addresses::ReadAIParams);
        if (MH_CreateHook(target, reinterpret_cast<void*>(&Hooked_ReadAIParams),
                          reinterpret_cast<void**>(&g_origReadAIParams)) == MH_OK
            && MH_EnableHook(target) == MH_OK) {
            std::printf("[Hook] ReadAIParams (0x%08X) ATIVO (tracado ideal + quebra de paredes)!\n",
                        static_cast<unsigned int>(GameMemory::Addresses::ReadAIParams));
            ++activeHooks;
        } else {
            std::printf("[Hook] FALHA ao instalar ReadAIParams.\n");
        }
    }

    if (GameMemory::IsValidAddress(GameMemory::Addresses::ReadCatchupParams)) {
        void* target = reinterpret_cast<void*>(GameMemory::Addresses::ReadCatchupParams);
        if (MH_CreateHook(target, reinterpret_cast<void*>(&Hooked_ReadCatchupParams),
                          reinterpret_cast<void**>(&g_origReadCatchup)) == MH_OK
            && MH_EnableHook(target) == MH_OK) {
            std::printf("[Hook] ReadCatchupParams (0x%08X) ATIVO (rubber-banding desativado)!\n",
                        static_cast<unsigned int>(GameMemory::Addresses::ReadCatchupParams));
            ++activeHooks;
        } else {
            std::printf("[Hook] FALHA ao instalar ReadCatchupParams.\n");
        }
    }

    if (GameMemory::IsValidAddress(GameMemory::Addresses::AIUpdate)) {
        void* target = reinterpret_cast<void*>(GameMemory::Addresses::AIUpdate);
        if (MH_CreateHook(target, reinterpret_cast<void*>(&Hooked_AIUpdate),
                          reinterpret_cast<void**>(&g_origAIUpdate)) == MH_OK
            && MH_EnableHook(target) == MH_OK) {
            std::printf("[Hook] AIUpdate ATIVO em 0x%08X\n",
                        static_cast<unsigned int>(GameMemory::Addresses::AIUpdate));
            ++activeHooks;
        } else {
            std::printf("[Hook] FALHA ao instalar AIUpdate.\n");
        }
    } else {
        std::printf("[Hook] AIUpdate      = 0x0 -> ignorado com seguranca.\n");
    }

    if (GameMemory::IsValidAddress(GameMemory::Addresses::GetTotalFlameWheels)) {
        void* target = reinterpret_cast<void*>(GameMemory::Addresses::GetTotalFlameWheels);
        if (MH_CreateHook(target, reinterpret_cast<void*>(&Hooked_GetTotalFlameWheels),
                          reinterpret_cast<void**>(&g_origGetFlames)) == MH_OK
            && MH_EnableHook(target) == MH_OK) {
            std::printf("[Hook] GetTotalFlameWheels (0x%08X) ATIVO (781 Rodas de Fogo)!\n",
                        static_cast<unsigned int>(GameMemory::Addresses::GetTotalFlameWheels));
            ++activeHooks;
        }
    }

    if (GameMemory::IsValidAddress(GameMemory::Addresses::FlameRewardIsLocked)) {
        void* target = reinterpret_cast<void*>(GameMemory::Addresses::FlameRewardIsLocked);
        if (MH_CreateHook(target, reinterpret_cast<void*>(&Hooked_FlameRewardIsLocked),
                          reinterpret_cast<void**>(&g_origRewardIsLocked)) == MH_OK
            && MH_EnableHook(target) == MH_OK) {
            std::printf("[Hook] FlameReward::IsLocked (0x%08X) ATIVO (todos os carros/pistas liberados)!\n",
                        static_cast<unsigned int>(GameMemory::Addresses::FlameRewardIsLocked));
            ++activeHooks;
        }
    }

    if (GameMemory::IsValidAddress(GameMemory::Addresses::IsProfileItemUnlocked)) {
        void* target = reinterpret_cast<void*>(GameMemory::Addresses::IsProfileItemUnlocked);
        if (MH_CreateHook(target, reinterpret_cast<void*>(&Hooked_IsProfileItemUnlocked),
                          reinterpret_cast<void**>(&g_origIsItemUnlocked)) == MH_OK
            && MH_EnableHook(target) == MH_OK) {
            std::printf("[Hook] IsProfileItemUnlocked (0x%08X) ATIVO (recompensas de torneio liberadas)!\n",
                        static_cast<unsigned int>(GameMemory::Addresses::IsProfileItemUnlocked));
            ++activeHooks;
        }
    }

    std::printf("[Status] %d hook(s) ativo(s). Log salvo automaticamente em BeatThatMod_telemetry.log.\n", activeHooks);
}

void ShutdownHooks() {
    if (!g_minHookInit) return;
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
    g_minHookInit = false;
}

void AppendDiagReport(const std::string& text) {
    if (g_diagPath.empty() || text.empty()) return;
    FILE* f = nullptr;
    if (fopen_s(&f, g_diagPath.c_str(), "a") == 0 && f) {
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
    }
}

void DrainDiagReports(const ModConfig& cfg) {
    std::string report;
    while (g_multiplayer.Diagnostics().TakeReport(report, cfg.mpPlayerSlot)) {
        AppendDiagReport(report);
    }
}

DWORD WINAPI ModMainThread(LPVOID /*lpParam*/) {
    const std::string dllDir = GetDirOfDll(g_module);
    g_diagPath = dllDir + "BeatThatMod_diag.txt";
    g_config.SetPath(dllDir + "BeatThatMod.ini");
    g_config.Load();

    if (g_config.Get().enableTelemetryLog) {
        const std::string logPath = dllDir + "BeatThatMod_telemetry.log";
        g_telemetryFile = _fsopen(logPath.c_str(), "w", _SH_DENYNO);
        if (g_telemetryFile) {
            std::fprintf(g_telemetryFile, "=== BeatThatMod v3.0 Telemetry Log ===\n");
            std::fflush(g_telemetryFile);
        }
    }

    if (g_config.Get().enableDebugConsole) {
        OpenDebugConsole();
        std::printf("============================================================\n");
        std::printf("  BeatThatMod v3.1 (Win32-x86) - ZERO-LAG MP 3P + AUTO-START\n");
        std::printf("  781 RODAS DE FOGO | LARGADA AUTOMATICA | F10=Max | TAB=Pular\n");
        std::printf("============================================================\n");
        g_config.PrintSummary();
    }

    g_maxStatsActive.store(g_config.Get().maxStatsEnabled);
    GameMemory::ResolveAddresses();
    InstallHooksIfReady();
    ApplyUnlockMemoryState(g_config.Get());
    g_multiplayer.StartOrReconfigure(g_config.Get());

    bool prevReloadDown = false;
    while (g_running.load()) {
        const ModConfig& cfg = g_config.Get();
        ApplyUnlockMemoryState(cfg);

        const bool reloadDown = (cfg.reloadKey > 0) && ((GetAsyncKeyState(cfg.reloadKey) & 0x8000) != 0);
        if (reloadDown && !prevReloadDown) {
            g_config.Load();
            if (g_config.Get().enableDebugConsole && !g_consoleAllocated) {
                OpenDebugConsole();
            } else if (!g_config.Get().enableDebugConsole && g_consoleAllocated) {
                CloseDebugConsole();
            }
            g_maxStatsActive.store(g_config.Get().maxStatsEnabled);
            if (g_consoleAllocated) {
                std::printf("\n[Config] BeatThatMod.ini recarregado!\n");
                g_config.PrintSummary();
            }
            ApplyUnlockMemoryState(g_config.Get());
            g_multiplayer.StartOrReconfigure(g_config.Get());
        }
        prevReloadDown = reloadDown;

        const bool maxKeyDown = (cfg.maxStatsToggleKey > 0) && ((GetAsyncKeyState(cfg.maxStatsToggleKey) & 0x8000) != 0);
        if (maxKeyDown && !g_prevMaxStatsKey) {
            const bool next = !g_maxStatsActive.load();
            g_maxStatsActive.store(next);
            if (g_consoleAllocated) {
                std::printf("[MaxStats] %s!\n", next ? "ATIVADO" : "DESATIVADO");
            }
        }
        g_prevMaxStatsKey = maxKeyDown;

        g_multiplayer.PollHotkeysAndMenuHeartbeat(g_config.Get());

        if (cfg.writeDiagReport) {
            // Fecha o relatorio ~3 s depois do fim da corrida e grava em disco FORA da thread do jogo.
            g_multiplayer.Diagnostics().PollIdle(Multiplayer::NowSec());
            DrainDiagReports(cfg);
        }

        Sleep(static_cast<DWORD>(cfg.loopSleepMs));
    }

    g_multiplayer.Shutdown();
    if (g_config.Get().writeDiagReport) {
        g_multiplayer.Diagnostics().FlushFinal();
        DrainDiagReports(g_config.Get());
    }
    ShutdownHooks();
    if (g_telemetryFile) {
        std::fclose(g_telemetryFile);
        g_telemetryFile = nullptr;
    }
    CloseDebugConsole();
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ulReasonForCall, LPVOID /*lpReserved*/) {
    switch (ulReasonForCall) {
        case DLL_PROCESS_ATTACH:
            g_module = hModule;
            DisableThreadLibraryCalls(hModule);
            g_running.store(true);
            g_thread = CreateThread(nullptr, 0, ModMainThread, nullptr, 0, nullptr);
            break;

        case DLL_PROCESS_DETACH:
            g_running.store(false);
            if (g_thread) {
                WaitForSingleObject(g_thread, 1500);
                CloseHandle(g_thread);
                g_thread = nullptr;
            }
            break;

        default:
            break;
    }
    return TRUE;
}
