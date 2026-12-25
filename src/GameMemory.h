#pragma once

#include <Windows.h>
#include <cstdint>
#include <cstdio>
#include "PatternScanner.h"

namespace GameMemory {

// ============================================================================
//  ENDERECOS E OFFSETS DO JOGO (HOT.exe - 32-bit / x86, ImageBase 0x00400000)
//  Valores confirmados via disassembly estatico (dumpbin.exe).
//  Campos ainda pendentes permanecem em 0x0 e sao ignorados com seguranca.
// ============================================================================

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

namespace Addresses {
    inline uintptr_t ModuleBase        = 0x0;

    // Funcoes alvo para MinHook (confirmadas em HOT.exe, base 0x00400000)
    // void __thiscall Vehicle_UpdateSubsystems(Vehicle* this)  -- usa g_deltaTime global
    inline uintptr_t UpdatePhysics        = 0x00458580; // vtable + 0x18
    inline uintptr_t SyncPhysicsAndWheels = 0x0063DDF0; // uint8_t __thiscall(void* veh), vtable + 0x20 (chassis + 4 rodas)
    inline uintptr_t UpdateBoostVFunc     = 0x004321A0; // VTable @ 0x008A015C
    inline uintptr_t HudBoostBarUpdate    = 0x004508B0; // void __thiscall GSHUD_HOTBAR::Update(void* this) - barra superior direita!
    inline uintptr_t StopBoost            = 0x00474080; // ecx = &vehicle + 0x1308
    inline uintptr_t ExtendBoost          = 0x00474600; // ecx = &vehicle + 0x1308
    inline uintptr_t NpActorVTable        = 0x008D3424; // PhysX 2.4 NxActor (NpActor) vtable
    inline uintptr_t ReadAIParams         = 0x0066A490; // void __thiscall AIParams::ReadScript(void* this, void* parser)
    inline uintptr_t ReadCatchupParams    = 0x004C2690; // void __thiscall CatchupParams::ReadScript(void* this, void* parser)
    inline uintptr_t AIUpdate             = 0x0;        // Nao necessario; IA ajustada via ReadAIParams/ReadCatchupParams

    // Selecao deterministica de carros, pinturas e grid (v4.0)
    inline uintptr_t SetupTournamentRacers = 0x00437A40; // void __thiscall(void* this, uintptr_t lineupStruct), ret 4
    inline uintptr_t SetupSingleRaceRacers = 0x00437BB0; // void __thiscall(void* this, uintptr_t lineupStruct, uintptr_t outPairs, int skin1Based), ret 0xC
    inline uintptr_t SetSelectedCarId      = 0x0041EDE0; // void __thiscall(void* this, int fieldIdx, int carDefId, int playerIdx), ret 0xC
    inline uintptr_t GetVehicleDefById     = 0x00422550; // void* __cdecl(int carDefId)
    inline uintptr_t RacerDescSetVehDef    = 0x00433420; // void __thiscall(void* racerDesc, void* vehDef, int slot), ret 8
    inline uintptr_t RacerDescFinalize     = 0x00433440; // void __thiscall(void* racerDesc), ret

    // Sincronizacao exata do "GO!" nativo e cronometro de corrida (v4.0)
    inline uintptr_t UpdateRaceTimer       = 0x004AB540; // int __thiscall(void* raceState), ret

    // Armas / Poderzinhos em tempo real (PvP, v4.0)
    inline uintptr_t ApplyWeaponHit        = 0x00457C70; // void __thiscall(void* victimVeh, const void* hitParams), ret 4
    inline uintptr_t EventSetObject        = 0x005A0460; // void __thiscall(void* evt, const char* key, void* obj, int flag)
    inline uintptr_t PlayerHitConfirm      = 0x0044D300; // void __thiscall(void* mgr, int soundOrHudId, int arg)

    // Overlay de nomes acima dos carros (sem hookar vtable do d3d9.dll!)
    inline uintptr_t RendererPreEndScene   = 0x0054B7D0; // void __thiscall(void* renderer, int arg), ret 4

