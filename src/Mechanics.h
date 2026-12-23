#pragma once

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "Config.h"
#include "GameMemory.h"

namespace Mechanics {

// ============================================================================
//  ABSTRACAO DE INPUT (TECLADO AGORA, PONTO DE EXTENSAO PARA XINPUT DEPOIS)
// ============================================================================

struct InputState {
    bool  jumpPressed       = false; // borda de subida
    bool  sideLeftPressed   = false; // borda de subida
    bool  sideRightPressed  = false; // borda de subida
    float pitchAxis         = 0.0f;  // -1.0 (nariz baixo) a +1.0 (nariz cima)
    float rollAxis          = 0.0f;  // -1.0 (esquerda) a +1.0 (direita)
};

class InputProvider {
public:
    InputState Poll(const ModConfig& cfg) {
        InputState st{};

        const bool jumpDown      = IsKeyDown(cfg.keyJump);
        const bool sideLeftDown  = IsKeyDown(cfg.keySideJumpLeft);
        const bool sideRightDown = IsKeyDown(cfg.keySideJumpRight);

        st.jumpPressed      = jumpDown && !m_prevJump;
        st.sideLeftPressed  = sideLeftDown && !m_prevSideLeft;
        st.sideRightPressed = sideRightDown && !m_prevSideRight;

        m_prevJump      = jumpDown;
        m_prevSideLeft  = sideLeftDown;
        m_prevSideRight = sideRightDown;

        if (IsKeyDown(cfg.keyPitchUp))   st.pitchAxis += 1.0f;
        if (IsKeyDown(cfg.keyPitchDown)) st.pitchAxis -= 1.0f;
        if (IsKeyDown(cfg.keyRollRight)) st.rollAxis  += 1.0f;
        if (IsKeyDown(cfg.keyRollLeft))  st.rollAxis  -= 1.0f;

        // TODO(Fase XInput): mesclar analogico esquerdo e botoes (A / LB / RB)
        // quando o suporte a controle XInput for ativado.
        return st;
    }

private:
    static bool IsKeyDown(int vk) {
        if (vk <= 0) return false;
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    bool m_prevJump      = false;
    bool m_prevSideLeft  = false;
    bool m_prevSideRight = false;
};

// ============================================================================
//  CONTROLADOR DE FISICA SUTIL, SALTOS (SUPERCHARGE) E CONTROLE AEREO
// ============================================================================

class MechanicsController {
public:
    void OnUpdatePhysics(uintptr_t vehiclePtr, float dt, const ModConfig& cfg, bool forceIsPlayer = false) {
        if (!GameMemory::IsValidAddress(vehiclePtr)) {
            return;
        }
        if (dt <= 0.0f || dt > 0.25f) {
            dt = 0.016667f;
        }

        GameMemory::VehicleState st = GameMemory::VehicleAccessor::ReadVehicleState(vehiclePtr);
        if (forceIsPlayer) {
            st.isPlayer = true;
        }

        // 1) Ajustes sutis de fisica (aplicados de forma conservadora)
        if (cfg.physicsEnabled) {
            ApplySubtlePhysics(vehiclePtr, dt, cfg, st);
        }

        // Mecanicas de salto e controle aereo sao apenas para o carro do jogador
        if (!st.isPlayer) {
            return;
        }

        const InputState input = m_input.Poll(cfg);

        // 2) Salto e Salto Lateral (maximo 3 saltos drenando Supercharge)
        if (cfg.jumpEnabled) {
            UpdateJumpMechanic(vehiclePtr, dt, cfg, st, input);
        }

        // 3) Inclinacao no ar (Pitch e Roll com clamp de velocidade angular)
        if (cfg.airControlEnabled) {
            UpdateAirControl(vehiclePtr, dt, cfg, st, input);
        }
    }

    void ResetState() {
        m_jumpsUsed       = 0;
        m_jumpCooldown    = 0.0f;
        m_wasOnGround     = true;
    }

private:
    static float Clamp(float v, float lo, float hi) {
        return std::max(lo, std::min(v, hi));
    }

    static void ApplySubtlePhysics(
        uintptr_t vehiclePtr,
        float dt,
        const ModConfig& cfg,
        GameMemory::VehicleState& st
    ) {
        // Ajustes multiplicativos suaves nos campos de fisica quando offsets existirem.
        // Evita acumulo exponencial: so aplica se o campo tiver offset configurado e
        // usa delta pequeno limitado por frame.
        float grip = 0.0f;
        if (GameMemory::SafeRead<float>(vehiclePtr, GameMemory::VehicleOffsets::GripFactor, grip)) {
            if (grip > 0.01f && std::fabs(cfg.gripMultiplier - 1.0f) > 0.0001f) {
                const float blend = Clamp(dt * 4.0f, 0.0f, 1.0f);
                const float target = grip * cfg.gripMultiplier;
                GameMemory::SafeWrite<float>(vehiclePtr, GameMemory::VehicleOffsets::GripFactor,
                    grip + (target - grip) * blend * 0.05f);
            }
        }

        // Downforce leve quando o carro estiver no solo e em movimento
        if (st.hasOnGround && st.onGround && st.hasVelocity && cfg.downforceMultiplier > 1.0f) {
            const float speedSq = st.velocity.x * st.velocity.x
                                + st.velocity.y * st.velocity.y
                                + st.velocity.z * st.velocity.z;
            if (speedSq > 25.0f) {
                const float extraDown = (cfg.downforceMultiplier - 1.0f) * 9.81f * dt;
                st.velocity.y -= extraDown;
                GameMemory::SafeWrite<GameMemory::Vec3>(vehiclePtr, GameMemory::VehicleOffsets::Velocity, st.velocity);
            }
        }

        // Suavizacao de direcao (steering)
        if (GameMemory::IsValidOffset(GameMemory::VehicleOffsets::SteeringInput)
            && std::fabs(cfg.steeringMultiplier - 1.0f) > 0.0001f) {
            const float adjustedSteer = Clamp(st.steeringInput * cfg.steeringMultiplier, -1.0f, 1.0f);
            GameMemory::SafeWrite<float>(vehiclePtr, GameMemory::VehicleOffsets::SteeringInput, adjustedSteer);
        }
    }

