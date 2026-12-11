// Aceitação do runtime alvo. Puro, para ser testado fora do jogo.
#pragma once

#include <cstdint>
#include <string>

namespace ah {

constexpr uint32_t MakeExeVersion(uint32_t major, uint32_t minor, uint32_t build) {
    return ((major & 0xFF) << 24) | ((minor & 0xFF) << 16) | ((build & 0xFFF) << 4);
}

constexpr uint32_t kTargetRuntime = MakeExeVersion(1, 10, 163);  // Fallout 4 Old Gen
constexpr uint32_t kMinF4se = MakeExeVersion(0, 6, 23);

struct CompatResult {
    bool ok = false;
    std::string reason;
};

inline CompatResult CheckCompatibility(bool isEditor, uint32_t runtimeVersion, uint32_t f4seVersion) {
    if (isEditor) return {false, "carregado pelo editor (Creation Kit); o plugin só roda no jogo"};
    if (runtimeVersion != kTargetRuntime) return {false, "runtime incompatível; o alvo é exatamente 1.10.163"};
    if (f4seVersion < kMinF4se) return {false, "F4SE anterior a 0.6.23"};
    return {true, {}};
}

}  // namespace ah
