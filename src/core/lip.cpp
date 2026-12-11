#include "core/lip.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ah {

namespace {

bool FiniteAll(const std::vector<float>& v) {
    for (float f : v) {
        if (!std::isfinite(f)) return false;
    }
    return true;
}

// Prefixo comum: [u32 versão|"TOM3"] [u32 tamanho] [u32 formato].
// LIP v1 denso: formato 12, tamanho = total - 12, depois
//   u8 tipo(2) u32 quadros u32 reservado(0) u32 canaisDeFala(43) e quadros×60 float.
Result<LipTrack> ParseV1Dense(ByteReader& r, size_t total, uint32_t declaredSize) {
    if (declaredSize != total - 12) return Result<LipTrack>::Fail("LIP v1 denso: tamanho declarado não confere");
    uint8_t kind = 0;
    uint32_t frames = 0, reserved = 0, speech = 0;
    if (!r.U8(kind) || !r.U32(frames) || !r.U32(reserved) || !r.U32(speech)) {
        return Result<LipTrack>::Fail("LIP v1 denso: cabeçalho truncado");
    }
    if (kind != 2) return Result<LipTrack>::Fail("LIP v1 denso: tipo de bloco desconhecido");
    if (reserved != 0) return Result<LipTrack>::Fail("LIP v1 denso: campo reservado não nulo");
    if (speech != kLipV1SpeechChannels) return Result<LipTrack>::Fail("LIP v1 denso: contagem de canais inesperada");
    if (frames == 0 || frames > kLipMaxFrames) return Result<LipTrack>::Fail("LIP v1 denso: contagem de quadros inválida");
    const uint64_t need = static_cast<uint64_t>(frames) * kLipV1Channels * 4;
    if (need != r.Remaining()) return Result<LipTrack>::Fail("LIP v1 denso: tamanho de dados não confere");
    LipTrack t;
    t.kind = LipKind::V1Dense;
    t.frames = frames;
    t.channels = kLipV1Channels;
    t.values.resize(static_cast<size_t>(frames) * kLipV1Channels);
    for (auto& v : t.values) r.F32(v);
    if (!FiniteAll(t.values)) return Result<LipTrack>::Fail("LIP v1 denso: valor não finito");
    return Result<LipTrack>::Ok(std::move(t));
}

// LIP v1 formato 13 (LipGenerator): a grade de quadros comprimida por corridas de
// bytes zero. Byte != 0 é literal; 0x00 + u16 N expande N bytes zero. O tamanho
// declarado é o expandido + 16. Grade: u32 quadros, u32 quadro inicial, u32 43,
// depois quadros × (60 ou 43) floats.
Result<LipTrack> ParseV1CompressedGrid(ByteReader r, uint32_t declared) {
    if (declared < 28 || declared > 32u * 1024u * 1024u)
        return Result<LipTrack>::Fail("LIP v1 grid: invalid expanded size");
    const size_t expected = declared - 16;
    std::vector<uint8_t> bytes;
    bytes.reserve(expected);
    while (!r.AtEnd() && bytes.size() < expected) {
        uint8_t b = 0;
        r.U8(b);
        if (b != 0) {
            bytes.push_back(b);
        } else {
            uint16_t count = 0;
            if (!r.U16(count) || count == 0 || count > expected - bytes.size())
                return Result<LipTrack>::Fail("LIP v1 grid: invalid zero run");
            bytes.resize(bytes.size() + count, 0);
        }
    }
    if (!r.AtEnd() || bytes.size() != expected)
        return Result<LipTrack>::Fail("LIP v1 grid: size mismatch");

    ByteReader grid(bytes.data(), bytes.size());
    uint32_t frames = 0, first = 0, speech = 0;
    if (!grid.U32(frames) || !grid.U32(first) || !grid.U32(speech) ||
        !frames || frames > kLipMaxFrames || speech != kLipV1SpeechChannels)
        return Result<LipTrack>::Fail("LIP v1 grid: invalid header");

    unsigned stride = kLipV1Channels;
    if (grid.Remaining() == static_cast<uint64_t>(frames) * kLipV1SpeechChannels * 4)
        stride = kLipV1SpeechChannels;
    else if (grid.Remaining() != static_cast<uint64_t>(frames) * stride * 4)
        return Result<LipTrack>::Fail("LIP v1 grid: invalid frame size");

    LipTrack track;
    track.kind = LipKind::V1Sparse;
    track.frames = frames;
    std::memcpy(&track.firstFrame, &first, sizeof(first));
    track.channels = kLipV1Channels;
    track.values.resize(static_cast<size_t>(frames) * track.channels);
    for (uint32_t frame = 0; frame < frames; ++frame) {
        for (unsigned channel = 0; channel < stride; ++channel) {
            float& weight = track.values[static_cast<size_t>(frame) * track.channels + channel];
            if (!grid.F32(weight) || !std::isfinite(weight))
                return Result<LipTrack>::Fail("LIP v1 grid: invalid weight");
        }
    }
    return Result<LipTrack>::Ok(std::move(track));
}

// TOM3: "TOM3" u32 tamanho(total-12) u32 12 u32 quadros u32 0 u32 pesos(53) e quadros×53 float.
Result<LipTrack> ParseTom3(ByteReader& r, size_t total) {
    uint32_t declared = 0, fmt = 0, frames = 0, reserved = 0, weights = 0;
    if (!r.U32(declared) || !r.U32(fmt) || !r.U32(frames) || !r.U32(reserved) || !r.U32(weights)) {
        return Result<LipTrack>::Fail("TOM3: cabeçalho truncado");
    }
    if (declared != total - 12) return Result<LipTrack>::Fail("TOM3: tamanho declarado não confere");
    if (fmt != 12 || reserved != 0) return Result<LipTrack>::Fail("TOM3: variante desconhecida");
    if (weights != kTom3Weights) return Result<LipTrack>::Fail("TOM3: contagem de pesos inesperada");
    if (frames == 0 || frames > kLipMaxFrames) return Result<LipTrack>::Fail("TOM3: contagem de quadros inválida");
    if (static_cast<uint64_t>(frames) * weights * 4 != r.Remaining()) return Result<LipTrack>::Fail("TOM3: tamanho de dados não confere");
    LipTrack t;
    t.kind = LipKind::Tom3;
    t.frames = frames;
    t.channels = kTom3Weights;
    t.values.resize(static_cast<size_t>(frames) * weights);
    for (auto& v : t.values) r.F32(v);
    if (!FiniteAll(t.values)) return Result<LipTrack>::Fail("TOM3: valor não finito");
    return Result<LipTrack>::Ok(std::move(t));
}

}  // namespace

