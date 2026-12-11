#include "core/audio_formats.h"

#include <cstdio>

namespace ah {

namespace {

// GUID KSDATAFORMAT_SUBTYPE_PCM {00000001-0000-0010-8000-00AA00389B71} na ordem do arquivo.
const uint8_t kPcmSubformat[16] = {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
                                   0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};

struct FmtInfo {
    uint16_t tag = 0;
    uint16_t channels = 0;
    uint32_t rate = 0;
    uint32_t avgBytes = 0;
    uint16_t blockAlign = 0;
    uint16_t bits = 0;
    bool extensiblePcm = false;
};

std::string Fmt(const char* f, unsigned long long a = 0, unsigned long long b = 0) {
    char buf[256];
    std::snprintf(buf, sizeof(buf), f, a, b);
    return buf;
}

// Percorre um RIFF já posicionado no início ("RIFF"). formType recebe "WAVE"/"XWMA".
Result<AudioClip> ParseRiff(const uint8_t* data, size_t size, bool allowXwma) {
    ByteReader r(data, size);
    char id[4];
    uint32_t riffSize = 0;
    if (!r.FourCC(id) || !FourCCEquals(id, "RIFF")) return Result<AudioClip>::Fail("cabeçalho RIFF ausente");
    if (!r.U32(riffSize)) return Result<AudioClip>::Fail("RIFF truncado");
    if (riffSize < 4) return Result<AudioClip>::Fail("RIFF com tamanho inválido");
    // riffSize conta a partir do byte 8. Nada além do arquivo pode ser declarado.
    if (static_cast<uint64_t>(riffSize) + 8 > size) {
        return Result<AudioClip>::Fail(Fmt("RIFF truncado: declara %llu bytes, arquivo tem %llu",
                                           static_cast<unsigned long long>(riffSize) + 8, size));
    }
    const size_t riffEnd = static_cast<size_t>(riffSize) + 8;
    char form[4];
    if (!r.FourCC(form)) return Result<AudioClip>::Fail("RIFF truncado");
    const bool isWave = FourCCEquals(form, "WAVE");
    const bool isXwma = FourCCEquals(form, "XWMA");
    if (!isWave && !(isXwma && allowXwma)) {
        return Result<AudioClip>::Fail(isXwma ? "XWMA avulso fora do contrato" : "tipo RIFF não suportado");
    }

    bool haveFmt = false, haveData = false, haveDpds = false;
    FmtInfo fmt;
    const uint8_t* dataPtr = nullptr;
    size_t dataSize = 0;
    std::vector<uint32_t> dpds;

    while (r.Pos() < riffEnd) {
        if (riffEnd - r.Pos() < 8) return Result<AudioClip>::Fail("cabeçalho de chunk truncado");
        char cid[4];
        uint32_t csize = 0;
        r.FourCC(cid);
        r.U32(csize);
        if (csize > riffEnd - r.Pos()) {
            return Result<AudioClip>::Fail(Fmt("chunk truncado (%llu bytes declarados, %llu restantes)", csize,
                                               riffEnd - r.Pos()));
        }
        const uint8_t* body = r.Ptr();
        if (FourCCEquals(cid, "fmt ")) {
            if (haveFmt) return Result<AudioClip>::Fail("chunk fmt duplicado");
            if (csize < 16) return Result<AudioClip>::Fail("chunk fmt curto");
            ByteReader f(body, csize);
            f.U16(fmt.tag);
            f.U16(fmt.channels);
            f.U32(fmt.rate);
            f.U32(fmt.avgBytes);
            f.U16(fmt.blockAlign);
            f.U16(fmt.bits);
            if (fmt.tag == kFormatExtensible) {
                uint16_t cb = 0, validBits = 0;
                uint32_t mask = 0;
                uint8_t sub[16];
                if (csize < 40 || !f.U16(cb) || cb < 22 || !f.U16(validBits) || !f.U32(mask) || !f.ReadBytes(sub, 16)) {
                    return Result<AudioClip>::Fail("WAVE_FORMAT_EXTENSIBLE incompleto");
                }
                if (std::memcmp(sub, kPcmSubformat, 16) != 0) return Result<AudioClip>::Fail("subformato não é PCM");
                if (validBits != fmt.bits) return Result<AudioClip>::Fail("bits válidos diferentes do container");
                fmt.extensiblePcm = true;
            }
            haveFmt = true;
        } else if (FourCCEquals(cid, "data")) {
            if (haveData) return Result<AudioClip>::Fail("chunk data duplicado");
            dataPtr = body;
            dataSize = csize;
            haveData = true;
        } else if (FourCCEquals(cid, "dpds")) {
            if (haveDpds) return Result<AudioClip>::Fail("chunk dpds duplicado");
            if (csize % 4 != 0 || csize == 0) return Result<AudioClip>::Fail("tabela dpds com tamanho inválido");
            ByteReader d(body, csize);
            dpds.resize(csize / 4);
            for (auto& v : dpds) d.U32(v);
            haveDpds = true;
        }
        r.Skip(csize);
        // Pad de alinhamento par. Um pad ausente no último chunk é tolerado.
        if ((csize & 1) && r.Pos() < riffEnd) r.Skip(1);
    }

    if (!haveFmt) return Result<AudioClip>::Fail("chunk fmt ausente");
    if (!haveData || dataSize == 0) return Result<AudioClip>::Fail("chunk data ausente ou vazio");

    AudioClip clip;
    clip.channels = fmt.channels;
    clip.sampleRate = fmt.rate;
    clip.avgBytesPerSec = fmt.avgBytes;
    clip.blockAlign = fmt.blockAlign;
    clip.bitsPerSample = fmt.bits;

    if (fmt.channels < 1 || fmt.channels > 2) return Result<AudioClip>::Fail("apenas mono ou estéreo");
    if (fmt.rate < 8000 || fmt.rate > 48000) return Result<AudioClip>::Fail("taxa fora de 8–48 kHz");

    if (isWave) {
        if (fmt.tag != kFormatPcm && !fmt.extensiblePcm) {
            return Result<AudioClip>::Fail(fmt.tag == kFormatWma2 || fmt.tag == kFormatWma3
                                               ? "WMA dentro de RIFF/WAVE não suportado"
                                               : "formato WAV não é PCM");
        }
        if (haveDpds) return Result<AudioClip>::Fail("dpds inesperado em PCM");
        if (fmt.bits != 8 && fmt.bits != 16) return Result<AudioClip>::Fail("apenas PCM 8 ou 16 bits");
        const uint32_t expectedAlign = fmt.channels * (fmt.bits / 8);
        if (fmt.blockAlign != expectedAlign) return Result<AudioClip>::Fail("blockAlign inconsistente");
        if (fmt.avgBytes != fmt.rate * expectedAlign) return Result<AudioClip>::Fail("avgBytesPerSec inconsistente");
        const size_t usable = dataSize - (dataSize % expectedAlign);  // descarta quadro parcial final
        if (usable == 0) return Result<AudioClip>::Fail("dados PCM sem quadro completo");
        clip.codec = Codec::Pcm;
        clip.formatTag = kFormatPcm;
        clip.data.assign(dataPtr, dataPtr + usable);
        clip.totalFrames = usable / expectedAlign;
    } else {
        if (fmt.tag != kFormatWma2 && fmt.tag != kFormatWma3) return Result<AudioClip>::Fail("XWMA sem WMA2/WMA3");
        if (!haveDpds) return Result<AudioClip>::Fail("XWMA sem tabela dpds");
        if (fmt.blockAlign == 0 || fmt.avgBytes == 0) return Result<AudioClip>::Fail("XWMA com fmt inválido");
        if (dataSize % fmt.blockAlign != 0) return Result<AudioClip>::Fail("dados XWMA não são múltiplos do pacote");
        const size_t packets = dataSize / fmt.blockAlign;
        if (packets != dpds.size()) {
            return Result<AudioClip>::Fail(Fmt("dpds tem %llu entradas para %llu pacotes", dpds.size(), packets));
        }
        for (size_t i = 0; i < dpds.size(); ++i) {
            if (dpds[i] == 0 || (i > 0 && dpds[i] <= dpds[i - 1])) {
                return Result<AudioClip>::Fail("dpds não é estritamente crescente");
            }
        }
        const uint32_t decodedFrameBytes = static_cast<uint32_t>(fmt.channels) * 2u;  // saída 16 bits
        clip.codec = Codec::Xwma;
        clip.formatTag = fmt.tag;
        clip.bitsPerSample = 16;
        clip.data.assign(dataPtr, dataPtr + dataSize);
        clip.dpds = std::move(dpds);
        clip.totalFrames = clip.dpds.back() / decodedFrameBytes;
        if (clip.totalFrames == 0) return Result<AudioClip>::Fail("XWMA sem amostras decodificadas");
    }
    clip.durationSec = static_cast<double>(clip.totalFrames) / static_cast<double>(clip.sampleRate);
    return Result<AudioClip>::Ok(std::move(clip));
}

}  // namespace

Result<AudioClip> ParseWav(const uint8_t* data, size_t size, const AudioLimits& limits) {
    if (size > limits.maxWavBytes) return Result<AudioClip>::Fail("WAV acima do limite configurado");
    return ParseRiff(data, size, /*allowXwma=*/false);
}

Result<AudioClip> ParseFuz(const uint8_t* data, size_t size, const AudioLimits& limits) {
    if (size > limits.maxFuzBytes) return Result<AudioClip>::Fail("FUZ acima do limite configurado");
    ByteReader r(data, size);
    char magic[4];
    uint32_t version = 0, lipSize = 0;
    if (!r.FourCC(magic) || !FourCCEquals(magic, "FUZE")) return Result<AudioClip>::Fail("cabeçalho FUZE ausente");
    if (!r.U32(version) || !r.U32(lipSize)) return Result<AudioClip>::Fail("cabeçalho FUZ truncado");
    if (version != 1) return Result<AudioClip>::Fail("versão FUZ não suportada");
    if (lipSize > r.Remaining()) return Result<AudioClip>::Fail("bloco LIP do FUZ truncado");
    const uint8_t* lip = r.Ptr();
    r.Skip(lipSize);
    if (r.Remaining() < 12) return Result<AudioClip>::Fail("FUZ sem áudio");
    auto res = ParseRiff(r.Ptr(), r.Remaining(), /*allowXwma=*/true);
    if (!res.ok) {
        res.error = "áudio do FUZ: " + res.error;
        return res;
    }
    res.value.fromFuz = true;
    res.value.embeddedLip.assign(lip, lip + lipSize);
    return res;
}

Result<AudioClip> ParseAudioFile(std::string_view fileName, const uint8_t* data, size_t size,
                                 const AudioLimits& limits) {
    if (EndsWithIgnoreCaseAscii(fileName, ".wav")) return ParseWav(data, size, limits);
    if (EndsWithIgnoreCaseAscii(fileName, ".fuz")) return ParseFuz(data, size, limits);
    return Result<AudioClip>::Fail("extensão não suportada (use .wav ou .fuz)");
}

}  // namespace ah
