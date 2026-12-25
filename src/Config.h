#pragma once

#include <Windows.h>
#include <cstdio>
#include <cstdlib>
#include <string>

struct ModConfig {
    // [General]
    bool  enableDebugConsole = false;
    bool  enableTelemetryLog = false;
    bool  writeDiagReport    = true;  // Relatorio de diagnostico gravado so ao fim da corrida (thread separada)
    int   reloadKey          = VK_F9;
    int   loopSleepMs        = 16;

    // [Physics]
    bool  physicsEnabled     = true;
    float gripMultiplier     = 1.06f;
    float accelMultiplier    = 1.03f;
    float topSpeedMultiplier = 1.02f;
    float steeringMultiplier = 1.05f;
    float downforceMultiplier= 1.04f;

    // [Jump]
    bool  jumpEnabled               = true;
    int   maxJumps                  = 3;
    float jumpForce                 = 8.50f;
    float sideJumpForce             = 6.80f;
    float sideJumpLift              = 2.40f;
    float jumpCooldownSec           = 0.22f;
    float superchargeCostFraction   = 0.3334f;
    bool  blockWhenSuperchargeActive= true;
    int   keyJump                   = VK_SPACE;
    int   keySideJumpLeft           = 'Q';
    int   keySideJumpRight          = 'E';

    // [AirControl]
    bool  airControlEnabled  = true;
    float pitchTorque        = 3.20f;
    float rollTorque         = 3.80f;
    float maxAngularVelocity = 4.50f;
    int   keyPitchUp         = 'S';
    int   keyPitchDown       = 'W';
    int   keyRollLeft        = 'A';
    int   keyRollRight       = 'D';

    // [AI]
    bool  aiEnabled               = true;
    bool  reduceRubberBanding     = true;
    float rubberBandScale         = 0.35f;
    bool  alwaysEnsureOptimalApex = true;
    float optimalApexMinRatio     = 0.34f;
    float aggressionScale         = 1.00f;
    float boostDecisionThreshold  = 0.65f;
    float weaponDecisionThreshold = 0.55f;

    // [MaxStats] (v4.0: desativado por padrao para eliminar empurrao lateral em drifts/curvas)
    bool  maxStatsEnabled   = false;
    int   maxStatsToggleKey = VK_F10;
    float maxStatsAccel     = 14.0f;
    float maxStatsTopSpeed  = 96.0f;
    float maxStatsDownforce = 6.0f;

    // [Multiplayer] (3 Jogadores em 3 PCs / Telas Individuais via UDP Assincrono v4.0 / BeatThatNet v5)
    bool        mpEnabled              = true;
    int         mpPlayerSlot           = 1;     // 1 = Host (Jogador 1), 2 = Jogador 2, 3 = Jogador 3
    int         mpPort                 = 27888; // Porta UDP padrao da sala
    int         mpLocalPort            = 0;     // 0 = usa mpPort
    std::string mpHostIP               = "";    // IP Radmin/Tailscale do Jogador 1 (opcional no Radmin)
    std::string mpPeer1IP              = "";    // Opcional: IP direto extra
    std::string mpPeer2IP              = "";    // Opcional: IP direto extra
    std::string mpPlayerName           = "";    // Vazio = usa automaticamente o nome (Alias) do Radmin VPN
    bool        mpShowNameplates       = true;  // Exibe o nome dos amigos acima dos carros
    bool        mpSyncWeapons          = true;  // Sincroniza acertos de armas/poderzinhos PvP em tempo real
    bool        mpSyncCars             = true;  // Sincroniza carro e pintura escolhidos por cada jogador
    bool        mpAutoDiscovery        = true;  // Descoberta automatica continua (Menu + Corrida)
    bool        mpAutoSyncStart        = true;  // Largada simultanea 100% automatica quando todos carregam!
    float       mpAutoStartMaxWaitSec  = 15.0f; // Timeout de seguranca apos o GO (amigo ainda na intro)
    float       mpLoadingMaxWaitSec    = 30.0f; // Quanto esperar um amigo que ainda esta CARREGANDO a pista
    float       mpMenuGraceSec         = 25.0f; // Janela apos o GO esperando amigo clicar na pista no menu (Tab pula na hora)
    bool        mpSyncRemainingBots    = false; // Desativado para zero stutter no PhysX
    bool        mpAutoGridSwap         = true;  // Posiciona J1=P0, J2=G1, J3=G2 sem sobreposicao na largada
    bool        mpAudioAlerts          = true;  // Bipes curtos ao conectar amigo e no disparo simultaneo
    int         mpSyncStartKey         = VK_F5; // Opcional (Tab ou F5 pula espera se amigo estiver AFK)
    int         mpHoldGateKey          = VK_F4; // Legado (substituido por AutoSyncStart automatico)
    float       mpSmoothingRate        = 22.0f; // Suavizacao exponencial de orientacao dos carros remotos

