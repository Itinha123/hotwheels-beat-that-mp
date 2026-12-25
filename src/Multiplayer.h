#pragma once

// WinSock2 DEVE vir antes de Windows.h
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "Config.h"
#include "Diagnostics.h"
#include "GameMemory.h"

namespace Multiplayer {

// ============================================================================
//  PROTOCOLO BINARIO UDP - BeatThatNet v3 (Zero-Lag Async + Auto-Sync Start)
//  - Zero chamadas de rede/disco na thread principal do DirectX 9 / PhysX!
//  - Relogio de microssegundos (QueryPerformanceCounter) sem jitter de 15.6ms!
//  - Conducao fisica suave por velocidade (setLinearVelocity) para colisoes
//    naturais e zero reconstrucao desnecessaria de arvore AABB no PhysX!
//  - Descoberta automatica continua (Menu + Corrida) e Largada Simultanea
//    100% AUTOMATICA (espera todos os amigos online carregarem a pista)!
// ============================================================================

inline constexpr uint32_t kNetMagic   = 0x48574D50u; // 'HWMP'
inline constexpr uint8_t  kNetVersion = 4;

enum RacePhase : uint8_t {
    PHASE_MENU_LOADING    = 0, // No menu ou na tela de carregamento
    PHASE_INTRO_COUNTDOWN = 1, // Pista carregada, passando pela camera/3-2-1 nativo do HOT.exe
    PHASE_WAITING_GRID    = 2, // 3-2-1 nativo concluido ("GO!"), aguardando amigos na largada
    PHASE_COUNTDOWN_GO    = 3, // Contagem curta simultanea disparada (goRemainingMs)
    PHASE_RACING_LIVE     = 4, // Corrida liberada e em andamento!
    PHASE_LOADING_TRACK   = 5, // Carregando a pista (amigo ja escolheu e esta quase chegando)
};

enum NetPacketFlags : uint8_t {
    PKT_FLAG_IN_RACE  = 1 << 0,
    PKT_FLAG_RELAYED  = 1 << 1,
    PKT_FLAG_HAS_BOTS = 1 << 2,
};

#pragma pack(push, 1)
struct NetQuat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct NetCarKinematics {
    GameMemory::Vec3 pos{};
    NetQuat          quat{};
    GameMemory::Vec3 right{ 1.0f, 0.0f, 0.0f };
    GameMemory::Vec3 up{ 0.0f, 1.0f, 0.0f };
    GameMemory::Vec3 forward{ 0.0f, 0.0f, 1.0f };
    GameMemory::Vec3 linVel{};
    GameMemory::Vec3 angVel{};
    float            realSpeed = 0.0f;
    uint8_t          boosting  = 0;
    uint8_t          onGround  = 1;
    uint8_t          valid     = 0;
    uint8_t          reserved  = 0;
}; // 96 bytes

struct NetEndpointInfo {
    uint32_t ipv4NetOrder = 0;
    uint16_t portNetOrder = 0;
    uint8_t  slot         = 0; // 1..3
    uint8_t  active       = 0;
}; // 8 bytes

// Pacote compacto (168 bytes sem bots extras = 1/9 de um MTU VPN -> zero fragmentacao e baixissimo jitter!)
struct NetPacketV3 {
    uint32_t         magic          = kNetMagic;
    uint8_t          version        = kNetVersion;
    uint8_t          originSlot     = 1; // 1..3
    uint8_t          racePhase      = PHASE_MENU_LOADING;
    uint8_t          flags          = 0;
    uint32_t         seq            = 0;
    uint32_t         launchToken    = 0; // ID unico da largada automatica atual
    uint16_t         goRemainingMs  = 0; // ms restantes ate soltar todos juntos
    uint16_t         raceInstanceId = 0; // incrementa a cada nova corrida/restart
    GameMemory::Vec3 trackOriginP0{};    // Posicao original 1P da pista (confirma mesma pista!)
    NetEndpointInfo  knownPeers[3]{};    // 24 bytes: mesh discovery automatico entre os 3 PCs
    NetCarKinematics playerCar{};        // 96 bytes: estado fisico completo do jogador
};
#pragma pack(pop)

static_assert(sizeof(NetCarKinematics) == 96,  "NetCarKinematics deve ter 96 bytes");
static_assert(sizeof(NetEndpointInfo)  == 8,   "NetEndpointInfo deve ter 8 bytes");
static_assert(sizeof(NetPacketV3)      == 152, "NetPacketV3 deve ter 152 bytes");

// ============================================================================
//  RELOGIO MONOTONICO DE ALTA PRECISAO (MICROSSEGUNDOS)
// ============================================================================

inline double NowSec() {
    static LARGE_INTEGER s_freq = []() {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / static_cast<double>(s_freq.QuadPart);
}

// ============================================================================
//  FUNCOES PHYSX 2.4 (NpActor @ vtable 0x008D3424) E NATIVAS DO HOT.exe
// ============================================================================

using NxSetVec3Fn       = void(__thiscall*)(void* actor, const GameMemory::Vec3* v);
using NxSetQuatFn       = void(__thiscall*)(void* actor, const NetQuat* q);
using NxGetVec3Fn       = GameMemory::Vec3*(__thiscall*)(void* actor, GameMemory::Vec3* out);
using NxGetQuatFn       = NetQuat*(__thiscall*)(void* actor, NetQuat* out);
using VehicleIsPlayerFn = bool(__thiscall*)(void* vehicle, int checkAttachments);

inline constexpr uintptr_t kAddrVehicleIsPlayer = 0x00601860;

inline bool IsFiniteVec3(const GameMemory::Vec3& v, float maxAbs = 100000.0f) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z)
        && std::fabs(v.x) <= maxAbs && std::fabs(v.y) <= maxAbs && std::fabs(v.z) <= maxAbs;
}

inline bool IsFiniteQuat(const NetQuat& q) {
    if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w)) {
        return false;
    }
    const float n2 = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    return n2 > 0.01f && n2 < 10.0f;
}

inline NetQuat NormalizeQuat(const NetQuat& q) {
    const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (len < 0.0001f) return NetQuat{ 0.0f, 0.0f, 0.0f, 1.0f };
    const float inv = 1.0f / len;
    return NetQuat{ q.x * inv, q.y * inv, q.z * inv, q.w * inv };
}

inline NetQuat NlerpQuat(const NetQuat& a, const NetQuat& b, float t) {
    float bx = b.x, by = b.y, bz = b.z, bw = b.w;
    if ((a.x * bx + a.y * by + a.z * bz + a.w * bw) < 0.0f) {
        bx = -bx; by = -by; bz = -bz; bw = -bw;
    }
    const float u = 1.0f - t;
    return NormalizeQuat(NetQuat{
        a.x * u + bx * t,
        a.y * u + by * t,
        a.z * u + bz * t,
        a.w * u + bw * t
    });
}

inline GameMemory::Vec3 NormalizeVec3(const GameMemory::Vec3& v, const GameMemory::Vec3& fallback) {
    const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len < 0.0001f) return fallback;
    const float inv = 1.0f / len;
    return { v.x * inv, v.y * inv, v.z * inv };
}

