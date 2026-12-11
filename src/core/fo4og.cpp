#include "core/fo4og.h"

#include <cstdio>

namespace ah::fo4og {

const char* CapabilityName(Capability c) {
    switch (c) {
        case Capability::FaceBase: return "FaceGen (camada de 54 pesos)";
        case Capability::LipV1Speech: return "conversão LIP v1 (fala)";
        case Capability::LipV1Modifiers: return "conversão LIP v1 (modificadores)";
        case Capability::Tom3: return "TOM3";
        case Capability::Hello: return "captura de Hello (ShowSubtitle)";
        case Capability::HeadTracking: return "headtracking (update do PlayerCharacter)";
    }
    return "?";
}

const std::vector<ByteSignature>& SignaturesFor(Capability c) {
    static const std::vector<ByteSignature> face = {
        {"escrita na camada +0xF0", 0x526964, {0xF3, 0x0F, 0x11, 0x8C, 0x86, 0xF0, 0x00, 0x00, 0x00}},
        {"lock em +0x2B4", 0x6689ED, {0x4C, 0x8D, 0xB1, 0xB4, 0x02, 0x00, 0x00}},
        {"getter middle-high +0x3C8", 0xE703E1, {0x48, 0x8B, 0x80, 0xC8, 0x03, 0x00, 0x00}},
        {"IsTalking vtable +0x270", 0x4CC959, {0xFF, 0x90, 0x70, 0x02, 0x00, 0x00}},
    };
    static const std::vector<ByteSignature> speech = {
        {"lea tabela de fala", 0x1D73A8, {0x4C, 0x8D, 0x3D, 0x91, 0xE2, 0x6F, 0x05}},
        {"PoseSet em +0x2DC", 0x6860E5, {0x89, 0x88, 0xDC, 0x02, 0x00, 0x00}},
    };
    static const std::vector<ByteSignature> modifiers = {
        {"chamada do conversor", 0x1D61AE, {0xE8, 0x1D, 0x13, 0x00, 0x00}},
        {"8 modificadores", 0x1D7501, {0x41, 0x8D, 0x72, 0x08}},
        {"stride 17", 0x1D7528, {0x48, 0x6B, 0xD2, 0x11}},
        {"lea tabela de modificadores", 0x1D74F7, {0x4C, 0x8D, 0x3D, 0xD2, 0x29, 0x70, 0x05}},
    };
    static const std::vector<ByteSignature> tom3 = {
        {"cmp 'TOM3'", 0x1D56C1, {0x81, 0xF9, 0x54, 0x4F, 0x4D, 0x33}},
        {"grade em +0x20", 0x1D5CF4, {0x49, 0x8B, 0x4F, 0x20, 0x48, 0x85, 0xC9}},
    };
    static const std::vector<ByteSignature> hello = {
        {"prólogo ShowSubtitle", kShowSubtitleRva, {0x48, 0x89, 0x5C, 0x24, 0x18}},
    };
    static const std::vector<ByteSignature> head = {
        {"prólogo update do PlayerCharacter", kPlayerUpdateRva, {0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x10, 0x55, 0x53}},
    };
    switch (c) {
        case Capability::FaceBase: return face;
        case Capability::LipV1Speech: return speech;
        case Capability::LipV1Modifiers: return modifiers;
        case Capability::Tom3: return tom3;
        case Capability::Hello: return hello;
        case Capability::HeadTracking: return head;
    }
    return face;
}

std::optional<uint32_t> RipTarget(const ImageReader& read, uint32_t rva, uint32_t dispOffset, uint32_t len) {
    int32_t disp = 0;
    if (!read(rva + dispOffset, &disp, 4)) return std::nullopt;
    const int64_t t = static_cast<int64_t>(rva) + len + disp;
    if (t < 0 || t > 0xFFFFFFFFll) return std::nullopt;
    return static_cast<uint32_t>(t);
}

CapabilityCheck Verify(Capability c, const ImageReader& read) {
    char buf[256];
    for (const auto& s : SignaturesFor(c)) {
        std::vector<uint8_t> got(s.bytes.size());
        if (!read(s.rva, got.data(), got.size())) {
            std::snprintf(buf, sizeof(buf), "%s: RVA 0x%X fora da imagem", s.what, s.rva);
            return {false, buf};
        }
        if (got != s.bytes) {
            std::string hex;
            for (uint8_t b : got) {
                char h[4];
                std::snprintf(h, sizeof(h), "%02X ", b);
                hex += h;
            }
            std::snprintf(buf, sizeof(buf), "%s: bytes em 0x%X divergem (%s)", s.what, s.rva, hex.c_str());
            return {false, buf};
        }
    }
    // Alvos derivados: as instruções precisam apontar exatamente para as tabelas/rotinas.
    auto expect = [&](uint32_t rva, uint32_t off, uint32_t len, uint32_t want, const char* what) -> CapabilityCheck {
        auto t = RipTarget(read, rva, off, len);
        if (!t || *t != want) {
            std::snprintf(buf, sizeof(buf), "%s: alvo 0x%X != 0x%X", what, t ? *t : 0u, want);
            return {false, buf};
        }
        return {true, {}};
    };
    if (c == Capability::LipV1Speech) return expect(0x1D73A8, 3, 7, kSpeechTableRva, "lea da tabela de fala");
    if (c == Capability::LipV1Modifiers) {
        auto a = expect(0x1D74F7, 3, 7, kModifierTableRva, "lea da tabela de modificadores");
        if (!a.ok) return a;
        return expect(0x1D61AE, 1, 5, kModifierConverterRva, "chamada do conversor de modificadores");
    }
    return {true, {}};
}

}  // namespace ah::fo4og