    // [Unlocks] (Desbloqueio automatico de todos os carros, pinturas, pistas e 781 Rodas de Fogo)
    bool        unlockAllEnabled    = true;
    int         unlockFlameWheels   = 781;
};

class ConfigManager {
public:
    explicit ConfigManager(std::string iniPath = "")
        : m_iniPath(std::move(iniPath)) {}

    void SetPath(const std::string& iniPath) {
        m_iniPath = iniPath;
    }

    const std::string& GetPath() const {
        return m_iniPath;
    }

    const ModConfig& Get() const {
        return m_config;
    }

    bool Load() {
        if (m_iniPath.empty()) return false;

        DWORD attrs = GetFileAttributesA(m_iniPath.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            std::printf("[Config] AVISO: '%s' nao encontrado; usando valores padrao.\n", m_iniPath.c_str());
            return false;
        }

        ModConfig c{};
        // OpenDebugConsole substitui EnableDebugConsole para desativar conhost.exe automaticamente
        // mesmo em arquivos BeatThatMod.ini antigos dos amigos (eliminando travamentos de FPS!)
        c.enableDebugConsole = ReadBool("General", "OpenDebugConsole", c.enableDebugConsole);
        c.enableTelemetryLog = ReadBool("General", "EnableTelemetryLog", c.enableTelemetryLog);
        c.writeDiagReport    = ReadBool("General", "WriteDiagReport", c.writeDiagReport);
        c.reloadKey          = ReadInt("General", "ReloadKey", c.reloadKey);
        c.loopSleepMs        = ReadInt("General", "LoopSleepMs", c.loopSleepMs);
        if (c.loopSleepMs < 4) c.loopSleepMs = 4;

        c.physicsEnabled      = ReadBool("Physics", "Enabled", c.physicsEnabled);
        c.gripMultiplier      = ReadFloat("Physics", "GripMultiplier", c.gripMultiplier);
        c.accelMultiplier     = ReadFloat("Physics", "AccelMultiplier", c.accelMultiplier);
        c.topSpeedMultiplier  = ReadFloat("Physics", "TopSpeedMultiplier", c.topSpeedMultiplier);
        c.steeringMultiplier  = ReadFloat("Physics", "SteeringMultiplier", c.steeringMultiplier);
        c.downforceMultiplier = ReadFloat("Physics", "DownforceMultiplier", c.downforceMultiplier);

        c.jumpEnabled                = ReadBool("Jump", "Enabled", c.jumpEnabled);
        c.maxJumps                   = ReadInt("Jump", "MaxJumps", c.maxJumps);
        if (c.maxJumps < 1) c.maxJumps = 1;
        c.jumpForce                  = ReadFloat("Jump", "JumpForce", c.jumpForce);
        c.sideJumpForce              = ReadFloat("Jump", "SideJumpForce", c.sideJumpForce);
        c.sideJumpLift               = ReadFloat("Jump", "SideJumpLift", c.sideJumpLift);
        c.jumpCooldownSec            = ReadFloat("Jump", "JumpCooldownSec", c.jumpCooldownSec);
        c.superchargeCostFraction    = ReadFloat("Jump", "SuperchargeCostFraction", c.superchargeCostFraction);
        c.blockWhenSuperchargeActive = ReadBool("Jump", "BlockWhenSuperchargeActive", c.blockWhenSuperchargeActive);
        c.keyJump                    = ReadInt("Jump", "KeyJump", c.keyJump);
        c.keySideJumpLeft            = ReadInt("Jump", "KeySideJumpLeft", c.keySideJumpLeft);
        c.keySideJumpRight           = ReadInt("Jump", "KeySideJumpRight", c.keySideJumpRight);

        c.airControlEnabled  = ReadBool("AirControl", "Enabled", c.airControlEnabled);
        c.pitchTorque        = ReadFloat("AirControl", "PitchTorque", c.pitchTorque);
        c.rollTorque         = ReadFloat("AirControl", "RollTorque", c.rollTorque);
        c.maxAngularVelocity = ReadFloat("AirControl", "MaxAngularVelocity", c.maxAngularVelocity);
        c.keyPitchUp         = ReadInt("AirControl", "KeyPitchUp", c.keyPitchUp);
        c.keyPitchDown       = ReadInt("AirControl", "KeyPitchDown", c.keyPitchDown);
        c.keyRollLeft        = ReadInt("AirControl", "KeyRollLeft", c.keyRollLeft);
        c.keyRollRight       = ReadInt("AirControl", "KeyRollRight", c.keyRollRight);

        c.aiEnabled               = ReadBool("AI", "Enabled", c.aiEnabled);
        c.reduceRubberBanding     = ReadBool("AI", "ReduceRubberBanding", c.reduceRubberBanding);
        c.rubberBandScale         = ReadFloat("AI", "RubberBandScale", c.rubberBandScale);
        c.alwaysEnsureOptimalApex = ReadBool("AI", "AlwaysEnsureOptimalApex", c.alwaysEnsureOptimalApex);
        c.optimalApexMinRatio     = ReadFloat("AI", "OptimalApexMinRatio", c.optimalApexMinRatio);
        c.aggressionScale         = ReadFloat("AI", "AggressionScale", c.aggressionScale);
        c.boostDecisionThreshold  = ReadFloat("AI", "BoostDecisionThreshold", c.boostDecisionThreshold);
        c.weaponDecisionThreshold = ReadFloat("AI", "WeaponDecisionThreshold", c.weaponDecisionThreshold);

        // EnableMaxStatsBoost substitui Enabled para desligar automaticamente o boost antigo nos .ini dos amigos
        c.maxStatsEnabled   = ReadBool("MaxStats", "EnableMaxStatsBoost", c.maxStatsEnabled);
        c.maxStatsToggleKey = ReadInt("MaxStats", "ToggleKey", c.maxStatsToggleKey);
        c.maxStatsAccel     = ReadFloat("MaxStats", "ExtraAccel", c.maxStatsAccel);
        c.maxStatsTopSpeed  = ReadFloat("MaxStats", "MaxSpeed", c.maxStatsTopSpeed);
        c.maxStatsDownforce = ReadFloat("MaxStats", "Downforce", c.maxStatsDownforce);

        c.mpEnabled           = ReadBool("Multiplayer", "Enabled", c.mpEnabled);
        c.mpPlayerSlot        = ReadInt("Multiplayer", "PlayerSlot", c.mpPlayerSlot);
        if (c.mpPlayerSlot < 1) c.mpPlayerSlot = 1;
        if (c.mpPlayerSlot > 3) c.mpPlayerSlot = 3;
        c.mpPort              = ReadInt("Multiplayer", "Port", c.mpPort);
        if (c.mpPort <= 0 || c.mpPort > 65535) c.mpPort = 27888;
        c.mpLocalPort         = ReadInt("Multiplayer", "LocalPort", c.mpLocalPort);
        if (c.mpLocalPort < 0 || c.mpLocalPort > 65535) c.mpLocalPort = 0;
        c.mpHostIP            = ReadString("Multiplayer", "HostIP", c.mpHostIP);
        c.mpPeer1IP           = ReadString("Multiplayer", "Peer1IP", c.mpPeer1IP);
        c.mpPeer2IP           = ReadString("Multiplayer", "Peer2IP", c.mpPeer2IP);
        c.mpPlayerName        = ReadString("Multiplayer", "PlayerName", c.mpPlayerName);
        c.mpShowNameplates    = ReadBool("Multiplayer", "ShowNameplates", c.mpShowNameplates);
        c.mpSyncWeapons       = ReadBool("Multiplayer", "SyncWeapons", c.mpSyncWeapons);
        c.mpSyncCars          = ReadBool("Multiplayer", "SyncCars", c.mpSyncCars);
        c.mpAutoDiscovery        = ReadBool("Multiplayer", "AutoDiscoveryBroadcast", c.mpAutoDiscovery);
        c.mpAutoSyncStart        = ReadBool("Multiplayer", "AutoSyncStart", c.mpAutoSyncStart);
        c.mpAutoStartMaxWaitSec  = ReadFloat("Multiplayer", "AutoStartMaxWaitSec", c.mpAutoStartMaxWaitSec);
        c.mpLoadingMaxWaitSec    = ReadFloat("Multiplayer", "LoadingMaxWaitSec", c.mpLoadingMaxWaitSec);
        c.mpMenuGraceSec         = ReadFloat("Multiplayer", "MenuGraceSec", c.mpMenuGraceSec);
        c.mpSyncRemainingBots    = ReadBool("Multiplayer", "SyncRemainingBots", c.mpSyncRemainingBots);
        c.mpAutoGridSwap         = ReadBool("Multiplayer", "AutoGridSwap", c.mpAutoGridSwap);
        c.mpAudioAlerts          = ReadBool("Multiplayer", "AudioAlerts", c.mpAudioAlerts);
        c.mpSyncStartKey         = ReadInt("Multiplayer", "SyncStartKey", c.mpSyncStartKey);
        c.mpHoldGateKey          = ReadInt("Multiplayer", "HoldGateKey", c.mpHoldGateKey);
        c.mpSmoothingRate        = ReadFloat("Multiplayer", "SmoothingRate", c.mpSmoothingRate);

        c.unlockAllEnabled    = ReadBool("Unlocks", "UnlockAllCarsAndTracks", c.unlockAllEnabled);
        c.unlockFlameWheels   = ReadInt("Unlocks", "FlameWheels", c.unlockFlameWheels);
        if (c.unlockFlameWheels < 0) c.unlockFlameWheels = 781;

        m_config = c;
        return true;
    }

