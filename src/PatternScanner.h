#pragma once

#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace PatternScanner {

struct PatternByte {
    uint8_t value;
    bool wildcard;
};

// Converte padrao estilo IDA ("55 8B EC ?? 83 EC ?") em lista de bytes/wildcards.
inline std::vector<PatternByte> ParsePattern(const char* pattern) {
    std::vector<PatternByte> out;
    if (!pattern) return out;

    const char* p = pattern;
    while (*p) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p) break;

        if (*p == '?') {
            out.push_back({ 0, true });
            while (*p == '?') ++p;
        } else {
            char* end = nullptr;
            unsigned long val = std::strtoul(p, &end, 16);
            if (end == p) break;
            out.push_back({ static_cast<uint8_t>(val & 0xFF), false });
            p = end;
        }
    }
    return out;
}

// Varre apenas secoes executaveis validas do modulo (evita acessar guard pages).
inline uintptr_t FindPattern(const char* pattern, HMODULE module = nullptr) {
    if (!pattern || !*pattern) return 0;

    HMODULE mod = module ? module : GetModuleHandleA(nullptr);
    if (!mod) return 0;

    const auto base = reinterpret_cast<uintptr_t>(mod);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;

    const auto bytes = ParsePattern(pattern);
    if (bytes.empty()) return 0;

    const auto* sec = IMAGE_FIRST_SECTION(nt);
    const size_t patLen = bytes.size();

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) continue;
        if (sec->Misc.VirtualSize < patLen) continue;

        const auto* start = reinterpret_cast<const uint8_t*>(base + sec->VirtualAddress);
        const size_t scanLen = sec->Misc.VirtualSize - patLen + 1;

        for (size_t off = 0; off < scanLen; ++off) {
            bool matched = true;
            for (size_t j = 0; j < patLen; ++j) {
                if (!bytes[j].wildcard && start[off + j] != bytes[j].value) {
                    matched = false;
                    break;
                }
            }
            if (matched) {
                return reinterpret_cast<uintptr_t>(start + off);
            }
        }
    }

    return 0;
}

} // namespace PatternScanner