inline float DotVec3(const GameMemory::Vec3& a, const GameMemory::Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline float DistSqVec3(const GameMemory::Vec3& a, const GameMemory::Vec3& b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

inline GameMemory::Vec3 CrossVec3(const GameMemory::Vec3& a, const GameMemory::Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline GameMemory::Vec3 LerpVec3(const GameMemory::Vec3& a, const GameMemory::Vec3& b, float t) {
    const float u = 1.0f - t;
    return { a.x * u + b.x * t, a.y * u + b.y * t, a.z * u + b.z * t };
}

inline GameMemory::Vec3 ClampVec3Magnitude(const GameMemory::Vec3& v, float maxMag) {
    const float m2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (m2 <= maxMag * maxMag) return v;
    const float s = maxMag / std::sqrt(m2);
    return { v.x * s, v.y * s, v.z * s };
}

inline bool IsValidNpActor(uintptr_t ptr) {
    if (!GameMemory::IsValidAddress(ptr)) return false;
    uintptr_t vtbl = 0;
    if (!GameMemory::SafeReadAbsolute<uintptr_t>(ptr, vtbl)) return false;
    return vtbl == GameMemory::Addresses::NpActorVTable;
}

inline bool SafeCallIsHumanPlayer(uintptr_t veh) {
    if (!GameMemory::IsValidAddress(veh)) return false;
    auto fn = reinterpret_cast<VehicleIsPlayerFn>(kAddrVehicleIsPlayer);
    __try {
        return fn(reinterpret_cast<void*>(veh), 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline bool CaptureCarKinematics(uintptr_t veh, NetCarKinematics& out) {
    if (!GameMemory::IsValidAddress(veh)) return false;
    if (!GameMemory::SafeRead<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::Position, out.pos)) return false;

    GameMemory::SafeRead<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::RightVec, out.right);
    GameMemory::SafeRead<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::UpVec, out.up);
    GameMemory::SafeRead<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::ForwardVec, out.forward);
    GameMemory::SafeRead<float>(veh, GameMemory::VehicleOffsets::RealSpeed, out.realSpeed);
    GameMemory::SafeRead<uint8_t>(veh, GameMemory::VehicleOffsets::SuperchargeActive, out.boosting);

    uintptr_t phys = 0;
    uint32_t physGround = 0;
    if (GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::PhysicsController, phys)
        && GameMemory::IsValidAddress(phys)
        && GameMemory::SafeRead<uint32_t>(phys, GameMemory::VehicleOffsets::PhysGroundFlag, physGround)) {
        out.onGround = (physGround == 0) ? 1 : 0;
    } else {
        out.onGround = 1;
    }

    uintptr_t actor = 0;
    if (GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::NxActorPtr, actor) && IsValidNpActor(actor)) {
        uintptr_t* vtbl = *reinterpret_cast<uintptr_t**>(actor);
        auto getPosFn    = reinterpret_cast<NxGetVec3Fn>(vtbl[0x028 / 4]);
        auto getQuatFn   = reinterpret_cast<NxGetQuatFn>(vtbl[0x030 / 4]);
        auto getLinVelFn = reinterpret_cast<NxGetVec3Fn>(vtbl[0x0E0 / 4]);
        auto getAngVelFn = reinterpret_cast<NxGetVec3Fn>(vtbl[0x0E4 / 4]);
        __try {
            GameMemory::Vec3 p{}, lv{}, av{};
            NetQuat q{};
            getPosFn(reinterpret_cast<void*>(actor), &p);
            getQuatFn(reinterpret_cast<void*>(actor), &q);
            getLinVelFn(reinterpret_cast<void*>(actor), &lv);
            getAngVelFn(reinterpret_cast<void*>(actor), &av);
            if (IsFiniteVec3(p)) out.pos = p;
            if (IsFiniteQuat(q)) out.quat = NormalizeQuat(q);
            if (IsFiniteVec3(lv, 1000.0f)) out.linVel = lv;
            if (IsFiniteVec3(av, 200.0f)) out.angVel = av;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    if (!IsFiniteVec3(out.pos)) return false;
    out.valid = 1;
    return true;
}

// Conducao fisica de duplo modo:
//   - hardSnap=true (largada, teleporte ou erro > 4.5m): reposiciona via setGlobalPosition.
//   - hardSnap=false (corrida normal): guia o NxActor por velocidade continua (setLinearVelocity),
//     eliminando 100% o custo de refit da arvore AABB do PhysX e deixando colisoes naturais!
inline void DriveVehicleKinematics(uintptr_t veh, const NetCarKinematics& st, bool hardSnap) {
    if (!GameMemory::IsValidAddress(veh) || !IsFiniteVec3(st.pos)) return;

    uintptr_t actor = 0;
    if (GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::NxActorPtr, actor) && IsValidNpActor(actor)) {
        uintptr_t* vtbl = *reinterpret_cast<uintptr_t**>(actor);
        auto getPosFn    = reinterpret_cast<NxGetVec3Fn>(vtbl[0x028 / 4]);
        auto setPosFn    = reinterpret_cast<NxSetVec3Fn>(vtbl[0x018 / 4]);
        auto setQuatFn   = reinterpret_cast<NxSetQuatFn>(vtbl[0x020 / 4]);
        auto setLinVelFn = reinterpret_cast<NxSetVec3Fn>(vtbl[0x0D8 / 4]);
        auto setAngVelFn = reinterpret_cast<NxSetVec3Fn>(vtbl[0x0DC / 4]);

        const NetQuat q = IsFiniteQuat(st.quat) ? NormalizeQuat(st.quat) : NetQuat{};
        const GameMemory::Vec3 av = IsFiniteVec3(st.angVel, 50.0f) ? st.angVel : GameMemory::Vec3{};
        const GameMemory::Vec3 baseLv = IsFiniteVec3(st.linVel, 400.0f) ? st.linVel : GameMemory::Vec3{};

        __try {
            GameMemory::Vec3 curActorPos = st.pos;
            getPosFn(reinterpret_cast<void*>(actor), &curActorPos);
            const float errSq = IsFiniteVec3(curActorPos) ? DistSqVec3(st.pos, curActorPos) : 999.0f;

            if (hardSnap || errSq > (4.5f * 4.5f)) {
                setPosFn(reinterpret_cast<void*>(actor), &st.pos);
                setQuatFn(reinterpret_cast<void*>(actor), &q);
                setLinVelFn(reinterpret_cast<void*>(actor), &baseLv);
                setAngVelFn(reinterpret_cast<void*>(actor), &av);
            } else {
                // Corrige posicao via velocidade proporcional suave (Kp = 11.0/s) sem quebrar contatos PhysX!
                const GameMemory::Vec3 servoVel = ClampVec3Magnitude({
                    baseLv.x + (st.pos.x - curActorPos.x) * 11.0f,
                    baseLv.y + (st.pos.y - curActorPos.y) * 11.0f,
                    baseLv.z + (st.pos.z - curActorPos.z) * 11.0f
                }, 320.0f);
                setQuatFn(reinterpret_cast<void*>(actor), &q);
                setLinVelFn(reinterpret_cast<void*>(actor), &servoVel);
                setAngVelFn(reinterpret_cast<void*>(actor), &av);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::RightVec, st.right);
    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::UpVec, st.up);
    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::ForwardVec, st.forward);
    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::Position, st.pos);
    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::Velocity, st.linVel);
    GameMemory::SafeWrite<float>(veh, GameMemory::VehicleOffsets::RealSpeed, st.realSpeed);
    GameMemory::SafeWrite<float>(veh, GameMemory::VehicleOffsets::SpeedScalar, (st.realSpeed > 2.5f) ? 1.0f : 0.0f);
    GameMemory::SafeWrite<uint8_t>(veh, GameMemory::VehicleOffsets::SuperchargeActive, st.boosting);
}

// Mantem o carro 100% fixo no slot de largada enquanto mede a aceleracao real (m/s^2) do "GO!" nativo do HOT.exe
inline bool HoldAndProbeNativeGo(uintptr_t veh, const NetCarKinematics& holdPose, float dt, double elapsedSinceEnter, int& goStreak, float& maxFwd) {
    if (!GameMemory::IsValidAddress(veh) || !IsFiniteVec3(holdPose.pos)) return false;

    bool detectedGo = false;
    const float safeDt = std::max(0.004f, std::min((dt > 0.0f ? dt : 0.016667f), 0.050f));
    const GameMemory::Vec3 fwd = NormalizeVec3(holdPose.forward, { 0.0f, 0.0f, 1.0f });

    uintptr_t actor = 0;
    if (GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::NxActorPtr, actor) && IsValidNpActor(actor)) {
        uintptr_t* vtbl = *reinterpret_cast<uintptr_t**>(actor);
        auto getLinVelFn = reinterpret_cast<NxGetVec3Fn>(vtbl[0x0E0 / 4]);
        auto setPosFn    = reinterpret_cast<NxSetVec3Fn>(vtbl[0x018 / 4]);
        auto setQuatFn   = reinterpret_cast<NxSetQuatFn>(vtbl[0x020 / 4]);
        auto setLinVelFn = reinterpret_cast<NxSetVec3Fn>(vtbl[0x0D8 / 4]);
        auto setAngVelFn = reinterpret_cast<NxSetVec3Fn>(vtbl[0x0DC / 4]);

        const NetQuat q = IsFiniteQuat(holdPose.quat) ? NormalizeQuat(holdPose.quat) : NetQuat{};
        const GameMemory::Vec3 zeroVec{};

        __try {
            GameMemory::Vec3 lv{};
            getLinVelFn(reinterpret_cast<void*>(actor), &lv);
            if (IsFiniteVec3(lv, 500.0f)) {
                // Velocidade zerada a cada quadro: mede aceleracao real (m/s^2) independente de 30/60/144 FPS!
                // Ignora os primeiros 2.2s de acomodacao da suspensao no spawn (o 3-2-1 nativo dura >= 3.0s).
                const float fwdSpd   = DotVec3(lv, fwd);
                const float fwdAccel = fwdSpd / safeDt;
                if (fwdSpd > maxFwd) maxFwd = fwdSpd;
                if (elapsedSinceEnter >= 2.20 && fwdAccel > 7.5f && fwdSpd > 0.05f) {
                    ++goStreak;
                } else {
                    goStreak = 0;
                }
                detectedGo = (goStreak >= 5);
                const GameMemory::Vec3 dampedLv = zeroVec;
                setPosFn(reinterpret_cast<void*>(actor), &holdPose.pos);
                setQuatFn(reinterpret_cast<void*>(actor), &q);
                setLinVelFn(reinterpret_cast<void*>(actor), &dampedLv);
                setAngVelFn(reinterpret_cast<void*>(actor), &zeroVec);
            } else {
                setPosFn(reinterpret_cast<void*>(actor), &holdPose.pos);
                setQuatFn(reinterpret_cast<void*>(actor), &q);
                setLinVelFn(reinterpret_cast<void*>(actor), &zeroVec);
                setAngVelFn(reinterpret_cast<void*>(actor), &zeroVec);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::RightVec, holdPose.right);
    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::UpVec, holdPose.up);
    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::ForwardVec, holdPose.forward);
    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::Position, holdPose.pos);
    GameMemory::SafeWrite<GameMemory::Vec3>(veh, GameMemory::VehicleOffsets::Velocity, GameMemory::Vec3{});
    GameMemory::SafeWrite<float>(veh, GameMemory::VehicleOffsets::RealSpeed, 0.0f);
    GameMemory::SafeWrite<uint8_t>(veh, GameMemory::VehicleOffsets::SuperchargeActive, 0);
    return detectedGo;
}