    // Desbloqueio Total (Carros, Pinturas, Zonas, Pistas, Arenas e 781 Rodas de Fogo)
    inline uintptr_t MasterUnlockFlag     = 0x00953D70; // uint8_t (1 = libera todas as zonas, pistas, modos e carro supremo)
    inline uintptr_t GetTotalFlameWheels  = 0x0045B390; // int __thiscall GetTotalFlameWheels(void* this, int arg) -> ret 4
    inline uintptr_t FlameRewardIsLocked  = 0x004384F0; // bool __thiscall FlameReward::IsLocked(void* this) -> ret
    inline uintptr_t IsProfileItemUnlocked= 0x00422B20; // int __cdecl IsProfileItemUnlocked(int itemId) -> ret
    inline uintptr_t ItemDefIsLockedPatch = 0x00460460; // 8A 41 60 C3 (mov al,[ecx+60h]; ret) -> 32 C0 C3 90 (xor al,al; ret)

    // Globais
    inline uintptr_t GlobalDeltaTime        = 0x00960B14; // float dt
    inline uintptr_t GlobalRacersArray      = 0x00953C90; // uintptr_t[6] (racer + 0x10 = Vehicle*)
    inline uintptr_t SingleRaceCarSelectBase= 0x00954DE0; // *(int32_t*)(base + 0x124) = CarId 2500..2529 (0x9C4..0x9E1)
    inline uintptr_t SelectedSkinGlobal     = 0x00953BD0; // int32_t (1..4)
    inline uintptr_t ProfileMgrGlobal       = 0x00953D80; // vtable[0x18/4]() -> +0x3C = int32_t skin 1..4
    inline uintptr_t GlobalRaceStatePtr     = 0x0095A090; // rs: *(int32_t*)(rs + 0x08A4) == 2 quando GO!; *(float*)(rs + 0x08AC) = timer interno
    inline uintptr_t GlobalRaceElapsedTime  = 0x0095A094; // float tempo de corrida decorrido
    inline uintptr_t GlobalRendererPtr      = 0x0095BB64; // +0x04 viewMat[16], +0xB8 IDirect3DDevice9*, +0x304 projMat[16]

    // Ponteiros globais de gerenciador de veiculos (aguardando mapeamento)
    inline uintptr_t PlayerVehiclePtr  = 0x0;
    inline uintptr_t VehicleListPtr    = 0x0;
    inline uintptr_t VehicleCount      = 0x0;
}

namespace Patterns {
    inline constexpr const char* UpdatePhysics = "";
    inline constexpr const char* AIUpdate      = "";
}

namespace VehicleOffsets {
    // Matriz 4x4 D3DXMATRIX confirmada em vehicle + 0x10
    inline constexpr uintptr_t RightVec           = 0x10; // Vec3 (0x10..0x1B)
    inline constexpr uintptr_t UpVec              = 0x20; // Vec3 (0x20..0x2B) - verificado em 0x0045782B
    inline constexpr uintptr_t ForwardVec         = 0x30; // Vec3 (0x30..0x3B)
    inline constexpr uintptr_t Position           = 0x40; // Vec3 (0x40..0x4B) - verificado em 0x004550B7
    inline constexpr uintptr_t NxActorPtr         = 0x00D0; // PhysX 2.4 NxActor* (confirmado ao vivo!)

    // Sub-objetos e velocidade
    inline constexpr uintptr_t RealSpeed          = 0x01AC; // float velocidade real (lida em 0x004586A0 / 0x0066BD20)
    inline constexpr uintptr_t PhysicsController  = 0x0810; // PhysicsVehicle*
    inline constexpr uintptr_t SpeedScalar        = 0x0844; // float throttle/aceleracao (0.0 ou 1.0)
    inline constexpr uintptr_t DriverController   = 0x1218; // usado em 0x00454130

