#pragma once

// WinSock2 DEVE vir antes de Windows.h
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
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
#include "GameMemory.h"

namespace Multiplayer {

// ============================================================================
//  PROTOCOLO BINARIO UDP - BeatThatNet v2 (3 Jogadores em Telas Individuais)
//  Compativel com Radmin VPN, Tailscale, ZeroTier e LAN local.
// ============================================================================

inline constexpr uint32_t kNetMagic   = 0x48574D50u; // 'HWMP'
inline constexpr uint8_t  kNetVersion = 2;

enum NetPacketType : uint8_t {
    PKT_STATE_HEARTBEAT = 1,
    PKT_RACE_START_CMD  = 2,
};

enum NetPacketFlags : uint8_t {
    PKT_FLAG_IN_RACE   = 1 << 0,
    PKT_FLAG_RELAYED   = 1 << 1,
    PKT_FLAG_HAS_BOTS  = 1 << 2,
    PKT_FLAG_GATE_HOLD = 1 << 3,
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
};

struct NetEndpointInfo {
    uint32_t ipv4NetOrder = 0; // sin_addr.s_addr
    uint16_t portNetOrder = 0; // sin_port
    uint8_t  slot         = 0; // 1..3
    uint8_t  active       = 0;
};

struct NetStatePacket {
    uint32_t         magic        = kNetMagic;
    uint8_t          version      = kNetVersion;
    uint8_t          pktType      = PKT_STATE_HEARTBEAT;
    uint8_t          originSlot   = 1; // 1..3
    uint8_t          flags        = 0;
    uint32_t         seq          = 0;
    uint32_t         senderTickMs = 0;
    uint32_t         cmdId        = 0;
    uint16_t         countdownMs  = 0;
    uint16_t         reserved     = 0;
    NetEndpointInfo  knownPeers[3]{};
    NetCarKinematics playerCar{};
    NetCarKinematics sharedBots[3]{};
};
#pragma pack(pop)

static_assert(sizeof(NetCarKinematics) == 96, "NetCarKinematics deve ter exatamente 96 bytes");
static_assert(sizeof(NetEndpointInfo)  == 8,  "NetEndpointInfo deve ter exatamente 8 bytes");
static_assert(sizeof(NetStatePacket)   == 432,"NetStatePacket deve ter exatamente 432 bytes");

// ============================================================================
//  ASSINATURAS VERIFICADAS DO PHYSX 2.4 (NpActor @ vtable 0x008D3424)
//  E FUNCAO NATIVA DE VEICULO DO JOGADOR (0x00601860)
// ============================================================================

using NxSetVec3Fn      = void(__thiscall*)(void* actor, const GameMemory::Vec3* v);
using NxSetQuatFn      = void(__thiscall*)(void* actor, const NetQuat* q);
using NxGetVec3Fn      = GameMemory::Vec3*(__thiscall*)(void* actor, GameMemory::Vec3* out);
using NxGetQuatFn      = NetQuat*(__thiscall*)(void* actor, NetQuat* out);
using VehicleIsPlayerFn= bool(__thiscall*)(void* vehicle, int checkAttachments);

inline constexpr uintptr_t kAddrVehicleIsPlayer = 0x00601860;

// Indices de byte confirmados via disassembly de HOT.exe (NpActor vtable = 0x008D3424):
//   +0x018 [06] = setGlobalPosition(const NxVec3*)
//   +0x020 [08] = setGlobalOrientationQuat(const NxQuat*)
//   +0x028 [10] = getGlobalPosition(NxVec3*)
//   +0x030 [12] = getGlobalOrientationQuat(NxQuat*)
//   +0x0D8 [54] = setLinearVelocity(const NxVec3*)
//   +0x0DC [55] = setAngularVelocity(const NxVec3*)
//   +0x0E0 [56] = getLinearVelocity(NxVec3*)
//   +0x0E4 [57] = getAngularVelocity(NxVec3*)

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
    const float dot = a.x * bx + a.y * by + a.z * bz + a.w * bw;
    if (dot < 0.0f) {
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

inline void ApplyHardPoseToVehicle(uintptr_t veh, const NetCarKinematics& st) {
    if (!GameMemory::IsValidAddress(veh) || !IsFiniteVec3(st.pos)) return;

    uintptr_t actor = 0;
    if (GameMemory::SafeRead<uintptr_t>(veh, GameMemory::VehicleOffsets::NxActorPtr, actor) && IsValidNpActor(actor)) {
        uintptr_t* vtbl = *reinterpret_cast<uintptr_t**>(actor);
        auto setPosFn    = reinterpret_cast<NxSetVec3Fn>(vtbl[0x018 / 4]);
        auto setQuatFn   = reinterpret_cast<NxSetQuatFn>(vtbl[0x020 / 4]);
        auto setLinVelFn = reinterpret_cast<NxSetVec3Fn>(vtbl[0x0D8 / 4]);
        auto setAngVelFn = reinterpret_cast<NxSetVec3Fn>(vtbl[0x0DC / 4]);

        GameMemory::Vec3 lv = IsFiniteVec3(st.linVel, 500.0f) ? st.linVel : GameMemory::Vec3{};
        GameMemory::Vec3 av = IsFiniteVec3(st.angVel, 50.0f)  ? st.angVel : GameMemory::Vec3{};
        NetQuat q = IsFiniteQuat(st.quat) ? NormalizeQuat(st.quat) : NetQuat{};

        __try {
            setPosFn(reinterpret_cast<void*>(actor), &st.pos);
            setQuatFn(reinterpret_cast<void*>(actor), &q);
            setLinVelFn(reinterpret_cast<void*>(actor), &lv);
            setAngVelFn(reinterpret_cast<void*>(actor), &av);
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

// ============================================================================
//  GERENCIADOR MULTIPLAYER 3 JOGADORES (THREAD UDP + SYNC DE CORRIDA)
// ============================================================================

enum AudioAlertType : int {
    ALERT_NONE           = 0,
    ALERT_PEER_CONNECTED = 1,
    ALERT_COUNTDOWN_321  = 2,
    ALERT_GATE_HOLD      = 3,
};

class MultiplayerManager {
public:
    MultiplayerManager() {
        InitializeCriticalSection(&m_lock);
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
                std::printf("[MP 3P] ERRO: WSAStartup falhou.\n");
                return;
            }
            m_wsaInit = true;

            SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (s == INVALID_SOCKET) {
                std::printf("[MP 3P] ERRO: falha ao criar socket UDP.\n");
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

            // Evita WSAECONNRESET espúrio no Windows quando um peer ainda nao abriu a porta UDP
            DWORD bytesReturned = 0;
            BOOL newBehavior = FALSE;
            constexpr DWORD kSioUdpConnReset = _WSAIOW(IOC_VENDOR, 12);
            WSAIoctl(s, kSioUdpConnReset, &newBehavior, sizeof(newBehavior), nullptr, 0, &bytesReturned, nullptr, nullptr);

            sockaddr_in bindAddr{};
            bindAddr.sin_family = AF_INET;
            bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
            bindAddr.sin_port = htons(localPort);

            if (bind(s, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR) {
                std::printf("[MP 3P] AVISO: Porta UDP %u ocupada (erro %d). Tentando porta alternativa %u...\n",
                    static_cast<unsigned int>(localPort), WSAGetLastError(),
                    static_cast<unsigned int>(localPort + clampedSlot));
                bindAddr.sin_port = htons(static_cast<uint16_t>(localPort + clampedSlot));
                if (bind(s, reinterpret_cast<const sockaddr*>(&bindAddr), sizeof(bindAddr)) == SOCKET_ERROR) {
                    std::printf("[MP 3P] ERRO: Nao foi possivel abrir socket UDP (%d).\n", WSAGetLastError());
                    closesocket(s);
                    return;
                }
                m_boundPort = static_cast<uint16_t>(localPort + clampedSlot);
            } else {
                m_boundPort = localPort;
            }

            m_sock = s;
            m_running.store(true);
            m_netThread = CreateThread(nullptr, 0, &MultiplayerManager::NetThreadEntry, this, 0, nullptr);
            m_audioThread = CreateThread(nullptr, 0, &MultiplayerManager::AudioThreadEntry, this, 0, nullptr);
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

    // Chamado no loop de gerenciamento (ModMainThread) a cada ~16ms para hotkeys e heartbeat no menu
    void PollHotkeysAndMenuHeartbeat(const ModConfig& cfg) {
        if (!cfg.mpEnabled || !m_running.load()) return;

        const DWORD now = GetTickCount();
        const bool altDown = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;

        // F5 (padrao 116): Largada Sincronizada 3-2-1-JA entre os 3 PCs!
        const bool syncDown = !altDown && (cfg.mpSyncStartKey > 0) && ((GetAsyncKeyState(cfg.mpSyncStartKey) & 0x8000) != 0);
        if (syncDown && !m_prevSyncKey) {
            TriggerSynchronizedCountdown(now, cfg);
        }
        m_prevSyncKey = syncDown;

        // F4 (padrao 115, sem Alt): Segura/Solta espera na largada
        const bool holdDown = !altDown && (cfg.mpHoldGateKey > 0) && ((GetAsyncKeyState(cfg.mpHoldGateKey) & 0x8000) != 0);
        if (holdDown && !m_prevHoldKey) {
            ToggleGateHold(now, cfg);
        }
        m_prevHoldKey = holdDown;

        // Se nao estamos dentro da corrida ha >350ms, envia heartbeat de menu a cada 250ms
        const DWORD lastRace = m_lastRaceTickMs.load();
        const bool currentlyInRace = (lastRace != 0) && ((now - lastRace) < 450);
        if (!currentlyInRace && (now - m_lastHeartbeatSentMs >= 250)) {
            m_lastHeartbeatSentMs = now;
            SendMenuHeartbeat(now, cfg);
        }

        // Atualiza resumo periodico no console a cada 4 segundos se houver atividade
        if (now - m_lastStatusPrintMs >= 4000) {
            m_lastStatusPrintMs = now;
            PrintConnectionStatusIfChanged(now);
        }
    }

    // Chamado na thread principal do jogo dentro de Hooked_UpdatePhysics para CADA Vehicle* da corrida.
    // Retorna `true` se este `veh` e controlado pela rede (amigo remoto ou bot sincronizado pelo Host),
    // para que o mod NAO aplique o boost local da IA em cima dele.
    bool OnVehiclePhysicsTick(uintptr_t veh, float dt, const ModConfig& cfg, bool& outIsLocalPlayer) {
        outIsLocalPlayer = false;
        if (!GameMemory::IsValidAddress(veh)) return false;

        const DWORD now = GetTickCount();
        const bool nativeIsPlayer = SafeCallIsHumanPlayer(veh);

        if (!cfg.mpEnabled || !m_running.load()) {
            // Mesmo com MP desligado, usa deteccao robusta de jogador que funciona ao trocar de corrida!
            UpdateRosterVehicle(veh, nativeIsPlayer, now, cfg, false);
            outIsLocalPlayer = (veh == m_roster.localPlayerVeh);
            return false;
        }

        m_lastRaceTickMs.store(now);
        UpdateRosterVehicle(veh, nativeIsPlayer, now, cfg, true);
        outIsLocalPlayer = (veh == m_roster.localPlayerVeh);

        if (outIsLocalPlayer) {
            HandleLocalPlayerInRace(veh, dt, now, cfg);
            return false;
        }

        // Verifica qual slot de IA este `veh` ocupa no grid travado (0..4)
        int aiIndex = -1;
        for (int i = 0; i < m_roster.aiCount; ++i) {
            if (m_roster.aiVehicles[i] == veh) {
                aiIndex = i;
                break;
            }
        }
        if (aiIndex < 0) return false;

        // Se a largada sincronizada estiver segurando o grid, segura os bots tambem!
        if (IsGateCurrentlyHolding(now)) {
            if (m_roster.aiSpawnCaptured[aiIndex]) {
                ApplyHardPoseToVehicle(veh, m_roster.aiSpawnPose[aiIndex]);
            }
            return true;
        }

        const int localSlot = std::max(1, std::min(cfg.mpPlayerSlot, 3));

        // Mapeamento simetrico matematicamente identico nos 3 PCs:
        //   Slot 1 (PC 1): Local=P1(P0), ai[0]=P2(G1), ai[1]=P3(G2)
        //   Slot 2 (PC 2): Local=P2(G1), ai[0]=P1(P0), ai[1]=P3(G2)
        //   Slot 3 (PC 3): Local=P3(G2), ai[0]=P2(G1), ai[1]=P1(P0)
        int remoteHumanSlot = 0;
        if (aiIndex == 0) {
            remoteHumanSlot = (localSlot == 2) ? 1 : 2;
        } else if (aiIndex == 1) {
            remoteHumanSlot = (localSlot == 3) ? 1 : 3;
        }

        if (remoteHumanSlot >= 1 && remoteHumanSlot <= 3) {
            return ApplyRemoteHumanToAvatar(veh, remoteHumanSlot, dt, now, cfg);
        }

        // Bots compartilhados restantes (aiIndex 2, 3, 4 -> sharedBots[0, 1, 2])
        const int sharedBotIdx = aiIndex - 2;
        if (cfg.mpSyncRemainingBots && sharedBotIdx >= 0 && sharedBotIdx < 3) {
            if (localSlot == 1) {
                // Host captura o estado deste bot para transmitir aos Jogadores 2 e 3
                NetCarKinematics bk{};
                if (CaptureCarKinematics(veh, bk)) {
                    EnterCriticalSection(&m_lock);
                    m_localSharedBots[sharedBotIdx] = bk;
                    LeaveCriticalSection(&m_lock);
                }
                return false; // Host simula os 3 bots normalmente com a IA v1.7
            } else {
                // Jogadores 2 e 3 espelham os 3 bots do Host (se o Host estiver na corrida)
                return ApplyHostSharedBot(veh, sharedBotIdx, dt, now, cfg);
            }
        }

        return false;
    }

private:
    struct RemotePeerRuntime {
        sockaddr_in      endpoint{};
        bool             hasEndpoint     = false;
        DWORD            lastRecvMs      = 0;
        DWORD            lastInRaceMs    = 0;
        uint32_t         lastSeq         = 0;
        bool             inRace          = false;
        NetCarKinematics netCar{};
        // Estado visual interpolado localmente na main thread
        bool             smoothInit      = false;
        uintptr_t        boundVeh        = 0;
        GameMemory::Vec3 smoothPos{};
        NetQuat          smoothQuat{};
        GameMemory::Vec3 smoothRight{ 1.0f, 0.0f, 0.0f };
        GameMemory::Vec3 smoothUp{ 0.0f, 1.0f, 0.0f };
        GameMemory::Vec3 smoothFwd{ 0.0f, 0.0f, 1.0f };
    };

    struct SharedBotRuntime {
        DWORD            lastRecvMs = 0;
        NetCarKinematics netCar{};
        bool             smoothInit = false;
        uintptr_t        boundVeh   = 0;
        GameMemory::Vec3 smoothPos{};
        NetQuat          smoothQuat{};
        GameMemory::Vec3 smoothRight{ 1.0f, 0.0f, 0.0f };
        GameMemory::Vec3 smoothUp{ 0.0f, 1.0f, 0.0f };
        GameMemory::Vec3 smoothFwd{ 0.0f, 0.0f, 1.0f };
    };

    struct RaceRoster {
        uintptr_t        localPlayerVeh   = 0;
        NetCarKinematics localSpawnPose{};
        bool             localSpawnValid  = false;
        DWORD            lastAnyTickMs    = 0;
        DWORD            lastPlayerTickMs = 0;
        uint32_t         playerTickCount  = 0;
        bool             gridLocked       = false;
        bool             gridSwapped      = false;
        int              aiCount          = 0;
        uintptr_t        aiVehicles[8]{};
        NetCarKinematics aiSpawnPose[8]{};
        bool             aiSpawnCaptured[8]{};
    };

    void ResetRoster(DWORD now) {
        m_roster = RaceRoster{};
        m_roster.lastAnyTickMs = now;
        EnterCriticalSection(&m_lock);
        for (int i = 0; i < 3; ++i) {
            m_localSharedBots[i] = NetCarKinematics{};
            m_peers[i].smoothInit = false;
            m_peers[i].boundVeh   = 0;
            m_remoteBots[i].smoothInit = false;
            m_remoteBots[i].boundVeh   = 0;
        }
        LeaveCriticalSection(&m_lock);
    }

    void UpdateRosterVehicle(uintptr_t veh, bool nativeIsPlayer, DWORD now, const ModConfig& cfg, bool mpActive) {
        // Detecta nova corrida, restart rapido ou retorno do menu
        if (m_roster.lastAnyTickMs != 0 && (now - m_roster.lastAnyTickMs) > 600) {
            ResetRoster(now);
        } else if (m_roster.localPlayerVeh != 0 && nativeIsPlayer && veh != m_roster.localPlayerVeh) {
            ResetRoster(now);
        } else if (m_roster.localPlayerVeh != 0 && m_roster.lastPlayerTickMs != 0 && (now - m_roster.lastPlayerTickMs) > 450) {
            ResetRoster(now);
        }
        m_roster.lastAnyTickMs = now;

        if (nativeIsPlayer || m_roster.localPlayerVeh == 0) {
            if (nativeIsPlayer && m_roster.localPlayerVeh != veh) {
                // Caso raro: no frame 0 outro carro entrou antes da camera anexar; promove o verdadeiro player!
                for (int i = 0; i < m_roster.aiCount; ++i) {
                    if (m_roster.aiVehicles[i] == veh) {
                        m_roster.aiVehicles[i] = m_roster.localPlayerVeh;
                        break;
                    }
                }
                m_roster.localPlayerVeh = veh;
                m_roster.localSpawnValid = CaptureCarKinematics(veh, m_roster.localSpawnPose);
            } else if (m_roster.localPlayerVeh == 0) {
                m_roster.localPlayerVeh = veh;
                m_roster.localSpawnValid = CaptureCarKinematics(veh, m_roster.localSpawnPose);
            }
        }

        if (veh == m_roster.localPlayerVeh) {
            m_roster.lastPlayerTickMs = now;
            ++m_roster.playerTickCount;
            if (!m_roster.localSpawnValid) {
                m_roster.localSpawnValid = CaptureCarKinematics(veh, m_roster.localSpawnPose);
            }
            // No 3o tick do jogador todos os 6 carros ja registraram seus ponteiros: trava a ordem do grid!
            if (!m_roster.gridLocked && m_roster.playerTickCount >= 3 && m_roster.aiCount >= 2 && m_roster.localSpawnValid) {
                LockAndSwapStartingGrid(cfg, mpActive);
            }
            return;
        }

        // Registra carro de IA se ainda nao estiver na lista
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

        // Ordena os carros da IA pela posicao fisica real no grid em relacao a P0 (localSpawnPose),
        // garantindo que G1, G2, G3, G4, G5 sejam EXATAMENTE as mesmas vagas nos 3 computadores!
        const GameMemory::Vec3 p0  = m_roster.localSpawnPose.pos;
        const GameMemory::Vec3 fwd = NormalizeVec3(m_roster.localSpawnPose.forward, { 0.0f, 0.0f, 1.0f });
        const GameMemory::Vec3 rgt = NormalizeVec3(m_roster.localSpawnPose.right,   { 1.0f, 0.0f, 0.0f });

        struct SortEntry {
            uintptr_t        veh{};
            NetCarKinematics pose{};
            bool             valid = false;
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
            const float fDist = std::fabs(DotVec3(d, fwd));
            // Agrupa fileiras do grid com passos de 1.5 unidade para evitar empate por float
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
            // Jogador 2 troca de vaga com G1 (ai[0]), ficando P1=P0, P2=G1, P3=G2 nos 3 PCs!
            const NetCarKinematics p0Pose = m_roster.localSpawnPose;
            const NetCarKinematics g1Pose = m_roster.aiSpawnPose[0];
            ApplyHardPoseToVehicle(m_roster.localPlayerVeh, g1Pose);
            ApplyHardPoseToVehicle(m_roster.aiVehicles[0], p0Pose);
            m_roster.localSpawnPose = g1Pose;
            m_roster.aiSpawnPose[0] = p0Pose;
            m_roster.gridSwapped = true;
            std::printf("[MP 3P] Vaga de largada sincronizada: Jogador 2 posicionado em G1!\n");
        } else if (localSlot == 3 && m_roster.aiCount >= 2 && m_roster.aiSpawnCaptured[1]) {
            // Jogador 3 troca de vaga com G2 (ai[1]), ficando P1=P0, P2=G1, P3=G2 nos 3 PCs!
            const NetCarKinematics p0Pose = m_roster.localSpawnPose;
            const NetCarKinematics g2Pose = m_roster.aiSpawnPose[1];
            ApplyHardPoseToVehicle(m_roster.localPlayerVeh, g2Pose);
            ApplyHardPoseToVehicle(m_roster.aiVehicles[1], p0Pose);
            m_roster.localSpawnPose = g2Pose;
            m_roster.aiSpawnPose[1] = p0Pose;
            m_roster.gridSwapped = true;
            std::printf("[MP 3P] Vaga de largada sincronizada: Jogador 3 posicionado em G2!\n");
        } else {
            m_roster.gridSwapped = true;
            std::printf("[MP 3P] Vaga de largada sincronizada: Jogador 1 posicionado em P0!\n");
        }
    }

    bool IsGateCurrentlyHolding(DWORD now) {
        if (m_manualGateHold.load()) return true;
        const DWORD goTick = m_countdownGoTickMs.load();
        if (goTick != 0 && static_cast<int32_t>(goTick - now) > 0) {
            return true;
        }
        return false;
    }

    void HandleLocalPlayerInRace(uintptr_t playerVeh, float /*dt*/, DWORD now, const ModConfig& cfg) {
        if (IsGateCurrentlyHolding(now) && m_roster.localSpawnValid) {
            NetCarKinematics holdPose = m_roster.localSpawnPose;
            holdPose.linVel = {};
            holdPose.angVel = {};
            holdPose.realSpeed = 0.0f;
            holdPose.boosting = 0;
            ApplyHardPoseToVehicle(playerVeh, holdPose);
        }

        // Envia pacotes de estado a ~60 Hz (a cada >= 15 ms)
        if (now - m_lastRacePacketSentMs < 15) return;
        m_lastRacePacketSentMs = now;

        NetCarKinematics localKin{};
        if (!CaptureCarKinematics(playerVeh, localKin)) return;

        const int localSlot = std::max(1, std::min(cfg.mpPlayerSlot, 3));
        NetStatePacket pkt{};
        pkt.magic        = kNetMagic;
        pkt.version      = kNetVersion;
        pkt.pktType      = PKT_STATE_HEARTBEAT;
        pkt.originSlot   = static_cast<uint8_t>(localSlot);
        pkt.flags        = PKT_FLAG_IN_RACE;
        pkt.seq          = ++m_sendSeq;
        pkt.senderTickMs = now;
        pkt.playerCar    = localKin;

        const DWORD goTick = m_countdownGoTickMs.load();
        const int32_t remMs = (goTick != 0) ? static_cast<int32_t>(goTick - now) : 0;
        if (m_manualGateHold.load()) {
            pkt.flags |= PKT_FLAG_GATE_HOLD;
            pkt.cmdId = m_localCmdId.load();
        } else if (remMs > 0) {
            pkt.pktType = PKT_RACE_START_CMD;
            pkt.cmdId = m_localCmdId.load();
            pkt.countdownMs = static_cast<uint16_t>(std::min<int32_t>(remMs, 10000));
        }

        EnterCriticalSection(&m_lock);
        if (localSlot == 1 && cfg.mpSyncRemainingBots) {
            pkt.flags |= PKT_FLAG_HAS_BOTS;
            for (int i = 0; i < 3; ++i) {
                pkt.sharedBots[i] = m_localSharedBots[i];
            }
        }
        FillKnownPeersLocked(pkt, now);
        LeaveCriticalSection(&m_lock);

        BroadcastPacketToPeers(pkt, cfg, false);
    }

    bool ApplyRemoteHumanToAvatar(uintptr_t avatarVeh, int remoteSlot, float dt, DWORD now, const ModConfig& cfg) {
        if (remoteSlot < 1 || remoteSlot > 3) return false;
        const int idx = remoteSlot - 1;

        NetCarKinematics target{};
        DWORD lastInRaceMs = 0;
        bool inRace = false;

        EnterCriticalSection(&m_lock);
        RemotePeerRuntime& peer = m_peers[idx];
        inRace       = peer.inRace;
        lastInRaceMs = peer.lastInRaceMs;
        target       = peer.netCar;

        const bool active = inRace && target.valid && (lastInRaceMs != 0) && ((now - lastInRaceMs) < 1800);
        if (!active) {
            LeaveCriticalSection(&m_lock);
            return false; // Amigo ainda no menu ou desconectado -> deixa IA normal dirigir por enquanto
        }

        if (dt <= 0.0f || dt > 0.20f) dt = 0.016667f;
        const float ageSec = std::min(0.18f, std::max(0.0f, static_cast<float>(now - lastInRaceMs) * 0.001f));

        // Dead-reckoning (predicao linear curta para compensar ping de internet)
        const GameMemory::Vec3 predictedPos{
            target.pos.x + target.linVel.x * ageSec,
            target.pos.y + target.linVel.y * ageSec,
            target.pos.z + target.linVel.z * ageSec
        };

        if (!peer.smoothInit || peer.boundVeh != avatarVeh) {
            peer.smoothInit  = true;
            peer.boundVeh    = avatarVeh;
            peer.smoothPos   = predictedPos;
            peer.smoothQuat  = NormalizeQuat(target.quat);
            peer.smoothRight = target.right;
            peer.smoothUp    = target.up;
            peer.smoothFwd   = target.forward;
        } else {
            const float dx = predictedPos.x - peer.smoothPos.x;
            const float dy = predictedPos.y - peer.smoothPos.y;
            const float dz = predictedPos.z - peer.smoothPos.z;
            const float errSq = dx * dx + dy * dy + dz * dz;

            if (errSq > (20.0f * 20.0f)) {
                // Respawn / teleporte grande -> snap imediato
                peer.smoothPos   = predictedPos;
                peer.smoothQuat  = NormalizeQuat(target.quat);
                peer.smoothRight = target.right;
                peer.smoothUp    = target.up;
                peer.smoothFwd   = target.forward;
            } else {
                const float rate = std::max(6.0f, std::min(cfg.mpSmoothingRate, 60.0f));
                const float alpha = 1.0f - std::exp(-rate * dt);
                peer.smoothPos  = LerpVec3(peer.smoothPos, predictedPos, alpha);
                peer.smoothQuat = NlerpQuat(peer.smoothQuat, NormalizeQuat(target.quat), alpha);

                // Gram-Schmidt com sinal preservado da matriz D3D9 original
                const GameMemory::Vec3 f = NormalizeVec3(LerpVec3(peer.smoothFwd, target.forward, alpha), { 0.0f, 0.0f, 1.0f });
                const GameMemory::Vec3 uLerp = LerpVec3(peer.smoothUp, target.up, alpha);
                const float uf = DotVec3(uLerp, f);
                const GameMemory::Vec3 u = NormalizeVec3({ uLerp.x - f.x * uf, uLerp.y - f.y * uf, uLerp.z - f.z * uf }, { 0.0f, 1.0f, 0.0f });
                const GameMemory::Vec3 rLerp = LerpVec3(peer.smoothRight, target.right, alpha);
                GameMemory::Vec3 c = CrossVec3(u, f);
                if (DotVec3(c, rLerp) < 0.0f) {
                    c = { -c.x, -c.y, -c.z };
                }
                const GameMemory::Vec3 r = NormalizeVec3(c, { 1.0f, 0.0f, 0.0f });

                peer.smoothFwd   = f;
                peer.smoothUp    = u;
                peer.smoothRight = r;
            }
        }

        NetCarKinematics renderKin = target;
        renderKin.pos     = peer.smoothPos;
        renderKin.quat    = peer.smoothQuat;
        renderKin.right   = peer.smoothRight;
        renderKin.up      = peer.smoothUp;
        renderKin.forward = peer.smoothFwd;
        LeaveCriticalSection(&m_lock);

        ApplyHardPoseToVehicle(avatarVeh, renderKin);
        return true;
    }

    bool ApplyHostSharedBot(uintptr_t botVeh, int botIdx, float dt, DWORD now, const ModConfig& cfg) {
        if (botIdx < 0 || botIdx >= 3) return false;

        EnterCriticalSection(&m_lock);
        SharedBotRuntime& sb = m_remoteBots[botIdx];
        const bool active = sb.netCar.valid && (sb.lastRecvMs != 0) && ((now - sb.lastRecvMs) < 1500);
        if (!active) {
            LeaveCriticalSection(&m_lock);
            return false;
        }

        if (dt <= 0.0f || dt > 0.20f) dt = 0.016667f;
        const float ageSec = std::min(0.15f, std::max(0.0f, static_cast<float>(now - sb.lastRecvMs) * 0.001f));
        const GameMemory::Vec3 predictedPos{
            sb.netCar.pos.x + sb.netCar.linVel.x * ageSec,
            sb.netCar.pos.y + sb.netCar.linVel.y * ageSec,
            sb.netCar.pos.z + sb.netCar.linVel.z * ageSec
        };

        if (!sb.smoothInit || sb.boundVeh != botVeh) {
            sb.smoothInit  = true;
            sb.boundVeh    = botVeh;
            sb.smoothPos   = predictedPos;
            sb.smoothQuat  = NormalizeQuat(sb.netCar.quat);
            sb.smoothRight = sb.netCar.right;
            sb.smoothUp    = sb.netCar.up;
            sb.smoothFwd   = sb.netCar.forward;
        } else {
            const float dx = predictedPos.x - sb.smoothPos.x;
            const float dy = predictedPos.y - sb.smoothPos.y;
            const float dz = predictedPos.z - sb.smoothPos.z;
            if ((dx * dx + dy * dy + dz * dz) > (22.0f * 22.0f)) {
                sb.smoothPos   = predictedPos;
                sb.smoothQuat  = NormalizeQuat(sb.netCar.quat);
                sb.smoothRight = sb.netCar.right;
                sb.smoothUp    = sb.netCar.up;
                sb.smoothFwd   = sb.netCar.forward;
            } else {
                const float rate = std::max(6.0f, std::min(cfg.mpSmoothingRate, 60.0f));
                const float alpha = 1.0f - std::exp(-rate * dt);
                sb.smoothPos  = LerpVec3(sb.smoothPos, predictedPos, alpha);
                sb.smoothQuat = NlerpQuat(sb.smoothQuat, NormalizeQuat(sb.netCar.quat), alpha);

                const GameMemory::Vec3 f = NormalizeVec3(LerpVec3(sb.smoothFwd, sb.netCar.forward, alpha), { 0.0f, 0.0f, 1.0f });
                const GameMemory::Vec3 uLerp = LerpVec3(sb.smoothUp, sb.netCar.up, alpha);
                const float uf = DotVec3(uLerp, f);
                const GameMemory::Vec3 u = NormalizeVec3({ uLerp.x - f.x * uf, uLerp.y - f.y * uf, uLerp.z - f.z * uf }, { 0.0f, 1.0f, 0.0f });
                const GameMemory::Vec3 rLerp = LerpVec3(sb.smoothRight, sb.netCar.right, alpha);
                GameMemory::Vec3 c = CrossVec3(u, f);
                if (DotVec3(c, rLerp) < 0.0f) c = { -c.x, -c.y, -c.z };
                sb.smoothFwd   = f;
                sb.smoothUp    = u;
                sb.smoothRight = NormalizeVec3(c, { 1.0f, 0.0f, 0.0f });
            }
        }

        NetCarKinematics renderKin = sb.netCar;
        renderKin.pos     = sb.smoothPos;
        renderKin.quat    = sb.smoothQuat;
        renderKin.right   = sb.smoothRight;
        renderKin.up      = sb.smoothUp;
        renderKin.forward = sb.smoothFwd;
        LeaveCriticalSection(&m_lock);

        ApplyHardPoseToVehicle(botVeh, renderKin);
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
        if (inet_pton(AF_INET, s.c_str(), &ip) != 1) {
            return false;
        }
        if (ip.s_addr == 0 || ip.s_addr == INADDR_NONE) {
            return false;
        }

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
        m_localSlot = clampedSlot;
        m_audioAlertsEnabled = cfg.mpAudioAlerts;
        m_autoBroadcast = cfg.mpAutoDiscovery;
        m_defaultPort = defPort;
        m_staticTargets = configured;

        // Se nao sou o Host (Slot 2 ou 3) e HostIP foi preenchido, ja associa ao Slot 1
        if (clampedSlot != 1 && ParseEndpointString(cfg.mpHostIP, defPort, addr)) {
            m_peers[0].endpoint = addr;
            m_peers[0].hasEndpoint = true;
        }
        LeaveCriticalSection(&m_lock);

        std::printf(
            "[MP 3P] ATIVO! Voce = JOGADOR %d | Porta UDP Local = %u | IPs configurados = %zu | Broadcast Radmin/LAN = %s\n"
            "[MP 3P] Atalhos em corrida: F5 = Largada Sincronizada (3-2-1-JA!) | F4 = Segurar/Liberar Grid\n",
            clampedSlot,
            static_cast<unsigned int>(m_boundPort),
            configured.size(),
            cfg.mpAutoDiscovery ? "SIM" : "NAO"
        );
    }

    void FillKnownPeersLocked(NetStatePacket& pkt, DWORD now) {
        for (int i = 0; i < 3; ++i) {
            pkt.knownPeers[i].slot = static_cast<uint8_t>(i + 1);
            if (m_peers[i].hasEndpoint && m_peers[i].lastRecvMs != 0 && (now - m_peers[i].lastRecvMs) < 15000) {
                pkt.knownPeers[i].ipv4NetOrder = m_peers[i].endpoint.sin_addr.s_addr;
                pkt.knownPeers[i].portNetOrder = m_peers[i].endpoint.sin_port;
                pkt.knownPeers[i].active       = 1;
            }
        }
    }

    static bool SameEndpoint(const sockaddr_in& a, const sockaddr_in& b) {
        return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
    }

    void BroadcastPacketToPeers(const NetStatePacket& pkt, const ModConfig& cfg, bool allowSubnetBroadcast) {
        if (m_sock == INVALID_SOCKET) return;

        std::vector<sockaddr_in> targets;
        targets.reserve(8);

        EnterCriticalSection(&m_lock);
        const int localSlot = m_localSlot;
        for (int i = 0; i < 3; ++i) {
            if ((i + 1) == localSlot) continue;
            if (m_peers[i].hasEndpoint) {
                targets.push_back(m_peers[i].endpoint);
            }
        }
        for (const auto& st : m_staticTargets) {
            bool dup = false;
            for (const auto& t : targets) {
                if (SameEndpoint(t, st)) { dup = true; break; }
            }
            if (!dup) targets.push_back(st);
        }
        LeaveCriticalSection(&m_lock);

        for (const auto& dst : targets) {
            sendto(m_sock, reinterpret_cast<const char*>(&pkt), sizeof(pkt), 0,
                   reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
        }

        if (allowSubnetBroadcast && cfg.mpAutoDiscovery) {
            const uint16_t netPort = htons(static_cast<uint16_t>(cfg.mpPort));
            std::vector<uint32_t> bcastAddrs;
            bcastAddrs.push_back(INADDR_BROADCAST);

            // Envia broadcast dirigido em TODAS as interfaces IPv4 ativas (incluindo Radmin VPN 26.255.255.255!),
            // pois no Windows o 255.255.255.255 sozinho sai apenas pela placa Wi-Fi principal.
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
                    if (std::find(bcastAddrs.begin(), bcastAddrs.end(), directed) == bcastAddrs.end()) {
                        bcastAddrs.push_back(directed);
                    }
                }
            }

            for (uint32_t bIp : bcastAddrs) {
                sockaddr_in bcast{};
                bcast.sin_family = AF_INET;
                bcast.sin_addr.s_addr = bIp;
                bcast.sin_port = netPort;
                sendto(m_sock, reinterpret_cast<const char*>(&pkt), sizeof(pkt), 0,
                       reinterpret_cast<const sockaddr*>(&bcast), sizeof(bcast));
            }
        }
    }

    void SendMenuHeartbeat(DWORD now, const ModConfig& cfg) {
        NetStatePacket pkt{};
        pkt.magic        = kNetMagic;
        pkt.version      = kNetVersion;
        pkt.pktType      = PKT_STATE_HEARTBEAT;
        pkt.originSlot   = static_cast<uint8_t>(std::max(1, std::min(cfg.mpPlayerSlot, 3)));
        pkt.flags        = m_manualGateHold.load() ? PKT_FLAG_GATE_HOLD : 0;
        pkt.seq          = ++m_sendSeq;
        pkt.senderTickMs = now;
        pkt.cmdId        = m_localCmdId.load();

        EnterCriticalSection(&m_lock);
        FillKnownPeersLocked(pkt, now);
        LeaveCriticalSection(&m_lock);

        const bool doBcast = (now - m_lastBroadcastMs >= 1000);
        if (doBcast) m_lastBroadcastMs = now;
        BroadcastPacketToPeers(pkt, cfg, doBcast);
    }

    void TriggerSynchronizedCountdown(DWORD now, const ModConfig& cfg) {
        if (std::max(1, std::min(cfg.mpPlayerSlot, 3)) != 1) {
            std::printf("[MP 3P] Apenas o Host (Jogador 1) dispara a Largada Sincronizada (F5).\n");
            return;
        }
        const uint32_t newCmd = ++m_localCmdId;
        m_manualGateHold.store(false);
        m_countdownGoTickMs.store(now + 3000);
        m_lastAppliedCmdId.store(newCmd);

        std::printf("\n[MP 3P] >>> LARGADA SINCRONIZADA INICIADA (3... 2... 1... JA!) <<<\n");
        QueueAudioAlert(ALERT_COUNTDOWN_321);

        NetStatePacket pkt{};
        pkt.magic        = kNetMagic;
        pkt.version      = kNetVersion;
        pkt.pktType      = PKT_RACE_START_CMD;
        pkt.originSlot   = static_cast<uint8_t>(std::max(1, std::min(cfg.mpPlayerSlot, 3)));
        pkt.flags        = (m_lastRaceTickMs.load() != 0 && (now - m_lastRaceTickMs.load()) < 500) ? PKT_FLAG_IN_RACE : 0;
        pkt.seq          = ++m_sendSeq;
        pkt.senderTickMs = now;
        pkt.cmdId        = newCmd;
        pkt.countdownMs  = 3000;

        EnterCriticalSection(&m_lock);
        FillKnownPeersLocked(pkt, now);
        LeaveCriticalSection(&m_lock);

        // Dispara rajada redundante (5 pacotes imediatos) para garantir entrega instantanea via UDP
        for (int r = 0; r < 5; ++r) {
            BroadcastPacketToPeers(pkt, cfg, true);
        }
    }

    void ToggleGateHold(DWORD now, const ModConfig& cfg) {
        if (std::max(1, std::min(cfg.mpPlayerSlot, 3)) != 1) {
            std::printf("[MP 3P] Apenas o Host (Jogador 1) controla a espera no Grid (F4).\n");
            return;
        }
        const bool next = !m_manualGateHold.load();
        m_manualGateHold.store(next);
        m_countdownGoTickMs.store(0);
        const uint32_t newCmd = ++m_localCmdId;
        m_lastAppliedCmdId.store(newCmd);

        std::printf("[MP 3P] Espera no Grid de Largada: %s (F5 dispara largada 3-2-1-JA para todos!)\n",
            next ? "ATIVADA (aguardando amigos)" : "LIBERADA");
        if (next) QueueAudioAlert(ALERT_GATE_HOLD);

        SendMenuHeartbeat(now, cfg);
    }

    void QueueAudioAlert(AudioAlertType alert) {
        if (!m_audioAlertsEnabled) return;
        m_pendingAudio.store(static_cast<int>(alert));
    }

    void PrintConnectionStatusIfChanged(DWORD now) {
        char summary[256]{};
        EnterCriticalSection(&m_lock);
        const int me = m_localSlot;
        char slotStr[3][64]{};
        for (int i = 0; i < 3; ++i) {
            if ((i + 1) == me) {
                const bool inRace = (m_lastRaceTickMs.load() != 0) && ((now - m_lastRaceTickMs.load()) < 500);
                std::snprintf(slotStr[i], sizeof(slotStr[i]), "J%d=VOCE(%s)", i + 1, inRace ? "Corrida" : "Menu");
            } else {
                const auto& p = m_peers[i];
                if (p.lastRecvMs != 0 && (now - p.lastRecvMs) < 3500) {
                    std::snprintf(slotStr[i], sizeof(slotStr[i]), "J%d=ONLINE(%s, %ums)",
                        i + 1, p.inRace ? "Corrida" : "Menu", static_cast<unsigned int>(now - p.lastRecvMs));
                } else {
                    std::snprintf(slotStr[i], sizeof(slotStr[i]), "J%d=aguardando", i + 1);
                }
            }
        }
        LeaveCriticalSection(&m_lock);

        std::snprintf(summary, sizeof(summary), "[MP 3P Sala] %s | %s | %s", slotStr[0], slotStr[1], slotStr[2]);
        // Imprime quando mudar o estado (online/menu/corrida), ignorando apenas variacao de ms
        char stateKey[160]{};
        EnterCriticalSection(&m_lock);
        std::snprintf(stateKey, sizeof(stateKey), "%d:%d:%d:%d:%d",
            me,
            (m_peers[0].lastRecvMs != 0 && (now - m_peers[0].lastRecvMs) < 3500) ? (m_peers[0].inRace ? 2 : 1) : 0,
            (m_peers[1].lastRecvMs != 0 && (now - m_peers[1].lastRecvMs) < 3500) ? (m_peers[1].inRace ? 2 : 1) : 0,
            (m_peers[2].lastRecvMs != 0 && (now - m_peers[2].lastRecvMs) < 3500) ? (m_peers[2].inRace ? 2 : 1) : 0,
            ((m_lastRaceTickMs.load() != 0) && ((now - m_lastRaceTickMs.load()) < 500)) ? 1 : 0);
        LeaveCriticalSection(&m_lock);

        if (m_lastStatusKey != stateKey) {
            m_lastStatusKey = stateKey;
            std::printf("%s\n", summary);
        }
    }

    static DWORD WINAPI AudioThreadEntry(LPVOID param) {
        auto* self = static_cast<MultiplayerManager*>(param);
        while (self->m_running.load()) {
            const int ev = self->m_pendingAudio.exchange(ALERT_NONE);
            if (ev == ALERT_PEER_CONNECTED) {
                Beep(660, 90);
                Beep(880, 120);
            } else if (ev == ALERT_GATE_HOLD) {
                Beep(440, 110);
            } else if (ev == ALERT_COUNTDOWN_321) {
                // 3... 2... 1... JA! sincronizado com os 3000ms de contagem
                Beep(523, 140);
                Sleep(860);
                if (!self->m_running.load()) break;
                Beep(523, 140);
                Sleep(860);
                if (!self->m_running.load()) break;
                Beep(523, 140);
                Sleep(860);
                if (!self->m_running.load()) break;
                Beep(1046, 320);
            } else {
                Sleep(40);
            }
        }
        return 0;
    }

    static DWORD WINAPI NetThreadEntry(LPVOID param) {
        auto* self = static_cast<MultiplayerManager*>(param);
        self->NetReceiveLoop();
        return 0;
    }

    void NetReceiveLoop() {
        while (m_running.load()) {
            if (m_sock == INVALID_SOCKET) {
                Sleep(20);
                continue;
            }

            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(m_sock, &readSet);
            timeval tv{};
            tv.tv_sec  = 0;
            tv.tv_usec = 8000; // 8ms max wait -> baixissima latencia e ~0% CPU

            const int ready = select(0, &readSet, nullptr, nullptr, &tv);
            if (ready <= 0) continue;

            for (int burst = 0; burst < 32; ++burst) {
                NetStatePacket pkt{};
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
                if (got <= 0) break;
                if (got != sizeof(NetStatePacket)) continue;
                if (pkt.magic != kNetMagic || pkt.version != kNetVersion) continue;
                if (pkt.originSlot < 1 || pkt.originSlot > 3) continue;

                ProcessIncomingPacket(pkt, senderAddr);
            }
        }
    }

    void ProcessIncomingPacket(const NetStatePacket& pkt, const sockaddr_in& senderAddr) {
        const DWORD now = GetTickCount();
        bool newlyConnected = false;
        int connectedSlot = 0;
        char ipStr[INET_ADDRSTRLEN]{};

        sockaddr_in relayTarget{};
        bool shouldRelay = false;

        EnterCriticalSection(&m_lock);
        const int localSlot = m_localSlot;
        if (pkt.originSlot == static_cast<uint8_t>(localSlot)) {
            LeaveCriticalSection(&m_lock);
            return; // Ignora nosso proprio broadcast
        }

        const int idx = static_cast<int>(pkt.originSlot) - 1;
        RemotePeerRuntime& peer = m_peers[idx];

        // Descarta pacotes duplicados (ex.: chegou direto via P2P e depois via Relay do Host) ou fora de ordem
        if (peer.lastRecvMs != 0 && (now - peer.lastRecvMs) < 3000) {
            const int32_t seqDiff = static_cast<int32_t>(pkt.seq - peer.lastSeq);
            if (seqDiff <= 0) {
                // Ainda assim, se veio direto (!RELAYED), atualiza o endpoint direto do amigo!
                if ((pkt.flags & PKT_FLAG_RELAYED) == 0) {
                    peer.endpoint = senderAddr;
                    peer.hasEndpoint = true;
                }
                LeaveCriticalSection(&m_lock);
                return;
            }
        } else {
            newlyConnected = true;
            connectedSlot = static_cast<int>(pkt.originSlot);
            inet_ntop(AF_INET, &senderAddr.sin_addr, ipStr, sizeof(ipStr));
        }

        peer.lastSeq    = pkt.seq;
        peer.lastRecvMs = now;
        if ((pkt.flags & PKT_FLAG_RELAYED) == 0) {
            peer.endpoint    = senderAddr;
            peer.hasEndpoint = true;
        }

        const bool pktInRace = (pkt.flags & PKT_FLAG_IN_RACE) != 0;
        peer.inRace = pktInRace;
        if (pktInRace && pkt.playerCar.valid && IsFiniteVec3(pkt.playerCar.pos)) {
            peer.lastInRaceMs = now;
            peer.netCar       = pkt.playerCar;
        }

        // Aprende endpoints de outros amigos apresentados pelo Host (Peer Exchange automatico!)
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

        // Se o pacote veio do Host (Slot 1) com os 3 bots restantes sincronizados:
        if (pkt.originSlot == 1 && (pkt.flags & PKT_FLAG_HAS_BOTS) != 0) {
            for (int b = 0; b < 3; ++b) {
                if (pkt.sharedBots[b].valid && IsFiniteVec3(pkt.sharedBots[b].pos)) {
                    m_remoteBots[b].netCar     = pkt.sharedBots[b];
                    m_remoteBots[b].lastRecvMs = now;
                }
            }
        }

        // Se eu sou o Host (Slot 1) e recebi pacote direto de J2 ou J3, faz Relay imediato para o outro amigo!
        if (localSlot == 1 && (pkt.flags & PKT_FLAG_RELAYED) == 0) {
            const int otherSlot = (pkt.originSlot == 2) ? 3 : 2;
            const int otherIdx  = otherSlot - 1;
            if (m_peers[otherIdx].hasEndpoint && m_peers[otherIdx].lastRecvMs != 0
                && (now - m_peers[otherIdx].lastRecvMs) < 10000) {
                relayTarget = m_peers[otherIdx].endpoint;
                shouldRelay = true;
            }
        }
        LeaveCriticalSection(&m_lock);

        if (shouldRelay && m_sock != INVALID_SOCKET) {
            NetStatePacket relayed = pkt;
            relayed.flags |= PKT_FLAG_RELAYED;
            sendto(m_sock, reinterpret_cast<const char*>(&relayed), sizeof(relayed), 0,
                   reinterpret_cast<const sockaddr*>(&relayTarget), sizeof(relayTarget));
        }

        if (newlyConnected) {
            std::printf("\n[MP 3P] >>> JOGADOR %d CONECTADO (%s)! <<<\n", connectedSlot, ipStr);
            QueueAudioAlert(ALERT_PEER_CONNECTED);
        }

        // Comandos sincronizados de Largada (vindos do Host Slot 1, ou de qualquer peer se ainda nao aplicado)
        if (pkt.cmdId != 0 && pkt.cmdId != m_lastAppliedCmdId.load() && pkt.originSlot == 1) {
            m_lastAppliedCmdId.store(pkt.cmdId);
            if (pkt.pktType == PKT_RACE_START_CMD && pkt.countdownMs > 0) {
                m_manualGateHold.store(false);
                m_countdownGoTickMs.store(now + pkt.countdownMs);
                std::printf("\n[MP 3P] >>> HOST DISPAROU LARGADA SINCRONIZADA (%u ms)! <<<\n",
                    static_cast<unsigned int>(pkt.countdownMs));
                QueueAudioAlert(ALERT_COUNTDOWN_321);
            } else {
                const bool hold = (pkt.flags & PKT_FLAG_GATE_HOLD) != 0;
                m_manualGateHold.store(hold);
                if (!hold) m_countdownGoTickMs.store(0);
                std::printf("[MP 3P] Host alterou espera na largada: %s\n", hold ? "AGUARDANDO" : "LIBERADO");
                if (hold) QueueAudioAlert(ALERT_GATE_HOLD);
            }
        }
    }

    CRITICAL_SECTION           m_lock{};
    SOCKET                     m_sock        = INVALID_SOCKET;
    HANDLE                     m_netThread   = nullptr;
    HANDLE                     m_audioThread = nullptr;
    std::atomic<bool>          m_running{ false };
    bool                       m_wsaInit     = false;
    uint16_t                   m_boundPort   = 0;
    uint16_t                   m_defaultPort = 27888;
    int                        m_localSlot   = 1;
    bool                       m_audioAlertsEnabled = true;
    bool                       m_autoBroadcast      = true;

    std::vector<sockaddr_in>   m_staticTargets;
    RemotePeerRuntime          m_peers[3]{};
    SharedBotRuntime           m_remoteBots[3]{};
    NetCarKinematics           m_localSharedBots[3]{};
    RaceRoster                 m_roster{};

    uint32_t                   m_sendSeq             = 0;
    DWORD                      m_lastRacePacketSentMs= 0;
    DWORD                      m_lastHeartbeatSentMs = 0;
    DWORD                      m_lastBroadcastMs     = 0;
    DWORD                      m_lastStatusPrintMs   = 0;
    std::string                m_lastStatusKey;

    std::atomic<DWORD>         m_lastRaceTickMs{ 0 };
    std::atomic<bool>          m_manualGateHold{ false };
    std::atomic<DWORD>         m_countdownGoTickMs{ 0 };
    std::atomic<uint32_t>      m_localCmdId{ 0 };
    std::atomic<uint32_t>      m_lastAppliedCmdId{ 0 };
    std::atomic<int>           m_pendingAudio{ ALERT_NONE };

    bool                       m_prevSyncKey = false;
    bool                       m_prevHoldKey = false;
};

} // namespace Multiplayer
