// Parsers de WAV RIFF PCM e FUZ v1 (com LIP opcional e áudio PCM ou xWMA).
// Todo tamanho é validado antes de copiar dados; nada é decodificado aqui: o
// backend (XAudio2) recebe PCM ou pacotes xWMA com a tabela dpds já validada.
#pragma once

#include <memory>

#include "core/common.h"

namespace ah {

enum class Codec { Pcm, Xwma };

constexpr uint16_t kFormatPcm = 0x0001;
constexpr uint16_t kFormatExtensible = 0xFFFE;
constexpr uint16_t kFormatWma2 = 0x0161;  // WMAUDIO2
constexpr uint16_t kFormatWma3 = 0x0162;  // WMAUDIO3 (WMA Pro)

struct AudioClip {
    Codec codec = Codec::Pcm;
    uint16_t formatTag = kFormatPcm;  // tag efetiva entregue ao backend (PCM = 1)
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    uint16_t blockAlign = 0;
    uint32_t avgBytesPerSec = 0;
    std::vector<uint8_t> data;    // amostras PCM ou pacotes xWMA
    std::vector<uint32_t> dpds;   // xWMA: bytes decodificados acumulados por pacote
    uint64_t totalFrames = 0;     // quadros de amostra (por canal)
    double durationSec = 0.0;
    bool fromFuz = false;
    std::vector<uint8_t> embeddedLip;  // FUZ: bloco LIP (pode estar vazio)
};

struct AudioLimits {
    size_t maxWavBytes = 32u * 1024u * 1024u;
    size_t maxFuzBytes = 32u * 1024u * 1024u;
};

// Arquivo WAV solto: RIFF/WAVE com PCM 8 ou 16 bits, mono ou estéreo, 8–48 kHz.
Result<AudioClip> ParseWav(const uint8_t* data, size_t size, const AudioLimits& limits = {});

// FUZ v1: "FUZE", versão 1, tamanho do LIP, LIP, depois RIFF/WAVE PCM ou RIFF/XWMA (WMA2/WMA3 + dpds).
Result<AudioClip> ParseFuz(const uint8_t* data, size_t size, const AudioLimits& limits = {});

// Escolhe o parser pela extensão (.wav/.fuz). Outras extensões falham.
Result<AudioClip> ParseAudioFile(std::string_view fileName, const uint8_t* data, size_t size,
                                 const AudioLimits& limits = {});

}  // namespace ah