    // Boost / Supercharge (verificados em 0x004321A4..0x004321DB e 0x004ABE4F)
    inline constexpr uintptr_t BoostController    = 0x1308; // struct BoostController
    inline constexpr uintptr_t Supercharge        = 0x1318; // float timer de boost (0.00 -> 2.02+)
    inline constexpr uintptr_t SuperchargeMax     = 0x0;    // usa 100.0f / calibrar com telemetria
    inline constexpr uintptr_t SuperchargeActive  = 0x1328; // uint8_t "Boosting" (0x004ABE4F)
    inline constexpr uintptr_t BoostBarController = 0x1348; // atualizado por 0x004BF590

    // Offsets dentro de PhysicsVehicle ([vehicle + 0x0810])
    inline constexpr uintptr_t PhysOwnerVehicle   = 0x0058; // Vehicle* (confirmado em 0x0066B058 / 0x0066BD1D)
    inline constexpr uintptr_t PhysGroundFlag     = 0x02AC; // uint32_t superficie/solo (0x00457805)
    inline constexpr uintptr_t PhysGroundState    = 0x02B0; // int32_t estado de contato/rampa (0x0066BC44)
    inline constexpr uintptr_t PhysGroundTimer    = 0x02B4; // float (0x0066BC58)
    inline constexpr uintptr_t PhysBoostFlag      = 0x02D4; // uint8_t (escrito em 0x0047408D / 0x0047465A)
    inline constexpr uintptr_t PhysParam308       = 0x0308; // float (0x0066BD10)
    inline constexpr uintptr_t PhysParam30C       = 0x030C; // float (0x0066BD68)
    inline constexpr uintptr_t PhysParam314       = 0x0314; // float (0x0066BD6E)
    inline constexpr uintptr_t PhysLocalVec       = 0x0344; // Vec3 normalizado (multiplicado por matriz em 0x0045799F)

    // Pendentes de confirmacao / confirmados em runtime
    inline constexpr uintptr_t Velocity           = 0x026C; // Vec3 (0x26C, 0x270, 0x274) - dot(Forward, Vel) em 0x0066D8FE!
    inline constexpr uintptr_t AngularVelocity    = 0x0;    // Aguardando confirmacao
    inline constexpr uintptr_t OnGround           = 0x0;    // Lido via PhysicsController + 0x2AC (0 = chao, >0 = ar)
    inline constexpr uintptr_t SteeringInput      = 0x0;
    inline constexpr uintptr_t ThrottleInput      = 0x0;
    inline constexpr uintptr_t GripFactor         = 0x0;
    inline constexpr uintptr_t AccelFactor        = 0x0;
    inline constexpr uintptr_t TopSpeedFactor     = 0x0;