// ============================================================================
//  GERENCIADOR MULTIPLAYER v3.0 (ASYNC SEND/RECV + AUTO-LOBBY SIMULTANEO)
// ============================================================================

enum AudioAlertType : int {
    ALERT_NONE           = 0,
    ALERT_PEER_CONNECTED = 1,
    ALERT_WAITING_GRID   = 2,
    ALERT_AUTO_GO        = 3,
};

class MultiplayerManager {
public:
    MultiplayerManager() {
        InitializeCriticalSectionAndSpinCount(&m_lock, 2000);
    }

    ~MultiplayerManager() {
        Shutdown();
        DeleteCriticalSection(&m_lock);
    }

    void StartOrReconfigure(const ModConfig& cfg) {
        const int clampedSlot = std::max(1, std::min(cfg.mpPlayerSlot, 3));
        const uint16_t localPort = static_cast<uint16_t>(
            (cfg.mpLocalPort > 0) ? cfg.mpLocalPort : cfg.mpPort);

        if (!cfg.mpEnabled) {
            Shutdown();
            return;
        }

        const bool needRebind = (!m_running.load()) || (localPort != m_boundPort);
        if (needRebind) {
            Shutdown();
            WSADATA wsa{};
            if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
                return;
            }
            m_wsaInit = true;

            SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (s == INVALID_SOCKET) {
                return;
            }

            u_long nonBlocking = 1;
            ioctlsocket(s, FIONBIO, &nonBlocking);

            BOOL broadcastOpt = TRUE;
            setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&broadcastOpt), sizeof(broadcastOpt));

            int rcvBuf = 262144;
            int sndBuf = 262144;
            setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&rcvBuf), sizeof(rcvBuf));
            setsockopt(s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&sndBuf), sizeof(sndBuf));

            // Prioridade DSCP Low-Delay para pacotes de tempo real
            int tos = 0x28;
            setsockopt(s, IPPROTO_IP, IP_TOS, reinterpret_cast<const char*>(&tos), sizeof(tos));

            DWORD bytesReturned = 0;
            BOOL newBehavior = FALSE;
            constexpr DWORD kSioUdpConnReset = _WSAIOW(IOC_VENDOR, 12);
            WSAIoctl(s, kSioUdpConnReset, &newBehavior, sizeof(newBehavior), nullptr, 0, &bytesReturned, nullptr, nullptr);

            sockaddr_in bindAddr{};
            bindAddr.sin_family      = AF_INET;
            bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
            bindAddr.sin_port        = htons(localPort);

            if (bind(s, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR) {
                bindAddr.sin_port = htons(static_cast<uint16_t>(localPort + clampedSlot));
                if (bind(s, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR) {
                    closesocket(s);
                    return;
                }
                m_boundPort = static_cast<uint16_t>(localPort + clampedSlot);
            } else {
                m_boundPort = localPort;
            }

            m_sock = s;
            m_running.store(true);
            m_netThread   = CreateThread(nullptr, 0, &MultiplayerManager::NetThreadEntry, this, 0, nullptr);
            m_audioThread = CreateThread(nullptr, 0, &MultiplayerManager::AudioThreadEntry, this, 0, nullptr);
            if (m_netThread) {
                SetThreadPriority(m_netThread, THREAD_PRIORITY_ABOVE_NORMAL);
            }
        }

        ApplyPeerConfig(cfg, clampedSlot);
    }

    void Shutdown() {
        m_running.store(false);
        if (m_netThread) {
            WaitForSingleObject(m_netThread, 1000);
            CloseHandle(m_netThread);
            m_netThread = nullptr;
        }
        if (m_audioThread) {
            WaitForSingleObject(m_audioThread, 1000);
            CloseHandle(m_audioThread);
            m_audioThread = nullptr;
        }
        if (m_sock != INVALID_SOCKET) {
            closesocket(m_sock);
            m_sock = INVALID_SOCKET;
        }
        if (m_wsaInit) {
            WSACleanup();
            m_wsaInit = false;
        }
        m_boundPort = 0;
    }

    void NotifyTrackReloading() {
        m_pendingTrackReload.store(true);
        m_loadingSinceSec.store(NowSec());
    }

    Diag::Collector& Diagnostics() { return m_diag; }

    // Chamado em ModMainThread (~16ms): apenas verifica tecla opcional de destravamento imediato (Tab / F5)
    void PollHotkeysAndMenuHeartbeat(const ModConfig& cfg) {
        if (!cfg.mpEnabled || !m_running.load()) return;

        const bool altDown = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        const bool tabDown = !altDown && ((GetAsyncKeyState(VK_TAB) & 0x8000) != 0);
        const bool f5Down  = !altDown && (cfg.mpSyncStartKey > 0) && ((GetAsyncKeyState(cfg.mpSyncStartKey) & 0x8000) != 0);
        const bool skipDown = tabDown || f5Down;

        if (skipDown && !m_prevSkipKey) {
            // Se estiver aguardando um amigo AFK no grid, Tab (ou F5) libera a largada na hora!
            ForceImmediateLaunchFromWait();
        }
        m_prevSkipKey = skipDown;
    }

    // Chamado na main thread dentro de Hooked_UpdatePhysics.
    // ZERO syscalls de rede, ZERO escrita em disco/console! Puramente em RAM (< 3 microssegundos).
    bool OnVehiclePhysicsTick(uintptr_t veh, float dt, const ModConfig& cfg, bool& outIsLocalPlayer) {
        outIsLocalPlayer = false;
        if (!GameMemory::IsValidAddress(veh)) return false;

        const double now = NowSec();
        const bool nativeIsPlayer = SafeCallIsHumanPlayer(veh);

        if (!cfg.mpEnabled || !m_running.load()) {
            UpdateRosterVehicle(veh, nativeIsPlayer, now, cfg, false);
            outIsLocalPlayer = (veh == m_roster.localPlayerVeh);
            return false;
        }

        UpdateRosterVehicle(veh, nativeIsPlayer, now, cfg, true);
        outIsLocalPlayer = (veh == m_roster.localPlayerVeh);

        if (outIsLocalPlayer) {
            HandleLocalPlayerOnMainThread(veh, dt, now, cfg);
            return false;
        }

        int aiIndex = -1;
        for (int i = 0; i < m_roster.aiCount; ++i) {
            if (m_roster.aiVehicles[i] == veh) {
                aiIndex = i;
                break;
            }
        }
        if (aiIndex < 0) return false;

        const int localSlot = std::max(1, std::min(cfg.mpPlayerSlot, 3));
        int remoteHumanSlot = 0;
        if (aiIndex == 0) {
            remoteHumanSlot = (localSlot == 2) ? 1 : 2;
        } else if (aiIndex == 1) {
            remoteHumanSlot = (localSlot == 3) ? 1 : 3;
        }

        // Enquanto a barreira automatica segura a largada esperando todos terminarem o 3-2-1-GO:
        const bool holdingGrid = EvaluateAutoStartBarrier(now, cfg);
        if (holdingGrid) {
            // Se o amigo deste slot JA carregou a pista, ja mostra o carro dele alinhado ao nosso lado no grid!
            if (remoteHumanSlot >= 1 && remoteHumanSlot <= 3) {
                if (ApplyRemoteHumanToAvatar(veh, remoteHumanSlot, dt, now, cfg, true)) {
                    return true;
                }
            }
            if (m_roster.aiSpawnCaptured[aiIndex]) {
                NetCarKinematics holdPose = m_roster.aiSpawnPose[aiIndex];
                holdPose.linVel    = {};
                holdPose.angVel    = {};
                holdPose.realSpeed = 0.0f;
                holdPose.boosting  = 0;
                // Usa os bots puros (aiIndex >= 2, ou ultimo bot) para detectar o instante exato do "GO!" nativo!
                // Apenas UM bot (o ultimo do grid) serve de sonda, para a contagem de quadros consecutivos ser confiavel.
                const bool isProbeBot = (!m_roster.nativeGoReached)
                    && (m_roster.aiCount >= 3) && (aiIndex == (m_roster.aiCount - 1));
                if (isProbeBot) {
                    float thr = 0.0f;
                    GameMemory::SafeRead<float>(veh, GameMemory::VehicleOffsets::SpeedScalar, thr);
                    if (thr > m_roster.maxBotThrottle) m_roster.maxBotThrottle = thr;
                    if (HoldAndProbeNativeGo(veh, holdPose, dt, now - m_roster.raceEnterSec, m_roster.goStreakBot, m_roster.maxHoldFwdBot)) {
                        MarkNativeGo(now, "sonda-bot");
                    }
                } else {
                    DriveVehicleKinematics(veh, holdPose, true);
                }
            }
            return true;
        }

        if (remoteHumanSlot >= 1 && remoteHumanSlot <= 3) {
            return ApplyRemoteHumanToAvatar(veh, remoteHumanSlot, dt, now, cfg, false);
        }

        return false;
    }

