#pragma once

#include <Windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// ============================================================================
//  DIAGNOSTICO EM MEMORIA (v3.1)
//  - Coleta tempo de quadro, qualidade da rede e eventos da largada SEM nenhum I/O
//    na thread do jogo. O relatorio e gravado por OUTRA thread, so depois que a
//    corrida termina (ou ao fechar o jogo), em BeatThatMod_diag.txt.
// ============================================================================

namespace Diag {

constexpr int      kMaxEvents          = 48;
constexpr int      kEventLen           = 120;
constexpr uint32_t kMinFramesForReport = 300; // ~5 s de corrida

struct PeerStats {
    uint32_t packets     = 0;
    uint32_t lost        = 0;
    uint32_t gaps50      = 0;
    uint32_t gaps150     = 0;
    uint32_t gaps400     = 0;
    double   maxGapMs    = 0.0;
    double   lastRecvSec = 0.0;
    bool     lastInRace  = false;
    uint8_t  lastPhase   = 255;
};

struct RaceDiag {
    uint16_t  instanceId      = 0;
    double    startSec        = 0.0;
    double    lastFrameSec    = 0.0;
    uint32_t  frames          = 0;
    double    sumMs           = 0.0;
    double    maxMs           = 0.0;
    uint32_t  bucket[7]       = {};   // <=18, <=22, <=28, <=36, <=50, <=100, >100 ms
    PeerStats peer[3];
    uint32_t  badVersion      = 0;
    uint8_t   badVersionSeen  = 0;
    float     maxHoldFwdBot   = 0.0f;
    float     maxBotThrottle  = 0.0f;
    double    goAfterSec      = -1.0;
    char      goVia[32]       = {};
    double    waitAfterGoSec  = -1.0;
    char      releaseReason[64] = {};
    int       eventCount      = 0;
    char      events[kMaxEvents][kEventLen] = {};
};

inline const char* PhaseName(uint8_t p) {
    switch (p) {
        case 0:  return "menu";
        case 1:  return "intro/3-2-1";
        case 2:  return "aguardando no grid";
        case 3:  return "contagem simultanea";
        case 4:  return "correndo";
        case 5:  return "carregando pista";
        default: return "?";
    }
}

class Collector {
public:
    Collector() { InitializeCriticalSectionAndSpinCount(&m_cs, 1000); }
    ~Collector() { DeleteCriticalSection(&m_cs); }
    Collector(const Collector&) = delete;
    Collector& operator=(const Collector&) = delete;

    void BeginRace(double now, uint16_t instanceId) {
        Lock l(&m_cs);
        if (m_cur.frames >= kMinFramesForReport && m_pending.size() < 8) {
            m_pending.push_back(m_cur);
        }
        m_cur = RaceDiag{};
        m_cur.instanceId = instanceId;
        m_cur.startSec   = now;
    }

    void OnPlayerFrame(double now) {
        Lock l(&m_cs);
        if (m_cur.lastFrameSec > 0.0) {
            const double ms = (now - m_cur.lastFrameSec) * 1000.0;
            if (ms > 0.2 && ms < 1500.0) {
                ++m_cur.frames;
                m_cur.sumMs += ms;
                if (ms > m_cur.maxMs) m_cur.maxMs = ms;
                int b = 6;
                if (ms <= 18.0) b = 0;
                else if (ms <= 22.0) b = 1;
                else if (ms <= 28.0) b = 2;
                else if (ms <= 36.0) b = 3;
                else if (ms <= 50.0) b = 4;
                else if (ms <= 100.0) b = 5;
                ++m_cur.bucket[b];
            }
        }
        m_cur.lastFrameSec = now;
    }

