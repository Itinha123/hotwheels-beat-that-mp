#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "Config.h"
#include "GameMemory.h"

namespace Nameplate {

inline constexpr size_t kMaxNameLen = 24;

struct NameplateEntry {
    int              slot     = 0; // 1..3
    char             name[kMaxNameLen]{};
    GameMemory::Vec3 worldPos{};
    bool             valid    = false;
};

// ============================================================================
//  RESOLUCAO DO NOME DO JOGADOR (PRIORIDADE: INI -> RADMIN VPN -> WINDOWS -> SLOT)
// ============================================================================

inline void SanitizeName(const char* raw, char outBuf[kMaxNameLen], int fallbackSlot) {
    size_t j = 0;
    if (raw) {
        // Ignora espacos iniciais
        while (*raw == ' ' || *raw == '\t' || *raw == '\r' || *raw == '\n') {
            ++raw;
        }
        for (size_t i = 0; raw[i] != '\0' && j < (kMaxNameLen - 1); ++i) {
            const unsigned char ch = static_cast<unsigned char>(raw[i]);
            if (ch >= 0x20 && ch != 0x7F) {
                outBuf[j++] = static_cast<char>(ch);
            }
        }
        // Remove espacos finais
        while (j > 0 && outBuf[j - 1] == ' ') {
            --j;
        }
    }
    if (j == 0) {
        std::snprintf(outBuf, kMaxNameLen, "Jogador %d", fallbackSlot);
    } else {
        outBuf[j] = '\0';
    }
}

inline bool TryReadRadminAlias(char outBuf[kMaxNameLen]) {
    const REGSAM accessModes[2] = {
        KEY_READ | KEY_WOW64_32KEY,
        KEY_READ | KEY_WOW64_64KEY
    };
    const wchar_t* subKeys[2] = {
        L"SOFTWARE\\Famatech\\RadminVPN\\1.0",
        L"SOFTWARE\\WOW6432Node\\Famatech\\RadminVPN\\1.0"
    };

    for (const wchar_t* subKey : subKeys) {
        for (REGSAM access : accessModes) {
            HKEY hKey = nullptr;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subKey, 0, access, &hKey) != ERROR_SUCCESS) {
                continue;
            }
            wchar_t wVal[128]{};
            DWORD type = 0;
            DWORD sizeBytes = sizeof(wVal) - sizeof(wchar_t);
            const LONG st = RegQueryValueExW(
                hKey, L"Alias", nullptr, &type,
                reinterpret_cast<LPBYTE>(wVal), &sizeBytes);
            RegCloseKey(hKey);

            if (st == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
                wVal[127] = L'\0';
                char ansi[128]{};
                const int converted = WideCharToMultiByte(
                    CP_ACP, 0, wVal, -1, ansi, static_cast<int>(sizeof(ansi)), nullptr, nullptr);
                if (converted > 1) {
                    char cleaned[kMaxNameLen]{};
                    SanitizeName(ansi, cleaned, 0);
                    if (cleaned[0] != '\0' && std::strncmp(cleaned, "Jogador 0", 9) != 0) {
                        std::memcpy(outBuf, cleaned, kMaxNameLen);
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

inline void ResolveLocalPlayerName(const ModConfig& cfg, char outBuf[kMaxNameLen]) {
    const int slot = std::max(1, std::min(cfg.mpPlayerSlot, 3));
    std::memset(outBuf, 0, kMaxNameLen);

    if (!cfg.mpPlayerName.empty()) {
        SanitizeName(cfg.mpPlayerName.c_str(), outBuf, slot);
        return;
    }

    if (TryReadRadminAlias(outBuf)) {
        return;
    }

    char userBuf[64]{};
    DWORD userLen = static_cast<DWORD>(sizeof(userBuf));
    if (GetUserNameA(userBuf, &userLen) && userBuf[0] != '\0') {
        SanitizeName(userBuf, outBuf, slot);
        return;
    }

    char pcBuf[64]{};
    DWORD pcLen = static_cast<DWORD>(sizeof(pcBuf));
    if (GetComputerNameA(pcBuf, &pcLen) && pcBuf[0] != '\0') {
        SanitizeName(pcBuf, outBuf, slot);
        return;
    }

    std::snprintf(outBuf, kMaxNameLen, "Jogador %d", slot);
}

// ============================================================================
//  PROJECAO 3D -> 2D (MATRIZES ROW-MAJOR DIRECT3D 9)
// ============================================================================

inline bool ProjectWorldToScreen(
    const GameMemory::Vec3& worldPos,
    const float viewMat[16],
    const float projMat[16],
    const D3DVIEWPORT9& vp,
    float& outX,
    float& outY)
{
    const float vx = worldPos.x * viewMat[0] + worldPos.y * viewMat[4] + worldPos.z * viewMat[8]  + viewMat[12];
    const float vy = worldPos.x * viewMat[1] + worldPos.y * viewMat[5] + worldPos.z * viewMat[9]  + viewMat[13];
    const float vz = worldPos.x * viewMat[2] + worldPos.y * viewMat[6] + worldPos.z * viewMat[10] + viewMat[14];
    const float vw = worldPos.x * viewMat[3] + worldPos.y * viewMat[7] + worldPos.z * viewMat[11] + viewMat[15];

    const float cx = vx * projMat[0] + vy * projMat[4] + vz * projMat[8]  + vw * projMat[12];
    const float cy = vx * projMat[1] + vy * projMat[5] + vz * projMat[9]  + vw * projMat[13];
    const float cz = vx * projMat[2] + vy * projMat[6] + vz * projMat[10] + vw * projMat[14];
    const float cw = vx * projMat[3] + vy * projMat[7] + vz * projMat[11] + vw * projMat[15];

    if (!std::isfinite(cw) || cw <= 0.1f) {
        return false;
    }

    const float invW = 1.0f / cw;
    const float ndcX = cx * invW;
    const float ndcY = cy * invW;
    const float ndcZ = cz * invW;

    if (!std::isfinite(ndcX) || !std::isfinite(ndcY) || !std::isfinite(ndcZ)) {
        return false;
    }
    if (ndcZ < 0.0f || ndcZ > 1.0f || ndcX < -1.05f || ndcX > 1.05f || ndcY < -1.05f || ndcY > 1.05f) {
        return false;
    }

    outX = static_cast<float>(vp.X) + (ndcX * 0.5f + 0.5f) * static_cast<float>(vp.Width);
    outY = static_cast<float>(vp.Y) + (-ndcY * 0.5f + 0.5f) * static_cast<float>(vp.Height);
    return true;
}

// ============================================================================
//  RENDERIZADOR ID3DXFont DINAMICO (ZERO DEPENDENCIA DO DX SDK / ZERO HOOK D3D9)
//  Chamado dentro de RendererPreEndScene (0x0054B7D0), entre BeginScene..EndScene,
//  mantendo 100% de compatibilidade com ReShade (d3d9.dll) e uMod (d3d9_umod.dll).
// ============================================================================

inline D3DCOLOR SlotColor(int slot) {
    switch (slot) {
        case 1:  return D3DCOLOR_ARGB(255, 0xFF, 0xB8, 0x1C); // Amarelo-ouro (J1)
        case 2:  return D3DCOLOR_ARGB(255, 0x38, 0xE8, 0xFF); // Ciano (J2)
        case 3:  return D3DCOLOR_ARGB(255, 0x5C, 0xFF, 0x5C); // Verde (J3)
        default: return D3DCOLOR_ARGB(255, 0xFF, 0xFF, 0xFF);
    }
}

class NameplateRenderer {
public:
    NameplateRenderer() = default;
    ~NameplateRenderer() { ReleaseFont(); }

    NameplateRenderer(const NameplateRenderer&) = delete;
    NameplateRenderer& operator=(const NameplateRenderer&) = delete;

    void ReleaseFont() {
        if (m_font) {
            __try {
                m_font->Release();
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
            m_font = nullptr;
        }
        m_lastDevice = nullptr;
        m_lastVpHeight = 0;
        m_lostNotified = false;
    }

    void Render(
        uintptr_t rendererPtr,
        const NameplateEntry entries[2],
        const GameMemory::Vec3& localPos,
        bool hasLocalPos)
    {
        if (!GameMemory::IsValidAddress(rendererPtr)) return;
        if (!entries[0].valid && !entries[1].valid) return;

        IDirect3DDevice9* device = nullptr;
        float viewMat[16]{};
        float projMat[16]{};
        if (!GameMemory::SafeRead<IDirect3DDevice9*>(rendererPtr, 0xB8, device)
            || !GameMemory::IsValidAddress(reinterpret_cast<uintptr_t>(device))) {
            return;
        }

        __try {
            if (device->TestCooperativeLevel() != D3D_OK) {
                if (m_font && !m_lostNotified) {
                    CallFontVoid(m_font, kIdxOnLostDevice);
                    m_lostNotified = true;
                }
                return;
            }

            if (m_lostNotified && m_font) {
                if (SUCCEEDED(CallFontVoid(m_font, kIdxOnResetDevice))) {
                    m_lostNotified = false;
                } else {
                    ReleaseFont();
                }
            }

            D3DVIEWPORT9 vp{};
            if (FAILED(device->GetViewport(&vp)) || vp.Width < 100 || vp.Height < 100) {
                return;
            }

            if (!EnsureFont(device, vp.Height)) {
                return;
            }

            std::memcpy(viewMat, reinterpret_cast<const void*>(rendererPtr + 0x04), sizeof(viewMat));
            std::memcpy(projMat, reinterpret_cast<const void*>(rendererPtr + 0x304), sizeof(projMat));

            for (int i = 0; i < 2; ++i) {
                if (!entries[i].valid || entries[i].name[0] == '\0') continue;

                GameMemory::Vec3 anchor = entries[i].worldPos;
                anchor.y += 1.55f;

                float sx = 0.0f, sy = 0.0f;
                if (!ProjectWorldToScreen(anchor, viewMat, projMat, vp, sx, sy)) {
                    continue;
                }

                char label[48]{};
                if (hasLocalPos) {
                    const float dx = entries[i].worldPos.x - localPos.x;
                    const float dy = entries[i].worldPos.y - localPos.y;
                    const float dz = entries[i].worldPos.z - localPos.z;
                    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (dist > 40.0f && dist < 5000.0f) {
                        std::snprintf(label, sizeof(label), "%s [%dm]", entries[i].name, static_cast<int>(dist + 0.5f));
                    } else {
                        std::snprintf(label, sizeof(label), "%s", entries[i].name);
                    }
                } else {
                    std::snprintf(label, sizeof(label), "%s", entries[i].name);
                }

                const int cx = static_cast<int>(sx + 0.5f);
                const int cy = static_cast<int>(sy + 0.5f);
                DrawOutlinedCentered(cx, cy, label, SlotColor(entries[i].slot));
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            ReleaseFont();
        }
    }

private:
    // Indices exatos da vtable COM de ID3DXFont (DirectX 9.0c: d3dx9_31..d3dx9_43)
    static constexpr size_t kIdxDrawTextA     = 14;
    static constexpr size_t kIdxOnLostDevice  = 16;
    static constexpr size_t kIdxOnResetDevice = 17;

    using D3DXCreateFontAFn = HRESULT(WINAPI*)(
        IDirect3DDevice9* pDevice,
        INT Height,
        UINT Width,
        UINT Weight,
        UINT MipLevels,
        BOOL Italic,
        DWORD CharSet,
        DWORD OutputPrecision,
        DWORD Quality,
        DWORD PitchAndFamily,
        LPCSTR pFacename,
        IUnknown** ppFont);

    using FontDrawTextAFn = INT(STDMETHODCALLTYPE*)(
        IUnknown* self,
        void* pSprite,
        LPCSTR pString,
        INT Count,
        LPRECT pRect,
        DWORD Format,
        D3DCOLOR Color);

    using FontVoidFn = HRESULT(STDMETHODCALLTYPE*)(IUnknown* self);

    bool ResolveCreateFont() {
        if (m_createFontFn) return true;
        if (m_loadAttempted) return false;
        m_loadAttempted = true;

        const char* dlls[] = { "d3dx9_31.dll", "d3dx9_43.dll" };
        for (const char* name : dlls) {
            HMODULE mod = GetModuleHandleA(name);
            if (!mod) {
                mod = LoadLibraryA(name);
            }
            if (!mod) continue;
            auto fn = reinterpret_cast<D3DXCreateFontAFn>(GetProcAddress(mod, "D3DXCreateFontA"));
            if (fn) {
                m_createFontFn = fn;
                return true;
            }
        }
        return false;
    }

    bool EnsureFont(IDirect3DDevice9* device, DWORD vpHeight) {
        if (m_font && m_lastDevice == device && m_lastVpHeight == vpHeight) {
            return true;
        }
        ReleaseFont();
        if (!ResolveCreateFont()) {
            return false;
        }

        const int fontHeight = std::max(14, std::min(30, static_cast<int>(vpHeight / 38)));
        IUnknown* created = nullptr;
        const HRESULT hr = m_createFontFn(
            device,
            fontHeight,
            0,
            FW_BOLD,
            1,
            FALSE,
            DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE,
            "Segoe UI",
            &created);

        if (FAILED(hr) || !created) {
            return false;
        }

        m_font         = created;
        m_lastDevice   = device;
        m_lastVpHeight = vpHeight;
        m_lostNotified = false;
        return true;
    }

    static HRESULT CallFontVoid(IUnknown* font, size_t idx) {
        void** vtbl = *reinterpret_cast<void***>(font);
        auto fn = reinterpret_cast<FontVoidFn>(vtbl[idx]);
        return fn(font);
    }

    void DrawOutlinedCentered(int cx, int cy, const char* text, D3DCOLOR color) {
        if (!m_font || !text) return;
        void** vtbl = *reinterpret_cast<void***>(m_font);
        auto drawFn = reinterpret_cast<FontDrawTextAFn>(vtbl[kIdxDrawTextA]);
        constexpr DWORD fmt = DT_CENTER | DT_NOCLIP | DT_SINGLELINE;
        const D3DCOLOR outline = D3DCOLOR_ARGB(235, 0, 0, 0);

        const int offsets[4][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
        for (const auto& o : offsets) {
            RECT rc{ cx - 220 + o[0], cy - 18 + o[1], cx + 220 + o[0], cy + 24 + o[1] };
            drawFn(m_font, nullptr, text, -1, &rc, fmt, outline);
        }
        RECT rc{ cx - 220, cy - 18, cx + 220, cy + 24 };
        drawFn(m_font, nullptr, text, -1, &rc, fmt, color);
    }

    IUnknown*         m_font          = nullptr;
    IDirect3DDevice9* m_lastDevice    = nullptr;
    DWORD             m_lastVpHeight  = 0;
    bool              m_lostNotified  = false;
    bool              m_loadAttempted = false;
    D3DXCreateFontAFn m_createFontFn  = nullptr;
};

} // namespace Nameplate