private:
    struct RemotePeerRuntime {
        sockaddr_in      endpoint{};
        bool             hasEndpoint        = false;
        double           lastRecvSec        = 0.0;
        double           lastDirectRecvSec  = 0.0;
        double           lastInRaceSec      = 0.0;
        uint32_t         lastSeq            = 0;
        uint8_t          racePhase          = PHASE_MENU_LOADING;
        uint16_t         raceInstanceId     = 0;
        uint32_t         launchToken        = 0;
        uint16_t         goRemainingMs      = 0;
        GameMemory::Vec3 trackOriginP0{};
        NetCarKinematics netCar{};

        // Estado continuo integrado na main thread (sem degraus!)
        bool             smoothInit         = false;
        uintptr_t        boundVeh           = 0;
        GameMemory::Vec3 smoothPos{};
        GameMemory::Vec3 smoothVel{};
        NetQuat          smoothQuat{};
        GameMemory::Vec3 smoothRight{ 1.0f, 0.0f, 0.0f };
        GameMemory::Vec3 smoothUp{ 0.0f, 1.0f, 0.0f };
        GameMemory::Vec3 smoothFwd{ 0.0f, 0.0f, 1.0f };
    };

    struct OutgoingStateBuffer {
        double           lastRaceFrameSec = 0.0;
        uint8_t          racePhase        = PHASE_MENU_LOADING;
        uint16_t         raceInstanceId   = 0;
        uint32_t         launchToken      = 0;
        uint16_t         goRemainingMs    = 0;
        GameMemory::Vec3 trackOriginP0{};
        NetCarKinematics localCar{};
    };

    struct RaceRoster {
        uintptr_t        localPlayerVeh   = 0;
        GameMemory::Vec3 origTrackP0{};    // Posicao P0 original da pista (antes da troca de grid!)
        NetCarKinematics localSpawnPose{};
        bool             localSpawnValid  = false;
        double           raceEnterSec     = 0.0;
        double           nativeGoSec      = 0.0;
        double           allReadySinceSec = 0.0;
        double           goReleaseAtSec   = 0.0;
        uint32_t         activeLaunchTok  = 0;
        uint16_t         instanceId       = 0;
        bool             nativeGoReached  = false;
        int              goStreakBot      = 0;
        int              goStreakLocal    = 0;
        float            maxHoldFwdBot    = 0.0f;
        float            maxHoldFwdLocal  = 0.0f;
        float            maxBotThrottle   = 0.0f;
        bool             barrierReleased  = false;
        bool             waitTonePlayed   = false;
        double           lastAnyTickSec   = 0.0;
        double           lastPlayerTickSec= 0.0;
        uint32_t         playerTickCount  = 0;
        bool             gridLocked       = false;
        bool             gridSwapped      = false;
        int              aiCount          = 0;
        uintptr_t        aiVehicles[8]{};
        NetCarKinematics aiSpawnPose[8]{};
        bool             aiSpawnCaptured[8]{};
    };

    void ResetRoster(double now) {
        const uint16_t nextInst = static_cast<uint16_t>(m_raceCounter.fetch_add(1) + 1);
        m_roster = RaceRoster{};
        m_roster.lastAnyTickSec = now;
        m_roster.raceEnterSec   = now;
        m_roster.instanceId     = nextInst;
        m_forceSkipBarrier.store(false);
        m_diag.BeginRace(now, nextInst);

        EnterCriticalSection(&m_lock);
        for (int i = 0; i < 3; ++i) {
            m_peers[i].smoothInit = false;
            m_peers[i].boundVeh   = 0;
        }
        m_outgoing.racePhase      = PHASE_INTRO_COUNTDOWN;
        m_outgoing.raceInstanceId = nextInst;
        m_outgoing.goRemainingMs  = 0;
        LeaveCriticalSection(&m_lock);
    }

    void UpdateRosterVehicle(uintptr_t veh, bool nativeIsPlayer, double now, const ModConfig& cfg, bool mpActive) {
        if (m_pendingTrackReload.exchange(false)) {
            if (m_roster.raceEnterSec == 0.0 || (now - m_roster.raceEnterSec) > 0.50) {
                ResetRoster(now);
            }
        } else if (m_roster.lastAnyTickSec > 0.0 && (now - m_roster.lastAnyTickSec) > 0.60) {
            ResetRoster(now);
        } else if (m_roster.localPlayerVeh != 0 && nativeIsPlayer && veh != m_roster.localPlayerVeh) {
            ResetRoster(now);
        } else if (m_roster.localPlayerVeh != 0 && m_roster.lastPlayerTickSec > 0.0 && (now - m_roster.lastPlayerTickSec) > 0.45) {
            ResetRoster(now);
        }
        if (m_roster.raceEnterSec == 0.0) {
            ResetRoster(now);
        }
        m_roster.lastAnyTickSec = now;

        if (nativeIsPlayer || m_roster.localPlayerVeh == 0) {
            if (nativeIsPlayer && m_roster.localPlayerVeh != veh) {
                for (int i = 0; i < m_roster.aiCount; ++i) {
                    if (m_roster.aiVehicles[i] == veh) {
                        m_roster.aiVehicles[i] = m_roster.localPlayerVeh;
                        break;
                    }
                }
                m_roster.localPlayerVeh = veh;
                m_roster.localSpawnValid = CaptureCarKinematics(veh, m_roster.localSpawnPose);
                if (m_roster.localSpawnValid) m_roster.origTrackP0 = m_roster.localSpawnPose.pos;
            } else if (m_roster.localPlayerVeh == 0) {
                m_roster.localPlayerVeh = veh;
                m_roster.localSpawnValid = CaptureCarKinematics(veh, m_roster.localSpawnPose);
                if (m_roster.localSpawnValid) m_roster.origTrackP0 = m_roster.localSpawnPose.pos;
            }
        }

        if (veh == m_roster.localPlayerVeh) {
            m_roster.lastPlayerTickSec = now;
            ++m_roster.playerTickCount;
            if (!m_roster.localSpawnValid) {
                m_roster.localSpawnValid = CaptureCarKinematics(veh, m_roster.localSpawnPose);
                if (m_roster.localSpawnValid) m_roster.origTrackP0 = m_roster.localSpawnPose.pos;
            }
            if (!m_roster.gridLocked && m_roster.playerTickCount >= 3 && m_roster.aiCount >= 2 && m_roster.localSpawnValid) {
                LockAndSwapStartingGrid(cfg, mpActive);
            }
            return;
        }

        for (int i = 0; i < m_roster.aiCount; ++i) {
            if (m_roster.aiVehicles[i] == veh) {
                if (!m_roster.aiSpawnCaptured[i]) {
                    m_roster.aiSpawnCaptured[i] = CaptureCarKinematics(veh, m_roster.aiSpawnPose[i]);
                }
                return;
            }
        }

        if (!m_roster.gridLocked && m_roster.aiCount < 8) {
            const int idx = m_roster.aiCount++;
            m_roster.aiVehicles[idx] = veh;
            m_roster.aiSpawnCaptured[idx] = CaptureCarKinematics(veh, m_roster.aiSpawnPose[idx]);
        }
    }

    void LockAndSwapStartingGrid(const ModConfig& cfg, bool mpActive) {
        m_roster.gridLocked = true;

        const GameMemory::Vec3 p0  = m_roster.origTrackP0;
        const GameMemory::Vec3 fwd = NormalizeVec3(m_roster.localSpawnPose.forward, { 0.0f, 0.0f, 1.0f });
        const GameMemory::Vec3 rgt = NormalizeVec3(m_roster.localSpawnPose.right,   { 1.0f, 0.0f, 0.0f });

        struct SortEntry {
            uintptr_t        veh{};
            NetCarKinematics pose{};
            bool             valid     = false;
            float            rowBucket = 0.0f;
            float            latDist   = 0.0f;
        };

        std::vector<SortEntry> entries;
        entries.reserve(static_cast<size_t>(m_roster.aiCount));
        for (int i = 0; i < m_roster.aiCount; ++i) {
            if (!m_roster.aiSpawnCaptured[i]) {
                m_roster.aiSpawnCaptured[i] = CaptureCarKinematics(m_roster.aiVehicles[i], m_roster.aiSpawnPose[i]);
            }
            const GameMemory::Vec3 d{
                m_roster.aiSpawnPose[i].pos.x - p0.x,
                m_roster.aiSpawnPose[i].pos.y - p0.y,
                m_roster.aiSpawnPose[i].pos.z - p0.z
            };
            const float fDist  = std::fabs(DotVec3(d, fwd));
            const float bucket = std::floor(fDist / 1.5f + 0.5f);
            const float lDist  = DotVec3(d, rgt);
            entries.push_back(SortEntry{ m_roster.aiVehicles[i], m_roster.aiSpawnPose[i], m_roster.aiSpawnCaptured[i], bucket, lDist });
        }

        std::sort(entries.begin(), entries.end(), [](const SortEntry& a, const SortEntry& b) {
            if (std::fabs(a.rowBucket - b.rowBucket) > 0.1f) return a.rowBucket < b.rowBucket;
            return a.latDist < b.latDist;
        });

        for (size_t i = 0; i < entries.size(); ++i) {
            m_roster.aiVehicles[i]      = entries[i].veh;
            m_roster.aiSpawnPose[i]     = entries[i].pose;
            m_roster.aiSpawnCaptured[i] = entries[i].valid;
        }

        if (!mpActive || !cfg.mpAutoGridSwap || m_roster.gridSwapped) return;

        const int localSlot = std::max(1, std::min(cfg.mpPlayerSlot, 3));
        if (localSlot == 2 && m_roster.aiCount >= 1 && m_roster.aiSpawnCaptured[0]) {
            const NetCarKinematics p0Pose = m_roster.localSpawnPose;
            const NetCarKinematics g1Pose = m_roster.aiSpawnPose[0];
            DriveVehicleKinematics(m_roster.localPlayerVeh, g1Pose, true);
            DriveVehicleKinematics(m_roster.aiVehicles[0], p0Pose, true);
            m_roster.localSpawnPose = g1Pose;
            m_roster.aiSpawnPose[0] = p0Pose;
            m_roster.gridSwapped    = true;
        } else if (localSlot == 3 && m_roster.aiCount >= 2 && m_roster.aiSpawnCaptured[1]) {
            const NetCarKinematics p0Pose = m_roster.localSpawnPose;
            const NetCarKinematics g2Pose = m_roster.aiSpawnPose[1];
            DriveVehicleKinematics(m_roster.localPlayerVeh, g2Pose, true);
            DriveVehicleKinematics(m_roster.aiVehicles[1], p0Pose, true);
            m_roster.localSpawnPose = g2Pose;
            m_roster.aiSpawnPose[1] = p0Pose;
            m_roster.gridSwapped    = true;
        } else {
            m_roster.gridSwapped = true;
        }
    }

    void ForceImmediateLaunchFromWait() {
        m_forceSkipBarrier.store(true);
    }

    void MarkNativeGo(double now, const char* via) {
        if (m_roster.nativeGoReached) return;
        m_roster.nativeGoReached = true;
        m_roster.nativeGoSec     = now;
        m_diag.SetGoDetected(now - m_roster.raceEnterSec, via);
        m_diag.AddEvent(now, "GO nativo detectado (%s)", via);
    }

    void ReleaseBarrier(double now, const char* reason) {
        if (m_roster.barrierReleased) return;
        m_roster.barrierReleased = true;
        const double waited = (m_roster.nativeGoSec > 0.0) ? (now - m_roster.nativeGoSec) : 0.0;
        m_diag.SetProbe(m_roster.maxHoldFwdBot, m_roster.maxBotThrottle);
        m_diag.SetRelease(waited, reason);
        m_diag.AddEvent(now, "LIBERADO: %s (esperou %.1fs apos o GO)", reason, waited);
    }

    // Barreira 100% Automatica de Largada Simultanea:
    //   - Se nenhum amigo estiver online na sala -> retorna false (corrida solo imediata!).
    //   - Se 1 ou 2 amigos estiverem online na sala -> quem carregar a pista primeiro fica
    //     alinhado no grid automaticamente ate TODOS os amigos online carregarem a pista,
    //     e entao todos largam juntos no mesmo instante (sem precisar apertar F4 ou F5)!
    bool EvaluateAutoStartBarrier(double now, const ModConfig& cfg) {
        if (!cfg.mpAutoSyncStart || m_roster.barrierReleased || !m_roster.localSpawnValid) {
            m_roster.barrierReleased = true;
            return false;
        }

        if (m_forceSkipBarrier.load()) {
            if (m_roster.goReleaseAtSec == 0.0) {
                MarkNativeGo(now, "tecla-Tab");
                m_roster.activeLaunchTok = ++m_launchTokenGen;
                m_roster.goReleaseAtSec  = now + 0.55;
                QueueAudioAlert(ALERT_AUTO_GO);
            }
        }

        const double elapsedSinceEnter = now - m_roster.raceEnterSec;
        if (!m_roster.nativeGoReached && elapsedSinceEnter >= 13.5) {
            MarkNativeGo(now, "tempo-limite-13.5s");
        }

        const double maxWaitAfterGo = std::max(5.0, std::min(static_cast<double>(cfg.mpAutoStartMaxWaitSec), 45.0));

        // Se ja estamos na contagem final curta (~0.55s, PHASE_COUNTDOWN_GO):
        if (m_roster.goReleaseAtSec > 0.0) {
            if (now >= m_roster.goReleaseAtSec) {
                ReleaseBarrier(now, "largada simultanea");
                return false;
            }
            return true;
        }

        int  onlineFriends          = 0;
        int  menuFriends            = 0;
        int  relevantFriends        = 0; // amigos que JA estao no caminho da mesma corrida
        int  readyFriends           = 0; // ... e que ja terminaram o 3-2-1-GO e esperam no grid
        int  loadingFriends         = 0;
        int  introFriends           = 0;
        bool anyFriendAlreadyRacing = false;
        uint32_t remoteGoToken      = 0;
        uint16_t remoteGoRemMs      = 0;

        const int localSlot = std::max(1, std::min(cfg.mpPlayerSlot, 3));

        EnterCriticalSection(&m_lock);
        for (int i = 0; i < 3; ++i) {
            if ((i + 1) == localSlot) continue;
            const RemotePeerRuntime& p = m_peers[i];
            if (p.lastRecvSec <= 0.0 || (now - p.lastRecvSec) > 3.5) {
                continue; // Nao esta online agora
            }
            ++onlineFriends;

            const bool fresh     = (now - p.lastInRaceSec) < 1.5;
            const bool sameTrack = fresh && IsFiniteVec3(p.trackOriginP0)
                && (DistSqVec3(p.trackOriginP0, m_roster.origTrackP0) < (35.0f * 35.0f));

            switch (p.racePhase) {
                case PHASE_LOADING_TRACK:
                    ++relevantFriends;
                    ++loadingFriends;
                    break;
                case PHASE_INTRO_COUNTDOWN:
                    if (sameTrack) { ++relevantFriends; ++introFriends; }
                    break;
                case PHASE_WAITING_GRID:
                    if (sameTrack) { ++relevantFriends; ++readyFriends; }
                    break;
                case PHASE_COUNTDOWN_GO:
                    if (sameTrack && p.goRemainingMs > 0) {
                        remoteGoToken = p.launchToken;
                        remoteGoRemMs = p.goRemainingMs;
                        ++relevantFriends;
                        ++readyFriends;
                    }
                    break;
                case PHASE_RACING_LIVE:
                    if (sameTrack) anyFriendAlreadyRacing = true;
                    break;
                default:
                    ++menuFriends; // parado no menu: NAO segura a largada dos outros
                    break;
            }
        }
        LeaveCriticalSection(&m_lock);

        // Solo (ninguem online na sala): libera direto, sem segurar nem tocar bipe!
        if (onlineFriends == 0) {
            ReleaseBarrier(now, "sem amigos online (solo)");
            return false;
        }

        // Entrando atrasado numa corrida que ja largou: libera assim que terminar o proprio 3-2-1-GO!
        if (anyFriendAlreadyRacing && m_roster.nativeGoReached) {
            ReleaseBarrier(now, "corrida dos amigos ja em andamento");
            return false;
        }

        // Enquanto o NOSSO proprio 3-2-1-GO nativo nao terminou, mantemos os carros no grid
        // e avisamos os amigos via PHASE_INTRO_COUNTDOWN que ja estamos na pista!
        if (!m_roster.nativeGoReached) {
            return true;
        }

        // Outro PC ja disparou a contagem simultanea: sincroniza no mesmo milissegundo!
        if (remoteGoToken != 0 && remoteGoRemMs > 0) {
            m_roster.activeLaunchTok = remoteGoToken;
            m_roster.goReleaseAtSec  = now + (static_cast<double>(remoteGoRemMs) * 0.001);
            m_diag.AddEvent(now, "contagem simultanea recebida de um amigo (%u ms)", static_cast<unsigned>(remoteGoRemMs));
            QueueAudioAlert(ALERT_AUTO_GO);
            return true;
        }

        const double elapsedAfterGo = (m_roster.nativeGoSec > 0.0) ? (now - m_roster.nativeGoSec) : 0.0;

        // Amigos online, mas todos so no menu: breve carencia (podem estar escolhendo a pista) e libera.
        if (relevantFriends == 0) {
            const double grace = std::max(0.0, static_cast<double>(cfg.mpMenuGraceSec));
            if (elapsedAfterGo >= grace) {
                ReleaseBarrier(now, "amigos online estao so no menu");
                return false;
            }
            return true;
        }

        if (!m_roster.waitTonePlayed && elapsedAfterGo > 0.20 && readyFriends < relevantFriends) {
            m_roster.waitTonePlayed = true;
            QueueAudioAlert(ALERT_WAITING_GRID);
            m_diag.AddEvent(now, "aguardando %d amigo(s) (carregando=%d intro=%d)",
                            relevantFriends - readyFriends, loadingFriends, introFriends);
        }

        // TODOS os amigos a caminho ja terminaram o 3-2-1-GO na mesma pista? Larga todo mundo junto!
        if (readyFriends >= relevantFriends) {
            if (m_roster.allReadySinceSec == 0.0) {
                m_roster.allReadySinceSec = now;
            }
            if ((now - m_roster.allReadySinceSec) >= 0.12) {
                m_roster.activeLaunchTok = ++m_launchTokenGen;
                m_roster.goReleaseAtSec  = now + 0.55;
                m_diag.AddEvent(now, "todos prontos: disparando contagem simultanea (%d amigo(s))", relevantFriends);
                QueueAudioAlert(ALERT_AUTO_GO);
                return true;
            }
        } else {
            m_roster.allReadySinceSec = 0.0;
        }

        // Timeout de seguranca depois do nosso GO (maior se o amigo esta carregando / na intro da mesma pista):
        double timeout = maxWaitAfterGo;
        if (loadingFriends > 0) {
            timeout = std::max(timeout, std::min(static_cast<double>(cfg.mpLoadingMaxWaitSec), 60.0));
        } else if (introFriends > 0) {
            timeout = std::max(timeout, 18.0);
        }
        if (elapsedAfterGo >= timeout) {
            m_roster.activeLaunchTok = ++m_launchTokenGen;
            m_roster.goReleaseAtSec  = now + 0.55;
            m_diag.AddEvent(now, "TIMEOUT de %.0fs: largando sem esperar mais", timeout);
            QueueAudioAlert(ALERT_AUTO_GO);
            return true;
        }

        return true;
    }

    void HandleLocalPlayerOnMainThread(uintptr_t playerVeh, float dt, double now, const ModConfig& cfg) {
        m_diag.OnPlayerFrame(now);
        const bool holding = EvaluateAutoStartBarrier(now, cfg);

        if (holding && m_roster.localSpawnValid) {
            NetCarKinematics holdPose = m_roster.localSpawnPose;
            holdPose.linVel    = {};
            holdPose.angVel    = {};
            holdPose.realSpeed = 0.0f;
            holdPose.boosting  = 0;
            if (!m_roster.nativeGoReached) {
                // A sonda do jogador so vale quando nao ha bots suficientes (o jogador pode estar acelerando na contagem).
                if (m_roster.aiCount >= 3) {
                    DriveVehicleKinematics(playerVeh, holdPose, true);
                } else if (HoldAndProbeNativeGo(playerVeh, holdPose, dt, now - m_roster.raceEnterSec, m_roster.goStreakLocal, m_roster.maxHoldFwdLocal)) {
                    MarkNativeGo(now, "sonda-jogador");
                }
            } else {
                DriveVehicleKinematics(playerVeh, holdPose, true);
            }
        }

        NetCarKinematics localKin{};
        if (!CaptureCarKinematics(playerVeh, localKin)) return;

        RacePhase phase = PHASE_RACING_LIVE;
        uint16_t remMs  = 0;
        if (holding) {
            if (m_roster.goReleaseAtSec > 0.0) {
                phase = PHASE_COUNTDOWN_GO;
                const double rem = std::max(0.0, (m_roster.goReleaseAtSec - now) * 1000.0);
                remMs = static_cast<uint16_t>(std::min(rem, 10000.0));
            } else if (m_roster.nativeGoReached) {
                phase = PHASE_WAITING_GRID;
            } else {
                phase = PHASE_INTRO_COUNTDOWN;
            }
        }

        // Copia ultraleve em memoria (sem syscalls!) para a NetThread enviar em background
        EnterCriticalSection(&m_lock);
        m_outgoing.lastRaceFrameSec = now;
        m_outgoing.racePhase        = static_cast<uint8_t>(phase);
        m_outgoing.raceInstanceId   = m_roster.instanceId;
        m_outgoing.launchToken      = m_roster.activeLaunchTok;
        m_outgoing.goRemainingMs    = remMs;
        m_outgoing.trackOriginP0    = m_roster.origTrackP0;
        m_outgoing.localCar         = localKin;
        LeaveCriticalSection(&m_lock);
    }

    bool ApplyRemoteHumanToAvatar(uintptr_t avatarVeh, int remoteSlot, float dt, double now, const ModConfig& cfg, bool forceHardSnap) {
        if (remoteSlot < 1 || remoteSlot > 3) return false;
        const int idx = remoteSlot - 1;

        EnterCriticalSection(&m_lock);
        RemotePeerRuntime& peer = m_peers[idx];
        const bool sameTrack = (!m_roster.localSpawnValid)
            || (!IsFiniteVec3(peer.trackOriginP0))
            || (DistSqVec3(peer.trackOriginP0, m_roster.origTrackP0) < (45.0f * 45.0f));
        const bool active = (peer.racePhase != PHASE_MENU_LOADING)
            && (peer.racePhase != PHASE_LOADING_TRACK)
            && sameTrack
            && peer.netCar.valid
            && (peer.lastInRaceSec > 0.0)
            && ((now - peer.lastInRaceSec) < 1.80);

        if (!active) {
            LeaveCriticalSection(&m_lock);
            return false;
        }

        const NetCarKinematics target = peer.netCar;
        const double packetAge = std::min(0.12, std::max(0.0, now - peer.lastInRaceSec));
        if (dt <= 0.0f || dt > 0.15f) dt = 0.016667f;

        const GameMemory::Vec3 targetPos{
            target.pos.x + target.linVel.x * static_cast<float>(packetAge),
            target.pos.y + target.linVel.y * static_cast<float>(packetAge),
            target.pos.z + target.linVel.z * static_cast<float>(packetAge)
        };

        bool doSnap = forceHardSnap;
        if (!peer.smoothInit || peer.boundVeh != avatarVeh) {
            peer.smoothInit  = true;
            peer.boundVeh    = avatarVeh;
            peer.smoothPos   = targetPos;
            peer.smoothVel   = target.linVel;
            peer.smoothQuat  = NormalizeQuat(target.quat);
            peer.smoothRight = target.right;
            peer.smoothUp    = target.up;
            peer.smoothFwd   = target.forward;
            doSnap           = true;
        } else {
            // 1) Integracao inercial continua a cada quadro (movimento 100% liso a 60/144 FPS!)
            peer.smoothPos.x += peer.smoothVel.x * dt;
            peer.smoothPos.y += peer.smoothVel.y * dt;
            peer.smoothPos.z += peer.smoothVel.z * dt;

            const float errSq = DistSqVec3(targetPos, peer.smoothPos);
            if (errSq > (16.0f * 16.0f) || forceHardSnap) {
                peer.smoothPos   = targetPos;
                peer.smoothVel   = target.linVel;
                peer.smoothQuat  = NormalizeQuat(target.quat);
                peer.smoothRight = target.right;
                peer.smoothUp    = target.up;
                peer.smoothFwd   = target.forward;
                doSnap           = true;
            } else {
                // 2) Convergencia suave criticamente amortecida (zero recuo brusco em picos de ping!)
                const float posAlpha = 1.0f - std::exp(-10.5f * dt);
                const float velAlpha = 1.0f - std::exp(-18.0f * dt);
                const float rotAlpha = 1.0f - std::exp(-std::max(10.0f, std::min(cfg.mpSmoothingRate, 45.0f)) * dt);

                const GameMemory::Vec3 desiredVel{
                    target.linVel.x + (targetPos.x - peer.smoothPos.x) * 6.5f,
                    target.linVel.y + (targetPos.y - peer.smoothPos.y) * 6.5f,
                    target.linVel.z + (targetPos.z - peer.smoothPos.z) * 6.5f
                };
                peer.smoothVel  = LerpVec3(peer.smoothVel, desiredVel, velAlpha);
                peer.smoothPos  = LerpVec3(peer.smoothPos, targetPos, posAlpha);
                peer.smoothQuat = NlerpQuat(peer.smoothQuat, NormalizeQuat(target.quat), rotAlpha);

                const GameMemory::Vec3 f = NormalizeVec3(LerpVec3(peer.smoothFwd, target.forward, rotAlpha), { 0.0f, 0.0f, 1.0f });
                const GameMemory::Vec3 uLerp = LerpVec3(peer.smoothUp, target.up, rotAlpha);
                const float uf = DotVec3(uLerp, f);
                const GameMemory::Vec3 u = NormalizeVec3({ uLerp.x - f.x * uf, uLerp.y - f.y * uf, uLerp.z - f.z * uf }, { 0.0f, 1.0f, 0.0f });
                const GameMemory::Vec3 rLerp = LerpVec3(peer.smoothRight, target.right, rotAlpha);
                GameMemory::Vec3 c = CrossVec3(u, f);
                if (DotVec3(c, rLerp) < 0.0f) {
                    c = { -c.x, -c.y, -c.z };
                }
                peer.smoothFwd   = f;
                peer.smoothUp    = u;
                peer.smoothRight = NormalizeVec3(c, { 1.0f, 0.0f, 0.0f });
            }
        }

        NetCarKinematics renderKin = target;
        renderKin.pos     = peer.smoothPos;
        renderKin.linVel  = peer.smoothVel;
        renderKin.quat    = peer.smoothQuat;
        renderKin.right   = peer.smoothRight;
        renderKin.up      = peer.smoothUp;
        renderKin.forward = peer.smoothFwd;
        LeaveCriticalSection(&m_lock);

        DriveVehicleKinematics(avatarVeh, renderKin, doSnap);
        return true;
    }

    static bool ParseEndpointString(const std::string& raw, uint16_t defaultPort, sockaddr_in& outAddr) {
        std::string s = raw;
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
        if (s.empty()) return false;

        uint16_t port = defaultPort;
        const size_t colon = s.find(':');
        if (colon != std::string::npos) {
            const int parsedPort = std::atoi(s.substr(colon + 1).c_str());
            if (parsedPort > 0 && parsedPort <= 65535) {
                port = static_cast<uint16_t>(parsedPort);
            }
            s = s.substr(0, colon);
        }

        in_addr ip{};
        if (inet_pton(AF_INET, s.c_str(), &ip) != 1) return false;
        if (ip.s_addr == 0 || ip.s_addr == INADDR_NONE) return false;

        outAddr = sockaddr_in{};
        outAddr.sin_family = AF_INET;
        outAddr.sin_addr   = ip;
        outAddr.sin_port   = htons(port);
        return true;
    }

    void ApplyPeerConfig(const ModConfig& cfg, int clampedSlot) {
        const uint16_t defPort = static_cast<uint16_t>(cfg.mpPort);

        std::vector<sockaddr_in> configured;
        sockaddr_in addr{};
        if (ParseEndpointString(cfg.mpHostIP, defPort, addr))  configured.push_back(addr);
        if (ParseEndpointString(cfg.mpPeer1IP, defPort, addr)) configured.push_back(addr);
        if (ParseEndpointString(cfg.mpPeer2IP, defPort, addr)) configured.push_back(addr);

        EnterCriticalSection(&m_lock);
        m_localSlot          = clampedSlot;
        m_audioAlertsEnabled = cfg.mpAudioAlerts;
        m_autoBroadcast      = cfg.mpAutoDiscovery;
        m_defaultPort        = defPort;
        m_staticTargets      = configured;

        if (clampedSlot != 1 && ParseEndpointString(cfg.mpHostIP, defPort, addr)) {
            m_peers[0].endpoint    = addr;
            m_peers[0].hasEndpoint = true;
        }
        LeaveCriticalSection(&m_lock);
    }

    void FillKnownPeersLocked(NetPacketV3& pkt, double now) {
        for (int i = 0; i < 3; ++i) {
            pkt.knownPeers[i].slot = static_cast<uint8_t>(i + 1);
            if (m_peers[i].hasEndpoint && m_peers[i].lastRecvSec > 0.0 && (now - m_peers[i].lastRecvSec) < 15.0) {
                pkt.knownPeers[i].ipv4NetOrder = m_peers[i].endpoint.sin_addr.s_addr;
                pkt.knownPeers[i].portNetOrder = m_peers[i].endpoint.sin_port;
                pkt.knownPeers[i].active       = 1;
            }
        }
    }

    static bool SameEndpoint(const sockaddr_in& a, const sockaddr_in& b) {
        return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
    }

    void RefreshBroadcastInterfaces(double now) {
        if ((now - m_lastIfRefreshSec) < 3.0 && !m_cachedBcastIps.empty()) return;
        m_lastIfRefreshSec = now;

        m_cachedBcastIps.clear();
        m_cachedBcastIps.push_back(INADDR_BROADCAST);

        if (m_sock == INVALID_SOCKET) return;
        INTERFACE_INFO ifList[32]{};
        DWORD bytesRet = 0;
        if (WSAIoctl(m_sock, SIO_GET_INTERFACE_LIST, nullptr, 0,
                     ifList, sizeof(ifList), &bytesRet, nullptr, nullptr) == 0) {
            const size_t count = bytesRet / sizeof(INTERFACE_INFO);
            for (size_t i = 0; i < count; ++i) {
                const u_long fl = ifList[i].iiFlags;
                if ((fl & IFF_UP) == 0 || (fl & IFF_LOOPBACK) != 0) continue;
                const uint32_t ip   = ifList[i].iiAddress.AddressIn.sin_addr.s_addr;
                const uint32_t mask = ifList[i].iiNetmask.AddressIn.sin_addr.s_addr;
                if (ip == 0 || mask == 0) continue;
                const uint32_t directed = ip | (~mask);
                if (std::find(m_cachedBcastIps.begin(), m_cachedBcastIps.end(), directed) == m_cachedBcastIps.end()) {
                    m_cachedBcastIps.push_back(directed);
                }
            }
        }
    }

    void QueueAudioAlert(AudioAlertType alert) {
        if (!m_audioAlertsEnabled) return;
        m_pendingAudio.store(static_cast<int>(alert));
    }

    static DWORD WINAPI AudioThreadEntry(LPVOID param) {
        auto* self = static_cast<MultiplayerManager*>(param);
        while (self->m_running.load()) {
            const int ev = self->m_pendingAudio.exchange(ALERT_NONE);
            if (ev == ALERT_PEER_CONNECTED) {
                Beep(660, 75);
                Beep(880, 95);
            } else if (ev == ALERT_WAITING_GRID) {
                Beep(520, 60);
            } else if (ev == ALERT_AUTO_GO) {
                // Disparo curto e sincronizado (~0.55s): BEEP -> JÁ!
                Beep(660, 110);
                Sleep(330);
                if (!self->m_running.load()) break;
                Beep(1320, 220);
            } else {
                Sleep(35);
            }
        }
        return 0;
    }

    static DWORD WINAPI NetThreadEntry(LPVOID param) {
        auto* self = static_cast<MultiplayerManager*>(param);
        self->NetAsyncLoop();
        return 0;
    }

    // Thread 100% dedicada de Rede (Envio 60Hz + Recebimento + Descoberta Radmin/LAN):
    // NUNCA trava a thread de renderizacao ou fisica do jogo!
    void NetAsyncLoop() {
        double lastRaceSendSec  = 0.0;
        double lastMenuSendSec  = 0.0;
        double lastDiscoverySec = 0.0;

        while (m_running.load()) {
            if (m_sock == INVALID_SOCKET) {
                Sleep(15);
                continue;
            }

            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(m_sock, &readSet);
            timeval tv{};
            tv.tv_sec  = 0;
            tv.tv_usec = 4000; // Acorda instantaneamente quando chega pacote, ou a cada 4ms

            const int ready = select(0, &readSet, nullptr, nullptr, &tv);
            if (ready > 0) {
                for (int burst = 0; burst < 48; ++burst) {
                    NetPacketV3 pkt{};
                    sockaddr_in senderAddr{};
                    int senderLen = sizeof(senderAddr);
                    const int got = recvfrom(
                        m_sock,
                        reinterpret_cast<char*>(&pkt),
                        sizeof(pkt),
                        0,
                        reinterpret_cast<sockaddr*>(&senderAddr),
                        &senderLen
                    );
                    if (got == SOCKET_ERROR) {
                        if (WSAGetLastError() == WSAEMSGSIZE) {
                            // Pacote maior que o v4 (ex.: v2 de 432 bytes): amigo com versao antiga!
                            if (pkt.magic == kNetMagic && pkt.version != kNetVersion) {
                                m_diag.OnBadVersion(pkt.version);
                            }
                            continue;
                        }
                        break;
                    }
                    if (got <= 0) break;
                    if (got != sizeof(NetPacketV3)) {
                        if (got >= 5 && pkt.magic == kNetMagic && pkt.version != kNetVersion) {
                            m_diag.OnBadVersion(pkt.version);
                        }
                        continue;
                    }
                    if (pkt.magic != kNetMagic) continue;
                    if (pkt.version != kNetVersion) {
                        m_diag.OnBadVersion(pkt.version);
                        continue;
                    }
                    if (pkt.originSlot < 1 || pkt.originSlot > 3) continue;

                    ProcessIncomingPacket(pkt, senderAddr);
                }
            }

            // Envio assincrono de estado (60 Hz em corrida / 5 Hz no menu) + Descoberta Radmin sempre ativa!
            const double now = NowSec();
            NetPacketV3 outPkt{};
            std::vector<sockaddr_in> unicastTargets;
            bool inRaceNow       = false;
            bool autoBcastConfig = false;
            uint16_t defPort     = 27888;
            int connectedCount   = 0;

            EnterCriticalSection(&m_lock);
            const int localSlot  = m_localSlot;
            autoBcastConfig      = m_autoBroadcast;
            defPort              = m_defaultPort;
            inRaceNow            = (m_outgoing.lastRaceFrameSec > 0.0) && ((now - m_outgoing.lastRaceFrameSec) < 0.35);

            const bool dueSend = inRaceNow
                ? ((now - lastRaceSendSec) >= 0.0155)  // ~64 Hz liso em corrida
                : ((now - lastMenuSendSec) >= 0.2000); // 5 Hz no menu/loading para conexao instantanea

            const double loadSince = m_loadingSinceSec.load();
            const bool loadingNow = !inRaceNow && loadSince > 0.0 && (now - loadSince) < 30.0
                && m_outgoing.lastRaceFrameSec < loadSince;
            const uint8_t idlePhase = loadingNow ? static_cast<uint8_t>(PHASE_LOADING_TRACK)
                                                 : static_cast<uint8_t>(PHASE_MENU_LOADING);

            if (dueSend) {
                if (inRaceNow) lastRaceSendSec = now;
                else           lastMenuSendSec = now;

                outPkt.magic          = kNetMagic;
                outPkt.version        = kNetVersion;
                outPkt.originSlot     = static_cast<uint8_t>(localSlot);
                outPkt.racePhase      = inRaceNow ? m_outgoing.racePhase : idlePhase;
                outPkt.flags          = inRaceNow ? PKT_FLAG_IN_RACE : 0;
                outPkt.seq            = ++m_sendSeq;
                outPkt.launchToken    = inRaceNow ? m_outgoing.launchToken : 0;
                outPkt.goRemainingMs  = inRaceNow ? m_outgoing.goRemainingMs : 0;
                outPkt.raceInstanceId = m_outgoing.raceInstanceId;
                outPkt.trackOriginP0  = m_outgoing.trackOriginP0;
                outPkt.playerCar      = inRaceNow ? m_outgoing.localCar : NetCarKinematics{};

                FillKnownPeersLocked(outPkt, now);

                for (int i = 0; i < 3; ++i) {
                    if ((i + 1) == localSlot) continue;
                    if (m_peers[i].hasEndpoint) {
                        unicastTargets.push_back(m_peers[i].endpoint);
                        if (m_peers[i].lastRecvSec > 0.0 && (now - m_peers[i].lastRecvSec) < 4.0) {
                            ++connectedCount;
                        }
                    }
                }
                for (const auto& st : m_staticTargets) {
                    bool dup = false;
                    for (const auto& t : unicastTargets) {
                        if (SameEndpoint(t, st)) { dup = true; break; }
                    }
                    if (!dup) unicastTargets.push_back(st);
                }
            }
            LeaveCriticalSection(&m_lock);

            if (!dueSend) continue;

            for (const auto& dst : unicastTargets) {
                sendto(m_sock, reinterpret_cast<const char*>(&outPkt), sizeof(outPkt), 0,
                       reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
            }

            // Continua anunciando na sub-rede do Radmin VPN (26.255.255.255) tanto no Menu quanto na Corrida
            // enquanto ainda faltarem amigos na sala (< 2 amigos conectados), a cada 600ms!
            if (autoBcastConfig && connectedCount < 2 && (now - lastDiscoverySec) >= 0.60) {
                lastDiscoverySec = now;
                RefreshBroadcastInterfaces(now);
                const uint16_t netPort = htons(defPort);
                for (uint32_t bIp : m_cachedBcastIps) {
                    sockaddr_in bcast{};
                    bcast.sin_family      = AF_INET;
                    bcast.sin_addr.s_addr = bIp;
                    bcast.sin_port        = netPort;
                    sendto(m_sock, reinterpret_cast<const char*>(&outPkt), sizeof(outPkt), 0,
                           reinterpret_cast<const sockaddr*>(&bcast), sizeof(bcast));
                }
            }
        }
    }

    void ProcessIncomingPacket(const NetPacketV3& pkt, const sockaddr_in& senderAddr) {
        const double now = NowSec();
        bool newlyConnected = false;
        sockaddr_in relayTarget{};
        bool shouldRelay = false;

        EnterCriticalSection(&m_lock);
        const int localSlot = m_localSlot;
        if (pkt.originSlot == static_cast<uint8_t>(localSlot)) {
            LeaveCriticalSection(&m_lock);
            return;
        }

        const int idx = static_cast<int>(pkt.originSlot) - 1;
        RemotePeerRuntime& peer = m_peers[idx];
        const bool isRelayed = (pkt.flags & PKT_FLAG_RELAYED) != 0;

        if (!isRelayed) {
            peer.endpoint          = senderAddr;
            peer.hasEndpoint       = true;
            peer.lastDirectRecvSec = now;
        }

        if (peer.lastRecvSec > 0.0 && (now - peer.lastRecvSec) < 3.5) {
            const int32_t seqDiff = static_cast<int32_t>(pkt.seq - peer.lastSeq);
            if (seqDiff <= 0) {
                LeaveCriticalSection(&m_lock);
                return;
            }
        } else {
            newlyConnected = true;
        }

        m_diag.OnPacket(idx, now, pkt.seq, peer.lastSeq, !newlyConnected,
                        (pkt.flags & PKT_FLAG_IN_RACE) != 0, pkt.racePhase);
        peer.lastSeq        = pkt.seq;
        peer.lastRecvSec    = now;
        peer.racePhase      = pkt.racePhase;
        peer.raceInstanceId = pkt.raceInstanceId;
        peer.launchToken    = pkt.launchToken;
        peer.goRemainingMs  = pkt.goRemainingMs;
        peer.trackOriginP0  = pkt.trackOriginP0;

        if ((pkt.flags & PKT_FLAG_IN_RACE) != 0 && pkt.playerCar.valid && IsFiniteVec3(pkt.playerCar.pos)) {
            peer.lastInRaceSec = now;
            peer.netCar        = pkt.playerCar;
        }

        // Todos os 3 PCs compartilham e aprendem endpoints diretos automaticamente (Full Mesh P2P!)
        for (int k = 0; k < 3; ++k) {
            const auto& kp = pkt.knownPeers[k];
            if (!kp.active || kp.slot < 1 || kp.slot > 3 || kp.slot == static_cast<uint8_t>(localSlot)) continue;
            const int kIdx = static_cast<int>(kp.slot) - 1;
            if (!m_peers[kIdx].hasEndpoint && kp.ipv4NetOrder != 0 && kp.portNetOrder != 0) {
                m_peers[kIdx].endpoint.sin_family      = AF_INET;
                m_peers[kIdx].endpoint.sin_addr.s_addr = kp.ipv4NetOrder;
                m_peers[kIdx].endpoint.sin_port        = kp.portNetOrder;
                m_peers[kIdx].hasEndpoint              = true;
            }
        }

        // Relay inteligente: o Slot 1 encaminha entre J2 e J3 caso algum firewall bloqueie P2P direto
        if (localSlot == 1 && !isRelayed) {
            const int otherSlot = (pkt.originSlot == 2) ? 3 : 2;
            const int otherIdx  = otherSlot - 1;
            if (m_peers[otherIdx].hasEndpoint && m_peers[otherIdx].lastRecvSec > 0.0
                && (now - m_peers[otherIdx].lastRecvSec) < 5.0) {
                relayTarget = m_peers[otherIdx].endpoint;
                shouldRelay = true;
            }
        }
        LeaveCriticalSection(&m_lock);

        if (shouldRelay && m_sock != INVALID_SOCKET) {
            NetPacketV3 relayed = pkt;
            relayed.flags |= PKT_FLAG_RELAYED;
            sendto(m_sock, reinterpret_cast<const char*>(&relayed), sizeof(relayed), 0,
                   reinterpret_cast<const sockaddr*>(&relayTarget), sizeof(relayTarget));
        }

        if (newlyConnected) {
            QueueAudioAlert(ALERT_PEER_CONNECTED);
        }
    }

    CRITICAL_SECTION           m_lock{};
    SOCKET                     m_sock               = INVALID_SOCKET;
    HANDLE                     m_netThread          = nullptr;
    HANDLE                     m_audioThread        = nullptr;
    std::atomic<bool>          m_running{ false };
    bool                       m_wsaInit            = false;
    uint16_t                   m_boundPort          = 0;
    uint16_t                   m_defaultPort        = 27888;
    int                        m_localSlot          = 1;
    bool                       m_audioAlertsEnabled = true;
    bool                       m_autoBroadcast      = true;

    std::vector<sockaddr_in>   m_staticTargets;
    std::vector<uint32_t>      m_cachedBcastIps;
    double                     m_lastIfRefreshSec   = 0.0;

    RemotePeerRuntime          m_peers[3]{};
    OutgoingStateBuffer        m_outgoing{};
    RaceRoster                 m_roster{};

    uint32_t                   m_sendSeq            = 0;
    std::atomic<uint32_t>      m_raceCounter{ 0 };
    std::atomic<uint32_t>      m_launchTokenGen{ 1 };
    std::atomic<bool>          m_forceSkipBarrier{ false };
    std::atomic<bool>          m_pendingTrackReload{ false };
    std::atomic<double>        m_loadingSinceSec{ 0.0 };
    Diag::Collector            m_diag;
    std::atomic<int>           m_pendingAudio{ ALERT_NONE };
    bool                       m_prevSkipKey        = false;
};

} // namespace Multiplayer