    void OnPacket(int peerIdx, double now, uint32_t seq, uint32_t prevSeq,
                  bool wasOnline, bool inRace, uint8_t phase) {
        if (peerIdx < 0 || peerIdx > 2) return;
        Lock l(&m_cs);
        PeerStats& p = m_cur.peer[peerIdx];
        ++p.packets;
        if (wasOnline) {
            const int32_t d = static_cast<int32_t>(seq - prevSeq);
            if (d > 1) p.lost += static_cast<uint32_t>(d - 1);
        }
        if (wasOnline && inRace && p.lastInRace && p.lastRecvSec > 0.0) {
            const double gap = (now - p.lastRecvSec) * 1000.0;
            if (gap > p.maxGapMs) p.maxGapMs = gap;
            if (gap > 50.0)  ++p.gaps50;
            if (gap > 150.0) ++p.gaps150;
            if (gap > 400.0) ++p.gaps400;
        }
        if (phase != p.lastPhase) {
            AddEventLocked(now, "J%d mudou para: %s", peerIdx + 1, PhaseName(phase));
            p.lastPhase = phase;
        }
        p.lastRecvSec = now;
        p.lastInRace  = inRace;
    }

    void OnBadVersion(uint8_t version) {
        Lock l(&m_cs);
        ++m_cur.badVersion;
        m_cur.badVersionSeen = version;
    }

    void SetGoDetected(double afterSec, const char* via) {
        Lock l(&m_cs);
        m_cur.goAfterSec = afterSec;
        std::snprintf(m_cur.goVia, sizeof(m_cur.goVia), "%s", via);
    }

    void SetProbe(float maxFwdBot, float maxThrottle) {
        Lock l(&m_cs);
        m_cur.maxHoldFwdBot  = maxFwdBot;
        m_cur.maxBotThrottle = maxThrottle;
    }

    void SetRelease(double waitAfterGoSec, const char* reason) {
        Lock l(&m_cs);
        m_cur.waitAfterGoSec = waitAfterGoSec;
        std::snprintf(m_cur.releaseReason, sizeof(m_cur.releaseReason), "%s", reason);
    }

    void AddEvent(double now, const char* fmt, ...) {
        char text[kEventLen]{};
        va_list args;
        va_start(args, fmt);
        std::vsnprintf(text, sizeof(text), fmt, args);
        va_end(args);
        Lock l(&m_cs);
        AddEventLocked(now, "%s", text);
    }

    // Chamado pela thread auxiliar do mod: fecha o relatorio quando a corrida para de gerar quadros.
    void PollIdle(double now) {
        Lock l(&m_cs);
        if (m_cur.frames >= kMinFramesForReport && m_cur.lastFrameSec > 0.0
            && (now - m_cur.lastFrameSec) > 3.0) {
            if (m_pending.size() < 8) m_pending.push_back(m_cur);
            const uint16_t inst = m_cur.instanceId;
            m_cur = RaceDiag{};
            m_cur.instanceId = inst;
            m_cur.startSec   = now;
        }
    }

    void FlushFinal() {
        Lock l(&m_cs);
        if (m_cur.frames >= kMinFramesForReport && m_pending.size() < 8) {
            m_pending.push_back(m_cur);
        }
        m_cur = RaceDiag{};
    }

    bool TakeReport(std::string& out, int localSlot) {
        RaceDiag d;
        {
            Lock l(&m_cs);
            if (m_pending.empty()) return false;
            d = m_pending.front();
            m_pending.erase(m_pending.begin());
        }
        out = Format(d, localSlot);
        return true;
    }

private:
    struct Lock {
        CRITICAL_SECTION* c;
        explicit Lock(CRITICAL_SECTION* x) : c(x) { EnterCriticalSection(c); }
        ~Lock() { LeaveCriticalSection(c); }
    };

    void AddEventLocked(double now, const char* fmt, ...) {
        if (m_cur.eventCount >= kMaxEvents) return;
        char text[kEventLen - 16]{};
        va_list args;
        va_start(args, fmt);
        std::vsnprintf(text, sizeof(text), fmt, args);
        va_end(args);
        const double rel = (m_cur.startSec > 0.0) ? (now - m_cur.startSec) : 0.0;
        std::snprintf(m_cur.events[m_cur.eventCount], kEventLen, "[+%6.2fs] %s", rel, text);
        ++m_cur.eventCount;
    }