Result<LipTrack> ParseLip(const uint8_t* data, size_t size) {
    ByteReader r(data, size);
    if (size < 12) return Result<LipTrack>::Fail("LIP curto demais");
    char magic[4];
    r.FourCC(magic);
    if (FourCCEquals(magic, "TOM3")) return ParseTom3(r, size);
    r.Seek(0);
    uint32_t version = 0, declared = 0, format = 0;
    r.U32(version);
    r.U32(declared);
    r.U32(format);
    if (version != 1) return Result<LipTrack>::Fail("LIP: versão desconhecida");
    if (format == 12) return ParseV1Dense(r, size, declared);
    if (format == 13) return ParseV1CompressedGrid(r, declared);
    return Result<LipTrack>::Fail("LIP v1: variante de formato desconhecida");
}

static inline float Clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

bool SampleLipRaw(const LipTrack& track, double t, std::vector<float>& out) {
    out.assign(track.channels, 0.0f);
    if (track.frames == 0 || !(t >= 0.0)) return false;
    const double pos = t * track.fps - track.firstFrame;
    if (!std::isfinite(pos) || pos < 0.0 || pos >= track.frames) return false;
    const uint32_t f0 = static_cast<uint32_t>(pos);
    const uint32_t f1 = std::min(f0 + 1, track.frames - 1);
    const float k = static_cast<float>(pos - f0);
    for (uint32_t c = 0; c < track.channels; ++c) out[c] = track.At(f0, c) * (1.0f - k) + (f0 == f1 ? 0.0f : track.At(f1, c)) * k;
    return true;
}