    // Parametros de IA
    inline constexpr uintptr_t IsPlayer           = 0x0;
    inline constexpr uintptr_t RubberBandFactor   = 0x0;
    inline constexpr uintptr_t AILateralOffset    = 0x0;
    inline constexpr uintptr_t AIBoostRequest     = 0x0;
    inline constexpr uintptr_t AIWeaponRequest    = 0x0;
}

// ============================================================================
//  GUARDS E LEITURA/ESCRITA SEGURA
// ============================================================================

inline bool IsValidAddress(uintptr_t addr) {
    return addr >= 0x10000;
}

inline bool IsValidOffset(uintptr_t offset) {
    return offset != 0x0;
}

template <typename T>
inline bool SafeRead(uintptr_t baseAddr, uintptr_t offset, T& outValue) {
    if (!IsValidAddress(baseAddr) || !IsValidOffset(offset)) {
        return false;
    }
    const uintptr_t target = baseAddr + offset;
    __try {
        outValue = *reinterpret_cast<const T*>(target);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <typename T>
inline bool SafeWrite(uintptr_t baseAddr, uintptr_t offset, const T& value) {
    if (!IsValidAddress(baseAddr) || !IsValidOffset(offset)) {
        return false;
    }
    const uintptr_t target = baseAddr + offset;
    __try {
        *reinterpret_cast<T*>(target) = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <typename T>
inline bool SafeReadAbsolute(uintptr_t absAddr, T& outValue) {
    if (!IsValidAddress(absAddr)) {
        return false;
    }
    __try {
        outValue = *reinterpret_cast<const T*>(absAddr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ============================================================================
//  RESOLUCAO DE ENDERECOS (MODULO BASE + AOB SCAN OPCIONAL)
// ============================================================================

inline void ResolveAddresses() {
    HMODULE mainMod = GetModuleHandleA(nullptr);
    Addresses::ModuleBase = reinterpret_cast<uintptr_t>(mainMod);

    if (Addresses::UpdatePhysics == 0x0 && Patterns::UpdatePhysics[0] != '\0') {
        Addresses::UpdatePhysics = PatternScanner::FindPattern(Patterns::UpdatePhysics, mainMod);
    }

    if (Addresses::AIUpdate == 0x0 && Patterns::AIUpdate[0] != '\0') {
        Addresses::AIUpdate = PatternScanner::FindPattern(Patterns::AIUpdate, mainMod);
    }

    std::printf("[Memory] ModuleBase    = 0x%08X\n", static_cast<unsigned int>(Addresses::ModuleBase));
    std::printf("[Memory] UpdatePhysics = 0x%08X %s\n",
        static_cast<unsigned int>(Addresses::UpdatePhysics),
        IsValidAddress(Addresses::UpdatePhysics) ? "[OK - Vehicle::UpdateSubsystems]" : "[AGUARDANDO OFFSET]");
    std::printf("[Memory] Supercharge   = +0x%04X (float) | Boosting = +0x%04X (uint8)\n",
        static_cast<unsigned int>(VehicleOffsets::Supercharge),
        static_cast<unsigned int>(VehicleOffsets::SuperchargeActive));
    std::printf("[Memory] Position      = +0x%04X (Vec3)  | UpVec    = +0x%04X (Vec3)\n",
        static_cast<unsigned int>(VehicleOffsets::Position),
        static_cast<unsigned int>(VehicleOffsets::UpVec));
    std::printf("[Memory] AIUpdate      = 0x%08X %s\n",
        static_cast<unsigned int>(Addresses::AIUpdate),
        IsValidAddress(Addresses::AIUpdate) ? "[OK]" : "[AGUARDANDO OFFSET]");
}

// ============================================================================
//  CAMADA DESACOPLADA DE ESTADO DO VEICULO (PRONTA PARA MULTIPLAYER UDP/ENet)
// ============================================================================

struct VehicleState {
    Vec3  position{};
    Vec3  velocity{};
    Vec3  angularVelocity{};
    Vec3  forward{ 0.0f, 0.0f, 1.0f };
    Vec3  right{ 1.0f, 0.0f, 0.0f };
    Vec3  up{ 0.0f, 1.0f, 0.0f };
    bool  onGround          = true;
    float supercharge       = 0.0f;
    float superchargeMax    = 100.0f;
    bool  superchargeActive = false;
    float steeringInput     = 0.0f;
    float throttleInput     = 0.0f;
    bool  isPlayer          = false;

    bool hasPosition          = false;
    bool hasVelocity          = false;
    bool hasAngularVelocity   = false;
    bool hasOnGround          = false;
    bool hasSupercharge       = false;
    bool hasSuperchargeActive = false;
};

class VehicleAccessor {
public:
    static uintptr_t GetPlayerVehicle() {
        uintptr_t ptr = 0x0;
        if (!SafeReadAbsolute<uintptr_t>(Addresses::PlayerVehiclePtr, ptr)) {
            return 0x0;
        }
        return IsValidAddress(ptr) ? ptr : 0x0;
    }

    static int GetVehicleCount() {
        int count = 0;
        if (!SafeReadAbsolute<int>(Addresses::VehicleCount, count)) {
            return 0;
        }
        if (count < 0 || count > 32) {
            return 0;
        }
        return count;
    }

    static uintptr_t GetVehicleByIndex(int index) {
        if (index < 0 || index >= GetVehicleCount()) {
            return 0x0;
        }
        uintptr_t listBase = 0x0;
        if (!SafeReadAbsolute<uintptr_t>(Addresses::VehicleListPtr, listBase) || !IsValidAddress(listBase)) {
            return 0x0;
        }
        uintptr_t vehiclePtr = 0x0;
        if (!SafeReadAbsolute<uintptr_t>(listBase + static_cast<uintptr_t>(index) * sizeof(uintptr_t), vehiclePtr)) {
            return 0x0;
        }
        return IsValidAddress(vehiclePtr) ? vehiclePtr : 0x0;
    }

    static VehicleState ReadVehicleState(uintptr_t vehiclePtr) {
        VehicleState st{};
        if (!IsValidAddress(vehiclePtr)) {
            return st;
        }

        st.hasPosition        = SafeRead<Vec3>(vehiclePtr, VehicleOffsets::Position, st.position);
        st.hasVelocity        = SafeRead<Vec3>(vehiclePtr, VehicleOffsets::Velocity, st.velocity);
        st.hasAngularVelocity = SafeRead<Vec3>(vehiclePtr, VehicleOffsets::AngularVelocity, st.angularVelocity);

        SafeRead<Vec3>(vehiclePtr, VehicleOffsets::ForwardVec, st.forward);
        SafeRead<Vec3>(vehiclePtr, VehicleOffsets::RightVec, st.right);
        SafeRead<Vec3>(vehiclePtr, VehicleOffsets::UpVec, st.up);

        uint8_t groundByte = 1;
        uintptr_t physPtr = 0x0;
        uint32_t physGround = 0;
        if (SafeRead<uintptr_t>(vehiclePtr, VehicleOffsets::PhysicsController, physPtr)
            && IsValidAddress(physPtr)
            && SafeRead<uint32_t>(physPtr, VehicleOffsets::PhysGroundFlag, physGround)) {
            st.hasOnGround = true;
            st.onGround = (physGround == 0);
        } else {
            st.hasOnGround = SafeRead<uint8_t>(vehiclePtr, VehicleOffsets::OnGround, groundByte);
            if (st.hasOnGround) {
                st.onGround = (groundByte != 0);
            }
        }

        st.hasSupercharge = SafeRead<float>(vehiclePtr, VehicleOffsets::Supercharge, st.supercharge);
        float maxSc = 100.0f;
        if (SafeRead<float>(vehiclePtr, VehicleOffsets::SuperchargeMax, maxSc) && maxSc > 0.01f) {
            st.superchargeMax = maxSc;
        }

        uint8_t scActiveByte = 0;
        st.hasSuperchargeActive = SafeRead<uint8_t>(vehiclePtr, VehicleOffsets::SuperchargeActive, scActiveByte);
        if (st.hasSuperchargeActive) {
            st.superchargeActive = (scActiveByte != 0);
        }

        SafeRead<float>(vehiclePtr, VehicleOffsets::SteeringInput, st.steeringInput);
        SafeRead<float>(vehiclePtr, VehicleOffsets::ThrottleInput, st.throttleInput);

        uint8_t isPlayerByte = 0;
        if (SafeRead<uint8_t>(vehiclePtr, VehicleOffsets::IsPlayer, isPlayerByte)) {
            st.isPlayer = (isPlayerByte != 0);
        } else {
            uintptr_t playerPtr = GetPlayerVehicle();
            st.isPlayer = (playerPtr != 0x0 && playerPtr == vehiclePtr);
        }

        return st;
    }

    static void WriteKinematicState(uintptr_t vehiclePtr, const VehicleState& st, bool writePosition = false) {
        if (!IsValidAddress(vehiclePtr)) {
            return;
        }
        if (writePosition && st.hasPosition) {
            SafeWrite<Vec3>(vehiclePtr, VehicleOffsets::Position, st.position);
        }
        if (st.hasVelocity) {
            SafeWrite<Vec3>(vehiclePtr, VehicleOffsets::Velocity, st.velocity);
        }
        if (st.hasAngularVelocity) {
            SafeWrite<Vec3>(vehiclePtr, VehicleOffsets::AngularVelocity, st.angularVelocity);
        }
        if (st.hasSupercharge) {
            SafeWrite<float>(vehiclePtr, VehicleOffsets::Supercharge, st.supercharge);
        }
    }
};

} // namespace GameMemory