    void PrintSummary() const {
        const auto& c = m_config;
        std::printf(
            "[Config] Carregado de: %s\n"
            "  Physics=%d (Grip=%.2f Accel=%.2f TopSpd=%.2f Steer=%.2f)\n"
            "  Jump=%d (Max=%d Force=%.2f Side=%.2f Cost=%.2f%% BlockSC=%d)\n"
            "  AirControl=%d (Pitch=%.2f Roll=%.2f MaxAngVel=%.2f)\n"
            "  AI=%d (ReduceRB=%d RBScale=%.2f AlwaysApex=%d)\n"
            "  MaxStats=%d (Accel=%.2f MaxSpd=%.2f Downforce=%.2f ToggleKey=%d)\n"
            "  Multiplayer=%d (Slot=J%d Port=%d HostIP='%s' Name='%s' Plates=%d Wpn=%d Cars=%d AutoSyncStart=%d MaxWait=%.0fs GridSwap=%d)\n"
            "  Unlocks=%d (AllCarsAndTracks=%d FlameWheels=%d)\n",
            m_iniPath.c_str(),
            c.physicsEnabled ? 1 : 0, c.gripMultiplier, c.accelMultiplier, c.topSpeedMultiplier, c.steeringMultiplier,
            c.jumpEnabled ? 1 : 0, c.maxJumps, c.jumpForce, c.sideJumpForce, c.superchargeCostFraction * 100.0f, c.blockWhenSuperchargeActive ? 1 : 0,
            c.airControlEnabled ? 1 : 0, c.pitchTorque, c.rollTorque, c.maxAngularVelocity,
            c.aiEnabled ? 1 : 0, c.reduceRubberBanding ? 1 : 0, c.rubberBandScale, c.alwaysEnsureOptimalApex ? 1 : 0,
            c.maxStatsEnabled ? 1 : 0, c.maxStatsAccel, c.maxStatsTopSpeed, c.maxStatsDownforce, c.maxStatsToggleKey,
            c.mpEnabled ? 1 : 0, c.mpPlayerSlot, c.mpPort, c.mpHostIP.c_str(), c.mpPlayerName.c_str(),
            c.mpShowNameplates ? 1 : 0, c.mpSyncWeapons ? 1 : 0, c.mpSyncCars ? 1 : 0,
            c.mpAutoSyncStart ? 1 : 0, c.mpAutoStartMaxWaitSec, c.mpAutoGridSwap ? 1 : 0,
            c.unlockAllEnabled ? 1 : 0, c.unlockAllEnabled ? 1 : 0, c.unlockFlameWheels
        );
    }

private:
    int ReadInt(const char* section, const char* key, int defVal) const {
        return static_cast<int>(GetPrivateProfileIntA(section, key, defVal, m_iniPath.c_str()));
    }

    bool ReadBool(const char* section, const char* key, bool defVal) const {
        return ReadInt(section, key, defVal ? 1 : 0) != 0;
    }

    float ReadFloat(const char* section, const char* key, float defVal) const {
        char buf[64]{};
        DWORD n = GetPrivateProfileStringA(section, key, "", buf, static_cast<DWORD>(sizeof(buf)), m_iniPath.c_str());
        if (n == 0) return defVal;
        char* end = nullptr;
        float v = std::strtof(buf, &end);
        return (end != buf) ? v : defVal;
    }

    std::string ReadString(const char* section, const char* key, const std::string& defVal) const {
        char buf[128]{};
        GetPrivateProfileStringA(section, key, defVal.c_str(), buf, static_cast<DWORD>(sizeof(buf)), m_iniPath.c_str());
        std::string s(buf);
        const size_t commentPos = s.find(';');
        if (commentPos != std::string::npos) s.erase(commentPos);
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
        return s;
    }

    std::string m_iniPath;
    ModConfig   m_config{};
};
