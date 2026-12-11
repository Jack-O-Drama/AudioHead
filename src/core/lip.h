// Leitura de LIP do Fallout 4 OG (v1 denso, v1 esparso e TOM3) e conversão para
// o buffer facial de 54 pesos.
//
// Layouts documentados a partir das amostras de diagnóstico do projeto
// (docs/LIP_FORMAT.md). Variantes que não batem com o layout observado são
// rejeitadas em vez de interpretadas por palpite.
#pragma once

#include <array>

#include "core/common.h"

namespace ah {

constexpr int kLipV1SpeechChannels = 43;
constexpr int kLipV1ModifierChannels = 17;
constexpr int kLipV1Channels = kLipV1SpeechChannels + kLipV1ModifierChannels;  // 60 por quadro
constexpr int kTom3Weights = 53;
constexpr int kFaceMorphCount = 54;  // buffer facial; o último morph extra fica neutro
constexpr float kLipFps = 30.0f;     // observado: 240 quadros para 8,0 s
constexpr uint32_t kLipMaxFrames = 30u * 60u * 20u;  // 20 minutos

enum class LipKind { V1Dense, V1Sparse, Tom3 };

struct LipTrack {
    LipKind kind = LipKind::V1Dense;
    float fps = kLipFps;
    uint32_t frames = 0;
    int32_t firstFrame = 0;
    uint32_t channels = 0;       // 60 (v1) ou 53 (TOM3)
    std::vector<float> values;   // frames × channels, ordem quadro-maior

    float At(uint32_t frame, uint32_t channel) const { return values[static_cast<size_t>(frame) * channels + channel]; }
    double DurationSec() const { return frames / static_cast<double>(fps); }
};

Result<LipTrack> ParseLip(const uint8_t* data, size_t size);

using FaceWeights = std::array<float, kFaceMorphCount>;
constexpr int kJawOpenMorph = 2;  // índice 2 do buffer facial (FaceGen+0xF8)
constexpr int kLipPoseSets = 2;   // PoseSet observado: 0 ou 1
constexpr int kLipAppliedModifiers = 8;

// Tabelas do próprio runtime (copiadas da imagem do jogo após verificação):
//   fala:        [pose][43][54]  (stride 43*54 entre poses)
//   modificador: [pose][17][54]  (stride 17*54 entre poses)
struct LipConversionTables {
    bool speechValid = false;
    bool modifiersValid = false;
    std::vector<float> speech;     // kLipPoseSets * 43 * 54
    std::vector<float> modifiers;  // kLipPoseSets * 17 * 54
    static constexpr size_t kSpeechFloats = static_cast<size_t>(kLipPoseSets) * kLipV1SpeechChannels * kFaceMorphCount;
    static constexpr size_t kModifierFloats = static_cast<size_t>(kLipPoseSets) * kLipV1ModifierChannels * kFaceMorphCount;
};

// Valores brutos dos canais da trilha no tempo t (segundos), interpolados entre
// quadros. out recebe track.channels valores. false se t estiver fora da trilha.
bool SampleLipRaw(const LipTrack& track, double t, std::vector<float>& out);

// Converte canais brutos para os 54 pesos faciais.
//  - TOM3: contribuições 0..52 copiadas; 53 neutro.
//  - LIP v1: soma peso[c] * fala[pose][c][m] (c < 43) e
//            peso[43+c] * modificador[pose][c][m] (c < 8, só se as tabelas de modificador forem válidas).
//    PoseSet fora de 0..1 ou tabela de fala inválida => false.
// Pesos e entradas não finitos são ignorados; o resultado é limitado a [0, 1].
bool ConvertLipToFace(LipKind kind, const float* raw, size_t count, const LipConversionTables& tables,
                      uint32_t poseSet, FaceWeights& out);

// Há algum canal que contribua (fala + 8 primeiros modificadores, ou TOM3 0..52)?
bool LipHasUsableCurves(const LipTrack& track);

// ------------------------------------------------------------------ amplitude
// Envelope de amplitude suavizado (aproximação para JawOpen quando não há curva).
struct AmplitudeEnvelope {
    float fps = kLipFps;
    std::vector<float> values;  // 0..1 por quadro
    float At(double t) const;
};

// Só PCM. 8 bits é sem sinal, 16 bits com sinal (little-endian).
AmplitudeEnvelope BuildAmplitudeEnvelope(const uint8_t* pcm, size_t bytes, uint16_t channels, uint16_t bits,
                                         uint32_t sampleRate);

}  // namespace ah
