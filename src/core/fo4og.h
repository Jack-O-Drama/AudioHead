// Evidência de runtime do Fallout 4 OG 1.10.163 usada para habilitar recursos.
// Todos os endereços são RVAs (somados à base do módulo). Cada capacidade só é
// ligada se TODAS as assinaturas de bytes conferirem na imagem carregada; caso
// contrário a capacidade fica desligada e o motivo vai para o log.
#pragma once

#include <functional>
#include <optional>

#include "core/common.h"

namespace ah::fo4og {

constexpr const char* kImageSha256 = "55F57947DB9E05575122FAE1088F0B0247442F11E566B56036CAA0AC93329C36";

// --- FaceGen
constexpr uint32_t kActorMiddleProcess = 0x300;   // Actor -> processo
constexpr uint32_t kProcessMiddleHigh = 0x08;     // processo -> middle-high
constexpr uint32_t kMiddleHighFaceGen = 0x3C8;    // middle-high -> FaceGen
constexpr uint32_t kFaceGenVtableRva = 0x2CE9C58;
constexpr uint32_t kFaceGenWeights = 0xF0;        // 54 floats; JawOpen = índice 2 (+0xF8)
constexpr uint32_t kFaceGenLock = 0x2B4;          // SimpleLock
constexpr uint32_t kFaceGenPoseSet = 0x2DC;       // u32, 0 ou 1
constexpr uint32_t kActorIsTalkingVtblOffset = 0x270;  // bytes
constexpr uint32_t kActorDialogueFlags = 0x440;   // bit 3
constexpr uint8_t kActorDialogueBit = 1u << 3;

// --- tabelas de conversão LIP v1
constexpr uint32_t kSpeechTableRva = 0x58D5640;
constexpr uint32_t kModifierTableRva = 0x58D9ED0;
constexpr uint32_t kModifierConverterRva = 0x1D74D0;

// --- Hello (ShowSubtitle)
constexpr uint32_t kShowSubtitleRva = 0x012B2F70;
constexpr size_t kShowSubtitleRelocated = 5;  // 48 89 5C 24 18 = mov [rsp+18h], rbx

// --- headtracking
constexpr uint32_t kPlayerVtableRva = 0x02D438E8;
constexpr uint32_t kPlayerUpdateSlot = 0xCF;
constexpr uint32_t kPlayerUpdateRva = 0x00E9D530;
constexpr uint32_t kNiAVObjectUpdateSlot = 0x36;

enum class Capability { FaceBase, LipV1Speech, LipV1Modifiers, Tom3, Hello, HeadTracking };
const char* CapabilityName(Capability c);

struct ByteSignature {
    const char* what;
    uint32_t rva;
    std::vector<uint8_t> bytes;
};

// Leitura de bytes da imagem por RVA; false se fora da imagem.
using ImageReader = std::function<bool(uint32_t rva, void* dst, size_t n)>;

struct CapabilityCheck {
    bool ok = false;
    std::string reason;  // vazio quando ok
};

const std::vector<ByteSignature>& SignaturesFor(Capability c);

// Confere bytes e os alvos RIP-relativos derivados (tabelas e chamadas).
CapabilityCheck Verify(Capability c, const ImageReader& read);

// Alvo de instrução RIP-relativa: rva + len + disp32 (lido em rva + dispOffset).
std::optional<uint32_t> RipTarget(const ImageReader& read, uint32_t rva, uint32_t dispOffset, uint32_t len);

}  // namespace ah::fo4og