bool ConvertLipToFace(LipKind kind, const float* raw, size_t count, const LipConversionTables& tables,
                      uint32_t poseSet, FaceWeights& out) {
    out.fill(0.0f);
    if (kind == LipKind::Tom3) {
        if (count < static_cast<size_t>(kTom3Weights)) return false;
        for (int i = 0; i < kTom3Weights; ++i) out[i] = std::isfinite(raw[i]) ? Clamp01(raw[i]) : 0.0f;
        out[kFaceMorphCount - 1] = 0.0f;  // contribuição 53 neutra
        return true;
    }
    if (count < static_cast<size_t>(kLipV1Channels)) return false;
    if (poseSet >= static_cast<uint32_t>(kLipPoseSets)) return false;
    if (!tables.speechValid || tables.speech.size() != LipConversionTables::kSpeechFloats) return false;
    double acc[kFaceMorphCount] = {};
    const float* sp = tables.speech.data() + static_cast<size_t>(poseSet) * kLipV1SpeechChannels * kFaceMorphCount;
    for (int c = 0; c < kLipV1SpeechChannels; ++c) {
        const float w = raw[c];
        if (!std::isfinite(w) || w == 0.0f) continue;
        const float* row = sp + static_cast<size_t>(c) * kFaceMorphCount;
        for (int m = 0; m < kFaceMorphCount; ++m) {
            if (std::isfinite(row[m])) acc[m] += static_cast<double>(w) * row[m];
        }
    }
    if (tables.modifiersValid && tables.modifiers.size() == LipConversionTables::kModifierFloats) {
        const float* md =
            tables.modifiers.data() + static_cast<size_t>(poseSet) * kLipV1ModifierChannels * kFaceMorphCount;
        for (int c = 0; c < kLipAppliedModifiers; ++c) {
            const float w = raw[kLipV1SpeechChannels + c];
            if (!std::isfinite(w) || w == 0.0f) continue;
            const float* row = md + static_cast<size_t>(c) * kFaceMorphCount;
            for (int m = 0; m < kFaceMorphCount; ++m) {
                if (std::isfinite(row[m])) acc[m] += static_cast<double>(w) * row[m];
            }
        }
    }
    for (int m = 0; m < kFaceMorphCount; ++m) out[m] = Clamp01(static_cast<float>(acc[m]));
    return true;
}

bool LipHasUsableCurves(const LipTrack& track) {
    const uint32_t speech = track.kind == LipKind::Tom3 ? kTom3Weights : kLipV1SpeechChannels;
    for (uint32_t f = 0; f < track.frames; ++f) {
        for (uint32_t c = 0; c < speech; ++c) {
            const float v = track.At(f, c);
            if (std::isfinite(v) && v > 1e-4f) return true;
        }
        if (track.kind != LipKind::Tom3) {
            for (int j = 0; j < kLipAppliedModifiers; ++j) {
                const float v = track.At(f, kLipV1SpeechChannels + j);
                if (std::isfinite(v) && v > 1e-4f) return true;
            }
        }
    }
    return false;
}

float AmplitudeEnvelope::At(double t) const {
    if (values.empty() || !(t >= 0.0)) return 0.0f;
    const double pos = t * fps;
    const size_t i = static_cast<size_t>(pos);
    if (i + 1 >= values.size()) return i < values.size() ? values[i] : 0.0f;
    const float k = static_cast<float>(pos - i);
    return values[i] * (1.0f - k) + values[i + 1] * k;
}

AmplitudeEnvelope BuildAmplitudeEnvelope(const uint8_t* pcm, size_t bytes, uint16_t channels, uint16_t bits,
                                         uint32_t sampleRate) {
    AmplitudeEnvelope env;
    if (!pcm || channels == 0 || (bits != 8 && bits != 16) || sampleRate == 0) return env;
    const size_t frameBytes = static_cast<size_t>(channels) * (bits / 8);
    const size_t totalFrames = bytes / frameBytes;
    const size_t window = std::max<size_t>(1, static_cast<size_t>(sampleRate / env.fps));
    const size_t windows = (totalFrames + window - 1) / window;
    env.values.reserve(windows);
    // RMS por janela, ataque rápido e liberação lenta, com ganho e corte de ruído.
    float smooth = 0.0f;
    const float attack = 0.6f, release = 0.25f, noiseFloor = 0.02f, gain = 3.0f;
    for (size_t w = 0; w < windows; ++w) {
        const size_t begin = w * window;
        const size_t end = std::min(totalFrames, begin + window);
        double acc = 0.0;
        size_t n = 0;
        for (size_t f = begin; f < end; ++f) {
            for (uint16_t c = 0; c < channels; ++c) {
                const uint8_t* s = pcm + f * frameBytes + c * (bits / 8);
                double x;
                if (bits == 8) {
                    x = (static_cast<int>(s[0]) - 128) / 128.0;
                } else {
                    const int16_t v = static_cast<int16_t>(s[0] | (s[1] << 8));
                    x = v / 32768.0;
                }
                acc += x * x;
                ++n;
            }
        }
        float rms = n ? static_cast<float>(std::sqrt(acc / n)) : 0.0f;
        float target = std::max(0.0f, rms - noiseFloor) * gain;
        target = Clamp01(target);
        smooth += (target - smooth) * (target > smooth ? attack : release);
        env.values.push_back(Clamp01(smooth));
    }
    return env;
}

}  // namespace ah