    static std::string Format(const RaceDiag& d, int localSlot) {
        std::string s;
        char line[256];
        auto add = [&](const char* fmt, auto... a) {
            std::snprintf(line, sizeof(line), fmt, a...);
            s += line;
        };

        const double avg = (d.frames > 0) ? (d.sumMs / d.frames) : 0.0;
        const uint32_t slow = d.bucket[4] + d.bucket[5] + d.bucket[6];
        const double slowPct = (d.frames > 0) ? (100.0 * slow / d.frames) : 0.0;

        add("==================================================================\n");
        add(" Corrida #%u | Voce = Jogador %d | BeatThatMod v4.0 (BeatThatNet v5)\n", static_cast<unsigned>(d.instanceId), localSlot);
        add("==================================================================\n");
        add("Quadros medidos: %u | media %.1f ms (~%.0f FPS) | pior %.0f ms\n",
            d.frames, avg, (avg > 0.0 ? 1000.0 / avg : 0.0), d.maxMs);
        static const char* names[7] = { "<=18ms", "<=22ms", "<=28ms", "<=36ms", "<=50ms", "<=100ms", ">100ms" };
        s += "Distribuicao: ";
        for (int i = 0; i < 7; ++i) {
            const double pct = (d.frames > 0) ? (100.0 * d.bucket[i] / d.frames) : 0.0;
            add("%s %.1f%%%s", names[i], pct, (i < 6) ? " | " : "\n");
        }
        add("Engasgos (>36 ms): %u (%.2f%% dos quadros)\n", slow, slowPct);

        add("\nLargada:\n");
        if (d.goAfterSec >= 0.0) {
            add("  GO nativo detectado %.1fs apos entrar na pista (via %s)\n", d.goAfterSec, d.goVia);
        } else {
            add("  GO nativo NAO detectado (barreira nao chegou a esse ponto)\n");
        }
        if (d.waitAfterGoSec >= 0.0) {
            add("  Liberado %.1fs depois do GO | motivo: %s\n", d.waitAfterGoSec, d.releaseReason);
        } else {
            add("  Sem liberacao registrada\n");
        }
        add("  Sonda do grid: maior velocidade frontal do bot %.3f m/s | maior acelerador do bot %.2f\n",
            d.maxHoldFwdBot, d.maxBotThrottle);

        add("\nRede:\n");
        bool anyPeer = false;
        for (int i = 0; i < 3; ++i) {
            const PeerStats& p = d.peer[i];
            if (p.packets == 0) continue;
            anyPeer = true;
            const double lossPct = (p.packets + p.lost > 0) ? (100.0 * p.lost / (p.packets + p.lost)) : 0.0;
            add("  J%d: %u pacotes | perdidos %u (%.2f%%) | maior intervalo %.0f ms | >50ms: %u | >150ms: %u | >400ms: %u\n",
                i + 1, p.packets, p.lost, lossPct, p.maxGapMs, p.gaps50, p.gaps150, p.gaps400);
        }
        if (!anyPeer) add("  Nenhum amigo conectado nesta corrida.\n");
        if (d.badVersion > 0) {
            add("  ATENCAO: %u pacotes de versao incompativel (versao vista: %u). Algum amigo esta DESATUALIZADO!\n",
                d.badVersion, static_cast<unsigned>(d.badVersionSeen));
        }

        add("\nEventos:\n");
        for (int i = 0; i < d.eventCount; ++i) add("  %s\n", d.events[i]);
        if (d.eventCount == 0) add("  (nenhum)\n");

        add("\nLeitura automatica:\n");
        bool netBad = false;
        for (int i = 0; i < 3; ++i) {
            if (d.peer[i].gaps150 > 5 || d.peer[i].gaps400 > 0) netBad = true;
        }
        if (slowPct > 1.0 && !netBad) {
            add("  - Engasgos de quadro SEM falha de rede: causa local (GPU/ReShade/uMod/PhysX), nao o multiplayer.\n");
        } else if (slowPct > 1.0 && netBad) {
            add("  - Engasgos junto com buracos de rede: confira o Radmin VPN/Wi-Fi de quem tem maior intervalo.\n");
        } else if (netBad) {
            add("  - Quadros lisos, mas a rede teve buracos: carros dos amigos podem 'pular' (Radmin/Wi-Fi).\n");
        } else {
            add("  - Quadros e rede dentro do esperado.\n");
        }
        s += "\n";
        return s;
    }

    CRITICAL_SECTION      m_cs{};
    RaceDiag              m_cur{};
    std::vector<RaceDiag> m_pending;
};

} // namespace Diag
