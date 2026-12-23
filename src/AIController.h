#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "Config.h"
#include "GameMemory.h"

namespace AI {

// ============================================================================
//  PERFIS ESTRATEGICOS DE OPONENTES
// ============================================================================

enum class AIProfile : uint8_t {
    OptimalApex   = 0, // Segue o melhor tracado da pista (sempre garantido em parte do grid)
    AggressiveCut = 1, // Fecha curvas por dentro e disputa espaco agressivamente
    WideMomentum  = 2, // Abre entradas de curva para manter velocidade de saida
    Opportunist   = 3  // Economiza boost/armas para retas e ultrapassagens
};

struct ProfileParams {
    float preferredLateralOffset = 0.0f; // 0 = tracado ideal; negativo = interno; positivo = externo
    float boostThresholdBias     = 0.0f;
    float weaponThresholdBias    = 0.0f;
    float aggression             = 1.0f;
};

inline const char* ProfileName(AIProfile p) {
    switch (p) {
        case AIProfile::OptimalApex:   return "OptimalApex";
        case AIProfile::AggressiveCut: return "AggressiveCut";
        case AIProfile::WideMomentum:  return "WideMomentum";
        case AIProfile::Opportunist:   return "Opportunist";
    }
    return "OptimalApex";
}

inline ProfileParams GetProfileParams(AIProfile p, float aggressionScale) {
    ProfileParams out{};
    switch (p) {
        case AIProfile::OptimalApex:
            out.preferredLateralOffset = 0.00f;
            out.boostThresholdBias     = -0.05f;
            out.weaponThresholdBias    =  0.00f;
            out.aggression             =  0.90f * aggressionScale;
            break;
        case AIProfile::AggressiveCut:
            out.preferredLateralOffset = -0.35f;
            out.boostThresholdBias     = -0.10f;
            out.weaponThresholdBias    = -0.12f;
            out.aggression             =  1.25f * aggressionScale;
            break;
        case AIProfile::WideMomentum:
            out.preferredLateralOffset =  0.30f;
            out.boostThresholdBias     =  0.05f;
            out.weaponThresholdBias    =  0.08f;
            out.aggression             =  0.85f * aggressionScale;
            break;
        case AIProfile::Opportunist:
            out.preferredLateralOffset =  0.12f;
            out.boostThresholdBias     =  0.12f;
            out.weaponThresholdBias    = -0.05f;
            out.aggression             =  1.05f * aggressionScale;
            break;
    }
    return out;
}

// ============================================================================
//  CONTROLADOR DE IA ESTRATEGICA
// ============================================================================

class AIController {
public:
    // Garante que sempre existam bots configurados em OptimalApex (melhor tracado)
    static AIProfile AssignProfile(int botIndex, int totalBots, const ModConfig& cfg) {
        if (botIndex < 0) botIndex = 0;
        if (totalBots < 1) totalBots = 1;

        if (cfg.alwaysEnsureOptimalApex) {
            const int minApexBots = std::max(
                1,
                static_cast<int>(std::ceil(static_cast<float>(totalBots) * cfg.optimalApexMinRatio))
            );
            if (botIndex < minApexBots) {
                return AIProfile::OptimalApex;
            }
        }

        // Distribui os demais bots entre os perfis estrategicos
        switch (botIndex % 4) {
            case 0:  return AIProfile::OptimalApex;
            case 1:  return AIProfile::AggressiveCut;
            case 2:  return AIProfile::WideMomentum;
            default: return AIProfile::Opportunist;
        }
    }

    void OnUpdateAI(uintptr_t vehiclePtr, int botIndex, int totalBots, float dt, const ModConfig& cfg) {
        if (!cfg.aiEnabled || !GameMemory::IsValidAddress(vehiclePtr)) {
            return;
        }
        (void)dt;

        const GameMemory::VehicleState st = GameMemory::VehicleAccessor::ReadVehicleState(vehiclePtr);
        if (st.isPlayer) {
            return;
        }

        const AIProfile profile = AssignProfile(botIndex, totalBots, cfg);
        const ProfileParams params = GetProfileParams(profile, cfg.aggressionScale);

        // 1) Reducao de rubber-banding artificial
        if (cfg.reduceRubberBanding) {
            float rb = 1.0f;
            if (GameMemory::SafeRead<float>(vehiclePtr, GameMemory::VehicleOffsets::RubberBandFactor, rb)) {
                const float clampedScale = std::max(0.0f, std::min(cfg.rubberBandScale, 1.0f));
                const float newRb = 1.0f + (rb - 1.0f) * clampedScale;
                GameMemory::SafeWrite<float>(vehiclePtr, GameMemory::VehicleOffsets::RubberBandFactor, newRb);
            }
        }

        // 2) Variacao de tracado conforme o perfil (OptimalApex mantem 0.0 = linha ideal)
        if (GameMemory::IsValidOffset(GameMemory::VehicleOffsets::AILateralOffset)) {
            GameMemory::SafeWrite<float>(
                vehiclePtr,
                GameMemory::VehicleOffsets::AILateralOffset,
                params.preferredLateralOffset
            );
        }

        // 3) Decisao mais inteligente de Boost: prioriza retas (estercamento baixo) e solo firme
        if (GameMemory::IsValidOffset(GameMemory::VehicleOffsets::AIBoostRequest) && st.hasSupercharge) {
            const float chargeRatio = (st.superchargeMax > 0.01f)
                ? (st.supercharge / st.superchargeMax)
                : 0.0f;
            const float neededCharge = std::max(0.15f, std::min(cfg.boostDecisionThreshold + params.boostThresholdBias, 0.95f));
            const bool straightEnough = std::fabs(st.steeringInput) < 0.28f;
            const bool grounded = !st.hasOnGround || st.onGround;

            if (grounded && straightEnough && chargeRatio >= neededCharge && !st.superchargeActive) {
                const uint8_t req = 1;
                GameMemory::SafeWrite<uint8_t>(vehiclePtr, GameMemory::VehicleOffsets::AIBoostRequest, req);
            }
        }

        // 4) Decisao de armas: evita desperdicio quando muito desequilibrado ou no ar
        if (GameMemory::IsValidOffset(GameMemory::VehicleOffsets::AIWeaponRequest)) {
            const bool grounded = !st.hasOnGround || st.onGround;
            const bool stable = std::fabs(st.steeringInput) < 0.45f;
            const float threshold = std::max(0.10f, std::min(cfg.weaponDecisionThreshold + params.weaponThresholdBias, 0.95f));
            if (grounded && stable && params.aggression >= threshold) {
                // O sinal de disparo so reforca a decisao quando o bot ja esta estavel na pista
                const uint8_t keepReady = 1;
                GameMemory::SafeWrite<uint8_t>(vehiclePtr, GameMemory::VehicleOffsets::AIWeaponRequest, keepReady);
            }
        }
    }
};

} // namespace AI