    void UpdateJumpMechanic(
        uintptr_t vehiclePtr,
        float dt,
        const ModConfig& cfg,
        GameMemory::VehicleState& st,
        const InputState& input
    ) {
        if (m_jumpCooldown > 0.0f) {
            m_jumpCooldown = std::max(0.0f, m_jumpCooldown - dt);
        }

        // Reset do contador de saltos ao tocar no solo
        if (st.hasOnGround && st.onGround) {
            if (!m_wasOnGround || m_jumpsUsed > 0) {
                m_jumpsUsed = 0;
            }
            m_wasOnGround = true;
        } else if (st.hasOnGround) {
            m_wasOnGround = false;
        }

        const bool wantVertical = input.jumpPressed;
        const bool wantLeft     = input.sideLeftPressed;
        const bool wantRight    = input.sideRightPressed;
        if (!wantVertical && !wantLeft && !wantRight) {
            return;
        }

        // Exige Velocity para aplicar impulso com seguranca
        if (!st.hasVelocity) {
            return;
        }

        // Regra: bloquear saltos se o modo Supercharge/Boost estiver ativo
        if (cfg.blockWhenSuperchargeActive && st.hasSuperchargeActive && st.superchargeActive) {
            std::printf("[Jump] BLOQUEADO: Supercharge/Boost ativo!\n");
            return;
        }

        // Regra: maximo de saltos (padrao 3) + cooldown curto
        if (m_jumpsUsed >= cfg.maxJumps || m_jumpCooldown > 0.0f) {
            return;
        }

        // Aplica impulso de salto vertical ou lateral usando UpVec / RightVec
        // (se UpVec vier zerado, usa (0,1,0) como fallback seguro)
        GameMemory::Vec3 upVec = st.up;
        if (std::fabs(upVec.x) + std::fabs(upVec.y) + std::fabs(upVec.z) < 0.01f) {
            upVec = { 0.0f, 1.0f, 0.0f };
        }

        if (wantVertical) {
            st.velocity.x += upVec.x * cfg.jumpForce;
            st.velocity.y += upVec.y * cfg.jumpForce;
            st.velocity.z += upVec.z * cfg.jumpForce;
            std::printf("[Jump] SALTO #%d/%d! vel=(%.2f, %.2f, %.2f)\n",
                m_jumpsUsed + 1, cfg.maxJumps, st.velocity.x, st.velocity.y, st.velocity.z);
        } else {
            const float dir = wantRight ? 1.0f : -1.0f;
            st.velocity.x += st.right.x * (cfg.sideJumpForce * dir) + upVec.x * cfg.sideJumpLift;
            st.velocity.y += st.right.y * (cfg.sideJumpForce * dir) + upVec.y * cfg.sideJumpLift;
            st.velocity.z += st.right.z * (cfg.sideJumpForce * dir) + upVec.z * cfg.sideJumpLift;
            std::printf("[Jump] SALTO LATERAL (%s) #%d/%d! vel=(%.2f, %.2f, %.2f)\n",
                wantRight ? "DIR" : "ESQ", m_jumpsUsed + 1, cfg.maxJumps,
                st.velocity.x, st.velocity.y, st.velocity.z);
        }

        ++m_jumpsUsed;
        m_jumpCooldown = cfg.jumpCooldownSec;

        GameMemory::VehicleAccessor::WriteKinematicState(vehiclePtr, st, false);
    }

    static void UpdateAirControl(
        uintptr_t vehiclePtr,
        float dt,
        const ModConfig& cfg,
        GameMemory::VehicleState& st,
        const InputState& input
    ) {
        // Somente no ar (!onGround) e somente quando os offsets estiverem preenchidos
        if (!st.hasOnGround || st.onGround || !st.hasAngularVelocity) {
            return;
        }

        if (std::fabs(input.pitchAxis) < 0.01f && std::fabs(input.rollAxis) < 0.01f) {
            return;
        }

        st.angularVelocity.x += input.pitchAxis * cfg.pitchTorque * dt;
        st.angularVelocity.z += input.rollAxis  * cfg.rollTorque  * dt;

        // Clamp rigido de velocidade angular para evitar giros incontrolaveis
        const float maxW = std::max(0.5f, cfg.maxAngularVelocity);
        st.angularVelocity.x = Clamp(st.angularVelocity.x, -maxW, maxW);
        st.angularVelocity.y = Clamp(st.angularVelocity.y, -maxW, maxW);
        st.angularVelocity.z = Clamp(st.angularVelocity.z, -maxW, maxW);

        GameMemory::SafeWrite<GameMemory::Vec3>(
            vehiclePtr,
            GameMemory::VehicleOffsets::AngularVelocity,
            st.angularVelocity
        );
    }

    InputProvider m_input{};
    int           m_jumpsUsed    = 0;
    float         m_jumpCooldown = 0.0f;
    bool          m_wasOnGround  = true;
};

} // namespace Mechanics
