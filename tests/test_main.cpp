// Testes locais do núcleo do AudioHead (sem jogo).
// Uso: audiohead_tests [pasta_com_amostras_do_usuario]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <random>
#include <set>
#include <thread>
#include <atomic>

#include "core/audio_formats.h"
#include "core/compat.h"
#include "core/config.h"
#include "core/engine.h"
#include "core/fo4og.h"
#include "core/sha256.h"
#include "core/folder_picker.h"
#include "core/head_rig.h"
#include "core/lip.h"
#include "core/paths.h"
#include "fakes.h"

using namespace ah;
using namespace ah::test;

static int g_failures = 0, g_checks = 0;
static std::string g_current;
#define CHECK(cond)                                                                     \
    do {                                                                                \
        ++g_checks;                                                                     \
        if (!(cond)) {                                                                  \
            ++g_failures;                                                               \
            std::printf("  FALHA [%s] %s:%d: %s\n", g_current.c_str(), __FILE__, __LINE__, #cond); \
        }                                                                               \
    } while (0)

static std::vector<std::pair<std::string, std::function<void()>>>& Registry() {
    static std::vector<std::pair<std::string, std::function<void()>>> r;
    return r;
}
struct Reg {
    Reg(const char* n, std::function<void()> f) { Registry().push_back({n, std::move(f)}); }
};
#define TEST(name)                       \
    static void name();                  \
    static Reg reg_##name(#name, name);  \
    static void name()

static std::string g_userSamples;   // amostras de diagnóstico do usuário (opcional)
static std::string g_ownSamples;    // samples/Data gerado por tools/make_test_assets.py

static std::vector<uint8_t> ReadAll(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

// ------------------------------------------------------------------ geradores
static std::vector<uint8_t> MakeWav(uint16_t ch, uint32_t rate, uint16_t bits, size_t frames, uint16_t tag = 1) {
    std::vector<uint8_t> pcm(frames * ch * (bits / 8));
    for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = static_cast<uint8_t>(i * 37);
    auto u16 = [](std::vector<uint8_t>& v, uint16_t x) { v.push_back(x & 0xFF); v.push_back(x >> 8); };
    auto u32 = [](std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back((x >> (8 * i)) & 0xFF); };
    std::vector<uint8_t> body = {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
    u32(body, 16);
    u16(body, tag);
    u16(body, ch);
    u32(body, rate);
    u32(body, rate * ch * (bits / 8));
    u16(body, static_cast<uint16_t>(ch * (bits / 8)));
    u16(body, bits);
    body.insert(body.end(), {'d', 'a', 't', 'a'});
    u32(body, static_cast<uint32_t>(pcm.size()));
    body.insert(body.end(), pcm.begin(), pcm.end());
    if (pcm.size() & 1) body.push_back(0);
    std::vector<uint8_t> out = {'R', 'I', 'F', 'F'};
    u32(out, static_cast<uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

static std::vector<uint8_t> MakeFuz(const std::vector<uint8_t>& lip, const std::vector<uint8_t>& audio) {
    std::vector<uint8_t> out = {'F', 'U', 'Z', 'E', 1, 0, 0, 0};
    const uint32_t n = static_cast<uint32_t>(lip.size());
    for (int i = 0; i < 4; ++i) out.push_back((n >> (8 * i)) & 0xFF);
    out.insert(out.end(), lip.begin(), lip.end());
    out.insert(out.end(), audio.begin(), audio.end());
    return out;
}


// Tabelas sintéticas SÓ para testes: fala c -> morph c (pose 0) ou c+1 (pose 1);
// modificador c -> morph 43+c. O plugin real copia as tabelas da imagem do jogo.
static LipConversionTables TestTables() {
    LipConversionTables t;
    t.speech.assign(LipConversionTables::kSpeechFloats, 0.0f);
    t.modifiers.assign(LipConversionTables::kModifierFloats, 0.0f);
    for (int pose = 0; pose < 2; ++pose) {
        for (int c = 0; c < 43; ++c) {
            const int m = (c + pose) % 54;
            t.speech[(static_cast<size_t>(pose) * 43 + c) * 54 + m] = 1.0f;
        }
        for (int c = 0; c < 17; ++c) {
            const int m = 43 + (c % 11);
            t.modifiers[(static_cast<size_t>(pose) * 17 + c) * 54 + m] = 1.0f;
        }
    }
    t.speechValid = t.modifiersValid = true;
    return t;
}

// ================================================================== caminhos
TEST(paths_normalize) {
    CHECK(NormalizeDataRelative("Sound/FX/a.wav").value_or("") == "Sound\\FX\\a.wav");
    CHECK(NormalizeDataRelative("Sound\\FX\\a.wav").value_or("") == "Sound\\FX\\a.wav");
    CHECK(NormalizeDataRelative("Sound/FX/").value_or("") == "Sound\\FX");
    CHECK(NormalizeDataRelative("Sound/Fala ção/a.wav").has_value());
    CHECK(!NormalizeDataRelative(""));
    CHECK(!NormalizeDataRelative("C:\\Windows\\a.wav"));
    CHECK(!NormalizeDataRelative("\\\\server\\share\\a.wav"));
    CHECK(!NormalizeDataRelative("/etc/passwd"));
    CHECK(!NormalizeDataRelative("Sound/../../x.wav"));
    CHECK(!NormalizeDataRelative("Sound/./x.wav"));
    CHECK(!NormalizeDataRelative("Sound//x.wav"));
    CHECK(!NormalizeDataRelative("Sound/a?.wav"));
    CHECK(!NormalizeDataRelative("Sound/CON.wav"));
    CHECK(!NormalizeDataRelative("Sound/nul"));
    CHECK(!NormalizeDataRelative("Sound/com1.txt"));
    CHECK(!NormalizeDataRelative("Sound/a.wav:stream"));
    CHECK(!NormalizeDataRelative("Sound/trail."));
    CHECK(!NormalizeDataRelative(std::string("Sound/a\x01.wav")));
    CHECK(!NormalizeDataRelative(std::string("Sound/\xC3\x28.wav")));  // UTF-8 inválido
    CHECK(!NormalizeDataRelative(std::string(300, 'a')));
    CHECK(IsSafeComponent("Combat"));
    CHECK(!IsSafeComponent("Combat/Sub"));
    CHECK(!IsSafeComponent(".."));
}

// ================================================================== WAV
TEST(wav_accepts_supported_formats) {
    for (uint16_t ch : {1, 2}) {
        for (uint16_t bits : {8, 16}) {
            for (uint32_t rate : {8000u, 11025u, 22050u, 44100u, 48000u}) {
                auto w = MakeWav(ch, rate, bits, 1000);
                auto r = ParseWav(w.data(), w.size());
                CHECK(r.ok);
                CHECK(r.value.totalFrames == 1000);
                CHECK(std::fabs(r.value.durationSec - 1000.0 / rate) < 1e-9);
            }
        }
    }
}

TEST(wav_rejects_unsupported) {
    auto bad = [](std::vector<uint8_t> w) { return !ParseWav(w.data(), w.size()).ok; };
    CHECK(bad(MakeWav(3, 22050, 16, 100)));      // 3 canais
    CHECK(bad(MakeWav(1, 7999, 16, 100)));       // taxa baixa
    CHECK(bad(MakeWav(1, 48001, 16, 100)));      // taxa alta
    CHECK(bad(MakeWav(1, 22050, 24, 100)));      // 24 bits
    CHECK(bad(MakeWav(1, 22050, 16, 100, 3)));   // float
    CHECK(bad(MakeWav(1, 22050, 16, 100, 0x161)));  // WMA em WAVE
    CHECK(bad(MakeWav(1, 22050, 16, 0)));        // sem dados
    AudioLimits small;
    small.maxWavBytes = 100;
    auto w = MakeWav(1, 22050, 16, 1000);
    CHECK(!ParseWav(w.data(), w.size(), small).ok);  // limite configurável
}

TEST(wav_truncation_and_overflow) {
    auto w = MakeWav(2, 44100, 16, 500);
    // Todo prefixo menor que o RIFF declarado falha sem ler fora do buffer.
    for (size_t n = 0; n < w.size(); ++n) CHECK(!ParseWav(w.data(), n).ok);
    CHECK(ParseWav(w.data(), w.size()).ok);
    // Chunk data declarando 0xFFFFFFFF.
    auto o = w;
    o[40] = o[41] = o[42] = o[43] = 0xFF;
    CHECK(!ParseWav(o.data(), o.size()).ok);
    // RIFF declarando além do arquivo.
    auto r = w;
    r[4] = r[5] = r[6] = 0xFF;
    r[7] = 0x7F;
    CHECK(!ParseWav(r.data(), r.size()).ok);
    // Bytes aleatórios: só não pode quebrar (ASan acusa leitura inválida).
    std::mt19937 rng(7);
    for (int i = 0; i < 3000; ++i) {
        auto f = w;
        for (int k = 0; k < 6; ++k) f[rng() % f.size()] = static_cast<uint8_t>(rng());
        ParseWav(f.data(), f.size());
    }
}

TEST(fuz_with_pcm_and_lip) {
    auto wav = MakeWav(1, 22050, 16, 2205);
    std::vector<uint8_t> lip = {1, 2, 3};
    auto f = MakeFuz(lip, wav);
    auto r = ParseFuz(f.data(), f.size());
    CHECK(r.ok);
    CHECK(r.value.fromFuz && r.value.embeddedLip == lip && r.value.codec == Codec::Pcm);
    for (size_t n = 0; n < f.size(); ++n) CHECK(!ParseFuz(f.data(), n).ok);
    auto bigLip = f;
    bigLip[8] = bigLip[9] = 0xFF;  // lipSize maior que o arquivo
    CHECK(!ParseFuz(bigLip.data(), bigLip.size()).ok);
    auto v2 = f;
    v2[4] = 2;
    CHECK(!ParseFuz(v2.data(), v2.size()).ok);
    // XWM avulso (RIFF/XWMA fora de FUZ) fica fora do contrato.
    std::vector<uint8_t> xwm = wav;
    std::memcpy(&xwm[8], "XWMA", 4);
    CHECK(!ParseWav(xwm.data(), xwm.size()).ok);
    CHECK(!ParseAudioFile("a.xwm", xwm.data(), xwm.size()).ok);
}

static std::vector<uint8_t> MakeXwmaFuz(uint32_t packets, uint16_t align, std::vector<uint32_t> dpds) {
    auto u16 = [](std::vector<uint8_t>& v, uint16_t x) { v.push_back(x & 0xFF); v.push_back(x >> 8); };
    auto u32 = [](std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back((x >> (8 * i)) & 0xFF); };
    std::vector<uint8_t> b = {'X', 'W', 'M', 'A', 'f', 'm', 't', ' '};
    u32(b, 18);
    u16(b, 0x161);
    u16(b, 1);
    u32(b, 44100);
    u32(b, 6000);
    u16(b, align);
    u16(b, 16);
    u16(b, 0);
    b.insert(b.end(), {'d', 'p', 'd', 's'});
    u32(b, static_cast<uint32_t>(dpds.size() * 4));
    for (auto d : dpds) u32(b, d);
    b.insert(b.end(), {'d', 'a', 't', 'a'});
    u32(b, packets * align);
    b.resize(b.size() + packets * align, 0xAB);
    std::vector<uint8_t> riff = {'R', 'I', 'F', 'F'};
    u32(riff, static_cast<uint32_t>(b.size()));
    riff.insert(riff.end(), b.begin(), b.end());
    return MakeFuz({}, riff);
}

TEST(fuz_xwma_dpds_validation) {
    auto ok = MakeXwmaFuz(3, 2230, {30464, 46592, 62464});
    auto r = ParseFuz(ok.data(), ok.size());
    CHECK(r.ok);
    CHECK(r.value.codec == Codec::Xwma && r.value.dpds.size() == 3);
    CHECK(r.value.totalFrames == 62464 / 2);
    CHECK(!ParseFuz(MakeXwmaFuz(3, 2230, {30464, 46592}).data(), MakeXwmaFuz(3, 2230, {30464, 46592}).size()).ok);
    auto dec = MakeXwmaFuz(3, 2230, {30464, 20000, 62464});
    CHECK(!ParseFuz(dec.data(), dec.size()).ok);  // não crescente
    auto zero = MakeXwmaFuz(2, 2230, {0, 10});
    CHECK(!ParseFuz(zero.data(), zero.size()).ok);
    for (size_t n = 0; n < ok.size(); n += 7) ParseFuz(ok.data(), n);
}

// ================================================================== LIP
TEST(lip_rejects_garbage_and_truncation) {
    std::vector<uint8_t> g(64, 0x11);
    CHECK(!ParseLip(g.data(), g.size()).ok);
    CHECK(!ParseLip(g.data(), 4).ok);
    const std::string base = g_ownSamples + "/Sound/FX/AudioHeadTest/";
    for (const char* rel : {"LipWav/Fala.lip"}) {
        auto d = ReadAll(base + rel);
        CHECK(!d.empty());
        CHECK(ParseLip(d.data(), d.size()).ok);
        for (size_t n = 0; n + 1 < d.size(); n += 13) CHECK(!ParseLip(d.data(), n).ok);
    }
    std::mt19937 rng(3);
    auto d = ReadAll(base + "LipSparse/Fala.fuz");
    for (int i = 0; i < 2000; ++i) {
        auto f = d;
        for (int k = 0; k < 4; ++k) f[12 + rng() % (f.size() - 12)] = static_cast<uint8_t>(rng());
        auto a = ParseFuz(f.data(), f.size());
        if (a.ok) ParseLip(a.value.embeddedLip.data(), a.value.embeddedLip.size());
    }
}

TEST(lip_own_samples_roundtrip) {
    const std::string base = g_ownSamples + "/Sound/FX/AudioHeadTest/";
    auto dense = ReadAll(base + "LipWav/Fala.lip");
    auto dl = ParseLip(dense.data(), dense.size());
    CHECK(dl.ok && dl.value.kind == LipKind::V1Dense && dl.value.frames == 90);
    auto sfuz = ReadAll(base + "LipSparse/Fala.fuz");
    auto sa = ParseFuz(sfuz.data(), sfuz.size());
    CHECK(sa.ok);
    auto sl = ParseLip(sa.value.embeddedLip.data(), sa.value.embeddedLip.size());
    CHECK(sl.ok && sl.value.kind == LipKind::V1Sparse);
    if (dl.ok && sl.ok) {
        bool same = true;
        for (uint32_t f = 0; f < dl.value.frames; ++f) {
            for (uint32_t c = 0; c < 60; ++c) {
                const float a = dl.value.At(f, c);
                const float b = f < sl.value.frames ? sl.value.At(f, c) : 0.0f;
                if (a != b) same = false;
            }
        }
        CHECK(same);
    }
    auto tfuz = ReadAll(base + "Tom3/Fala.fuz");
    auto ta = ParseFuz(tfuz.data(), tfuz.size());
    auto tl = ParseLip(ta.value.embeddedLip.data(), ta.value.embeddedLip.size());
    CHECK(tl.ok && tl.value.kind == LipKind::Tom3 && tl.value.channels == 53);
    std::vector<float> raw;
    FaceWeights w;
    CHECK(SampleLipRaw(tl.value, 0.3, raw) && raw.size() == 53);  // 0,5 s cai entre sílabas
    CHECK(ConvertLipToFace(LipKind::Tom3, raw.data(), raw.size(), LipConversionTables{}, 7, w));  // TOM3 não usa tabelas
    CHECK(w[53] == 0.0f && w[2] > 0.0f);
    CHECK(!SampleLipRaw(tl.value, 99.0, raw));
    CHECK(LipHasUsableCurves(tl.value) && LipHasUsableCurves(dl.value));
}

TEST(lip_conversion_uses_tables_and_poseset) {
    LipTrack t;
    t.kind = LipKind::V1Dense;
    t.frames = 2;
    t.channels = 60;
    t.values.assign(120, 0.0f);
    t.values[60 + 0] = 1.0f;        // quadro 1, fala 0
    t.values[60 + 43 + 1] = 0.8f;   // modificador 1
    t.values[60 + 43 + 9] = 1.0f;   // modificador 9: fora dos oito primeiros
    std::vector<float> raw;
    CHECK(SampleLipRaw(t, 0.5 / 30.0, raw));
    CHECK(std::fabs(raw[0] - 0.5f) < 1e-6f && std::fabs(raw[44] - 0.4f) < 1e-6f);
    const auto tables = TestTables();
    FaceWeights w;
    CHECK(ConvertLipToFace(LipKind::V1Dense, raw.data(), raw.size(), tables, 0, w));
    CHECK(std::fabs(w[0] - 0.5f) < 1e-6f);
    CHECK(std::fabs(w[44] - 0.4f) < 1e-6f);   // modificador 1 -> 44
    CHECK(w[52] == 0.0f);                       // modificador 9 (-> 52) ignorado
    CHECK(ConvertLipToFace(LipKind::V1Dense, raw.data(), raw.size(), tables, 1, w));
    CHECK(w[0] == 0.0f && std::fabs(w[1] - 0.5f) < 1e-6f);  // outra pose, outra linha da tabela
    CHECK(!ConvertLipToFace(LipKind::V1Dense, raw.data(), raw.size(), tables, 2, w));  // PoseSet inválido
    LipConversionTables none;
    CHECK(!ConvertLipToFace(LipKind::V1Dense, raw.data(), raw.size(), none, 0, w));  // sem tabelas: nada
    auto noMods = tables;
    noMods.modifiersValid = false;
    CHECK(ConvertLipToFace(LipKind::V1Dense, raw.data(), raw.size(), noMods, 0, w) && w[44] == 0.0f);
    // soma, não finitos ignorados, limite em 1
    auto bad = tables;
    bad.speech[0 * 54 + 0] = NAN;
    bad.speech[1 * 54 + 0] = 3.0f;
    std::vector<float> r2(60, 0.0f);
    r2[0] = 1.0f;
    r2[1] = 0.5f;
    r2[2] = INFINITY;
    CHECK(ConvertLipToFace(LipKind::V1Dense, r2.data(), r2.size(), bad, 0, w));
    CHECK(w[0] == 1.0f && std::fabs(w[1] - 0.5f) < 1e-6f && w[2] == 0.0f);
}

TEST(lip_user_diagnostic_samples) {
    if (g_userSamples.empty()) {
        std::printf("  (amostras do usuário não informadas; teste pulado)\n");
        return;
    }
    auto curve = ReadAll(g_userSamples + "/CurveDiagnostic/Speech.lip");
    auto c = ParseLip(curve.data(), curve.size());
    // Formato 13 = grade comprimida por corridas de zero: 228 quadros, início 0, 43 canais.
    CHECK(c.ok && c.value.kind == LipKind::V1Sparse && c.value.frames == 228 && c.value.firstFrame == 0);
    std::set<uint32_t> used;
    uint32_t firstWithData = 999, lastWithData = 0;
    for (uint32_t f = 0; f < c.value.frames; ++f)
        for (uint32_t ch = 0; ch < 60; ++ch)
            if (c.value.At(f, ch) != 0.0f) {
                used.insert(ch);
                firstWithData = std::min(firstWithData, f);
                lastWithData = std::max(lastWithData, f);
            }
    CHECK((used == std::set<uint32_t>{0, 5, 11, 12, 15, 43, 44, 51, 52, 53}));
    CHECK(firstWithData == 2 && lastWithData == 227);
    bool pairEqual = true;  // modificadores 0 e 1 idênticos (piscar dos dois olhos)
    for (uint32_t f = 0; f < c.value.frames; ++f) pairEqual = pairEqual && c.value.At(f, 43) == c.value.At(f, 44);
    CHECK(pairEqual);
    // truncado / corrida inválida / tamanho declarado divergente
    for (size_t n = 12; n + 1 < curve.size(); n += 97) CHECK(!ParseLip(curve.data(), n).ok);
    auto badSize = curve;
    badSize[4] ^= 0x10;
    CHECK(!ParseLip(badSize.data(), badSize.size()).ok);

    auto fz = ReadAll(g_userSamples + "/FuzDiagnostic/Speech.fuz");
    auto fa = ParseFuz(fz.data(), fz.size());
    CHECK(fa.ok && fa.value.codec == Codec::Xwma && fa.value.embeddedLip == curve);
    CHECK(std::fabs(fa.value.durationSec - 8.0341) < 1e-3);

    auto md = ReadAll(g_userSamples + "/ModifierDiagnostic/Speech.fuz");
    auto ma = ParseFuz(md.data(), md.size());
    auto ml = ParseLip(ma.value.embeddedLip.data(), ma.value.embeddedLip.size());
    CHECK(ml.ok && ml.value.kind == LipKind::V1Dense && ml.value.frames == 240);
    std::vector<float> raw;
    SampleLipRaw(ml.value, 17.0 / 30.0, raw);
    CHECK(raw[45] > 0.39f && raw[46] > 0.39f);  // modificadores 2 e 3
    for (int i = 0; i < 43; ++i) CHECK(raw[i] == 0.0f);
    FaceWeights w;
    CHECK(ConvertLipToFace(LipKind::V1Dense, raw.data(), raw.size(), TestTables(), 0, w));
    CHECK(w[45] > 0.39f && w[46] > 0.39f);  // com as tabelas sintéticas: 43+2 e 43+3

    auto tm = ReadAll(g_userSamples + "/Tom3Diagnostic/Speech.fuz");
    auto ta = ParseFuz(tm.data(), tm.size());
    auto tl = ParseLip(ta.value.embeddedLip.data(), ta.value.embeddedLip.size());
    CHECK(tl.ok && tl.value.kind == LipKind::Tom3 && tl.value.frames == 240);
    SampleLipRaw(tl.value, 17.0 / 30.0, raw);
    ConvertLipToFace(LipKind::Tom3, raw.data(), raw.size(), LipConversionTables{}, 0, w);
    CHECK(w[2] > 0.39f && w[53] == 0.0f);  // índice 2 = JawOpen
    CHECK(std::fabs(tl.value.At(17, 2) - ml.value.At(17, 45)) < 1e-6f);

    auto cw = ReadAll(g_userSamples + "/CurveDiagnostic/Speech.wav");
    auto wa = ParseWav(cw.data(), cw.size());
    CHECK(wa.ok && wa.value.sampleRate == 22050 && std::fabs(wa.value.durationSec - 8.0) < 1e-9);
}

TEST(amplitude_envelope) {
    std::vector<uint8_t> pcm(22050 * 2, 0);
    for (size_t i = 11025; i < 22050; ++i) {  // metade final com sinal
        int16_t v = static_cast<int16_t>(12000 * std::sin(i * 0.1));
        pcm[i * 2] = v & 0xFF;
        pcm[i * 2 + 1] = (v >> 8) & 0xFF;
    }
    auto env = BuildAmplitudeEnvelope(pcm.data(), pcm.size(), 1, 16, 22050);
    CHECK(env.values.size() == 30);
    CHECK(env.At(0.1) < 0.01f);
    CHECK(env.At(0.9) > 0.3f);
}

// ================================================================== configuração
static const char* kGoodConfig = R"(
[groups]
voice = 1.0
SFX = 0.5

[slots]
Player = "Sound/FX/AudioHeadTest/Slots/Player"
SFX0 = "Sound\\FX\\AudioHeadTest\\SFX"

[actors]
"00000014" = "player"
default = "PLAYER"

[captions]
enable = true
language = "auto"
hud = "vanilla"
)";

TEST(config_parse_and_validation) {
    auto c = ParseConfig(kGoodConfig);
    CHECK(c.ok);
    CHECK(c.value.groups.at("sfx") == 0.5f);
    CHECK(c.value.slots.at("player") == "Sound\\FX\\AudioHeadTest\\Slots\\Player");
    CHECK(c.value.actors.at(0x14) == "player");
    CHECK(c.value.defaultSlot.value_or("") == "player");
    auto bom = std::string("\xEF\xBB\xBF") + kGoodConfig;
    CHECK(ParseConfig(bom).ok);
    CHECK(!ParseConfig("[actors]\n\"14\" = \"player\"\n[slots]\nplayer=\"a\"\n").ok);         // FormID curto
    CHECK(!ParseConfig("[slots]\nplayer=\"a\"\n[actors]\n\"00000014\" = \"nope\"\n").ok);    // slot inexistente
    CHECK(!ParseConfig("[groups]\nvoice = 9\n").ok);                                         // ganho fora da faixa
    CHECK(!ParseConfig("[slots]\np = \"../x\"\n").ok);                                       // travessia
    CHECK(!ParseConfig("[slots]\np = \"a\"\nP = \"b\"\n").ok);                               // duplicado ASCII
    CHECK(!ParseConfig("[captions]\nhud = \"custom\"\n").ok);
    CHECK(!ParseConfig("[groups\n").ok);                                                     // sintaxe
    CHECK(ParseConfig("[futuro]\nx=1\n").ok);                                                // seção desconhecida só avisa
}

TEST(captions_sidecar) {
    auto m = ParseCaptionSidecar("\xEF\xBB\xBFpt = \"\xC3\x81rea limpa.\"\nen = \"Area clear.\"\npt-BR = \"Limpo!\"\n");
    CHECK(m.ok);
    CHECK(ResolveCaption(m.value, "pt-br").value_or("") == "Limpo!");
    CHECK(ResolveCaption(m.value, "pt").value_or("") == "\xC3\x81rea limpa.");
    CHECK(ResolveCaption(m.value, "pt-pt").value_or("") == "\xC3\x81rea limpa.");  // base
    CHECK(ResolveCaption(m.value, "de").value_or("") == "Area clear.");             // en
    CHECK(!ParseCaptionSidecar("pt = 3\n").ok);
    CHECK(!ParseCaptionSidecar("pt = \"x\n").ok);
    CHECK(MapGameLanguage("ptbr") == "pt-br");
    CHECK(MapGameLanguage("en") == "en");
}

TEST(stem_and_discovery_maps) {
    auto s = ParseStemMap("\"Fallout4.esm/151446\" = \"Starlight Drive-In\"\n");
    CHECK(s.ok && s.value.at("Fallout4.esm/151446") == "Starlight Drive-In");
    CHECK(IsValidAudioStem("Starlight Drive-In"));
    CHECK(IsValidAudioStem("Mr. Handy"));
    CHECK(!IsValidAudioStem("../fora"));
    CHECK(!IsValidAudioStem("sub\\x"));
    CHECK(!IsValidAudioStem("virus.exe"));
    CHECK(!IsValidAudioStem("fala.wav"));
    CHECK(IsValidScopeKey("Fallout4.esm/3988"));
    CHECK(!IsValidScopeKey("Fallout4.esm/0x3988"));
    CHECK(!IsValidScopeKey("Fallout4/3988"));
    CHECK(!IsValidScopeKey("Fallout4.esm/99999999"));
    std::vector<DiscoveryMarker> mk = {{"A", 0, 0, 0, 1000}, {"B", 1500, 0, 0, 1000}};
    CHECK(PickDiscoveryMarker(mk, 100, 0, 0) == "A");      // só A no raio
    CHECK(PickDiscoveryMarker(mk, 750, 0, 0).empty());     // ambos, ambíguo
    CHECK(PickDiscoveryMarker(mk, 5000, 0, 0).empty());    // nenhum
    CHECK(PickDiscoveryMarker(mk, 700, 0, 0).empty());
    std::vector<DiscoveryMarker> mk2 = {{"A", 0, 0, 0, 1000}, {"B", 900, 0, 0, 1000}};
    CHECK(PickDiscoveryMarker(mk2, 100, 0, 0) == "A");     // A com folga clara
}

TEST(hello_catalog_and_tracker) {
    auto c = ParseHelloCatalog("[info.\"Fallout4.esm/1234\"]\nreaction = 4\nquest = \"Fallout4.esm/99\"\n"
                               "[info.\"Fallout4.esm/5\"]\nreaction = 15\n");
    CHECK(c.ok && c.value.size() == 1 && c.value.at("Fallout4.esm/1234").reaction == 4);
    HelloTracker h;
    h.SetCatalog({{0x4D2, {4, 0x63}}, {0x4D3, {1, 0}}});
    // desconhecido: nunca gera resposta, mas registra o falante para o olhar ambiente
    CHECK(!h.Observe(7, 0xDEAD, true, 1.0));
    h.Update(1.5, false);
    CHECK(h.Take(1.5) == 0 && h.LastSpeaker() == 7);
    // conhecido: só fica pronto após 125 ms sem nova fala
    CHECK(h.Observe(8, 0x4D2, false, 2.0));  // sinal dirigido falso não impede
    h.Update(2.1, false);
    CHECK(h.Take(2.1) == 0);
    h.Observe(9, 0, false, 2.1);              // outra fala reinicia o silêncio
    h.Update(2.2, false);
    CHECK(h.Take(2.2) == 0);
    h.Update(2.23, false);
    CHECK(h.Take(2.23) == 4);                 // consome uma vez
    CHECK(h.Take(2.24) == 0);
    CHECK(h.HasDelivered() && h.Delivered().speaker == 8 && h.Delivered().requiredQuest == 0x63);
    // duplicata da mesma linha não reage de novo
    CHECK(!h.Observe(8, 0x4D2, false, 3.0));
    h.Update(3.5, false);
    CHECK(h.Take(3.5) == 0);
    // pronta expira em 2 s
    CHECK(h.Observe(10, 0x4D3, false, 10.0));
    h.Update(10.2, false);
    h.Update(12.5, false);
    CHECK(h.Take(12.5) == 0);
    CHECK(h.Delivered().speaker == 8);        // registro continua o da última entrega
    // candidato expira em 15 s se a fala nunca silenciar
    CHECK(h.Observe(11, 0x4D3, false, 40.0));
    for (double t = 40.05; t < 56.0; t += 0.05) h.Observe(12, 0, false, t);
    h.Update(56.0, false);
    h.Update(56.2, false);
    CHECK(h.Take(56.2) == 0);
    // pausa/diálogo limpam candidatos
    CHECK(h.Observe(13, 0x4D3, false, 100.0));
    h.Update(100.05, true);
    h.Update(100.3, false);
    CHECK(h.Take(100.3) == 0);
    h.Reset();
    CHECK(!h.HasDelivered() && h.LastSpeaker() == 0);
}

TEST(hello_through_engine) {
    struct R2 {
        MemFs fs;
        FakeAudio audio;
        FakeGame game;
        double now = 50.0;
        std::unique_ptr<Engine> e;
    } r;
    r.fs.Put("F4SE\\Plugins\\AudioHead\\AudioHead.toml", std::string("[slots]\nx = \"A\"\n"));
    r.fs.Put("F4SE\\Plugins\\AudioHead\\HelloCatalog.toml",
             std::string("[info.\"Fallout4.esm/100274\"]\nreaction = 3\nquest = \"Fallout4.esm/392592\"\n"));
    EngineDeps d;
    d.fs = &r.fs;
    d.audio = &r.audio;
    d.game = &r.game;
    d.clock = [&r] { return r.now; };
    d.resolveFormKey = [](const std::string& k) -> uint32_t {
        return k == "Fallout4.esm/100274" ? 100274u : (k == "Fallout4.esm/392592" ? 392592u : 0u);
    };
    r.e = std::make_unique<Engine>(d);
    CHECK(r.e->ReloadConfig());
    CHECK(r.e->GetHelloRequiredQuest() == -1 && r.e->GetHelloSpeaker() == 0);
    auto& npc = r.game.Actor(40);
    npc.x = 300.0f;
    r.game.Actor(41).x = 600.0f;           // longe demais (> 420)
    r.game.Actor(42).cellId = 0x999;       // outra célula
    r.game.Actor(43).isActor = false;      // não é ator
    for (uint32_t s : {41u, 42u, 43u}) r.e->OnSubtitleObserved(s, 100274, true);
    r.e->Tick();
    r.now += 0.2;
    r.e->Tick();
    CHECK(r.e->TakeHelloResponse() == 0);
    r.e->OnSubtitleObserved(40, 100274, false);
    r.e->Tick();
    r.now += 0.2;
    r.e->Tick();
    CHECK(r.e->TakeHelloResponse() == 3);
    CHECK(r.e->GetHelloSpeaker() == 40 && r.e->GetHelloRequiredQuest() == 392592);
    CHECK(r.e->TakeHelloResponse() == 0);
    r.e->ResetForLifecycle(Engine::ResetReason::PreLoadGame, true);
    CHECK(r.e->GetHelloRequiredQuest() == -1);
}

TEST(fo4og_signatures) {
    // Imagem falsa com exatamente os bytes da evidência.
    std::map<uint32_t, uint8_t> img;
    for (auto cap : {fo4og::Capability::FaceBase, fo4og::Capability::LipV1Speech, fo4og::Capability::LipV1Modifiers,
                     fo4og::Capability::Tom3, fo4og::Capability::Hello, fo4og::Capability::HeadTracking}) {
        for (const auto& sig : fo4og::SignaturesFor(cap))
            for (size_t i = 0; i < sig.bytes.size(); ++i) img[sig.rva + static_cast<uint32_t>(i)] = sig.bytes[i];
    }
    auto reader = [&](uint32_t rva, void* dst, size_t n) {
        auto* out = static_cast<uint8_t*>(dst);
        for (size_t i = 0; i < n; ++i) {
            auto it = img.find(rva + static_cast<uint32_t>(i));
            if (it == img.end()) return false;
            out[i] = it->second;
        }
        return true;
    };
    // Os alvos RIP-relativos dos bytes fornecidos batem com as tabelas/rotinas citadas.
    CHECK(fo4og::RipTarget(reader, 0x1D73A8, 3, 7).value_or(0) == fo4og::kSpeechTableRva);
    CHECK(fo4og::RipTarget(reader, 0x1D74F7, 3, 7).value_or(0) == fo4og::kModifierTableRva);
    CHECK(fo4og::RipTarget(reader, 0x1D61AE, 1, 5).value_or(0) == fo4og::kModifierConverterRva);
    for (auto cap : {fo4og::Capability::FaceBase, fo4og::Capability::LipV1Speech, fo4og::Capability::LipV1Modifiers,
                     fo4og::Capability::Tom3, fo4og::Capability::Hello, fo4og::Capability::HeadTracking}) {
        CHECK(fo4og::Verify(cap, reader).ok);
    }
    img[0x4CC95B] = 0x78;  // IsTalking em outro slot
    auto bad = fo4og::Verify(fo4og::Capability::FaceBase, reader);
    CHECK(!bad.ok && bad.reason.find("IsTalking") != std::string::npos);
    img[0x1D73AB] = 0x00;  // lea aponta para outro lugar
    CHECK(!fo4og::Verify(fo4og::Capability::LipV1Speech, reader).ok);
    img.erase(fo4og::kShowSubtitleRva);  // fora da imagem
    CHECK(!fo4og::Verify(fo4og::Capability::Hello, reader).ok);
}

TEST(sha256_vectors) {
    CHECK(Sha256Hex("", 0) == "E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855");
    CHECK(Sha256Hex("abc", 3) == "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD");
    std::string m(1000000, 'a');
    Sha256 h;
    for (size_t i = 0; i < m.size(); i += 4096) h.Update(m.data() + i, std::min<size_t>(4096, m.size() - i));
    CHECK(h.FinalHex() == "CDC76E5C9914FB9281A1C7E284D73E67F1809A48A497200E046D39CCC7112CD0");
}

TEST(compat) {
    CHECK(CheckCompatibility(false, MakeExeVersion(1, 10, 163), MakeExeVersion(0, 6, 23)).ok);
    CHECK(kTargetRuntime == 0x010A0A30);
    CHECK(!CheckCompatibility(true, 0, MakeExeVersion(0, 6, 23)).ok);
    CHECK(!CheckCompatibility(false, MakeExeVersion(1, 10, 984), MakeExeVersion(0, 7, 2)).ok);
    CHECK(!CheckCompatibility(false, MakeExeVersion(1, 10, 162), MakeExeVersion(0, 6, 23)).ok);
    CHECK(!CheckCompatibility(false, MakeExeVersion(1, 10, 163), MakeExeVersion(0, 6, 22)).ok);
}

// ================================================================== pasta
TEST(folder_picker_rules) {
    MemFs fs;
    auto wav = MakeWav(1, 22050, 16, 10);
    for (const char* n : {"a.wav", "b.wav", "c.wav", "d.fuz", "d.wav", "x.txt", "Sub\\e.wav"}) {
        fs.Put(std::string("V\\") + n, wav);
    }
    auto cands = FolderPicker::ListCandidates(fs, "V");
    CHECK((cands == std::vector<std::string>{"a.wav", "b.wav", "c.wav", "d.fuz"}));
    FolderPicker p;
    std::mt19937 rng(42);
    std::string last;
    for (int round = 0; round < 500; ++round) {
        std::set<std::string> seen;
        for (int i = 0; i < 4; ++i) {
            auto pick = p.Pick(fs, "V", rng);
            CHECK(pick.has_value());
            CHECK(pick->find("Sub") == std::string::npos);
            if (i == 0) CHECK(*pick != last);  // sem repetição imediata ao reiniciar
            seen.insert(*pick);
            last = *pick;
        }
        CHECK(seen.size() == 4);  // sem reposição dentro da rodada
    }
    MemFs one;
    one.Put("S\\only.wav", wav);
    CHECK(p.Pick(one, "S", rng).value_or("") == "S\\only.wav");
    CHECK(p.Pick(one, "S", rng).value_or("") == "S\\only.wav");
    CHECK(!p.Pick(fs, "Nada", rng));
}

// ================================================================== motor
struct Rig {
    MemFs fs;
    FakeAudio audio;
    FakeGame game;
    FakeHud hud;
    FakeFace face;
    FakeHead head;
    double now = 100.0;
    std::unique_ptr<Engine> engine;
    Rig(const char* config = kGoodConfig) {
        fs.Put("F4SE\\Plugins\\AudioHead\\AudioHead.toml", std::string(config));
        EngineDeps d;
        d.fs = &fs;
        d.audio = &audio;
        d.game = &game;
        d.hud = &hud;
        d.face = &face;
        d.head = &head;
        d.clock = [this] { return now; };
        d.rngSeed = 9;
        engine = std::make_unique<Engine>(d);
        engine->ReloadConfig();
    }
    void Step(double sec) {
        audio.Advance(sec);
        now += sec;
        engine->Tick();
    }
};

TEST(engine_handles_and_queries) {
    Rig r;
    r.fs.Put("A\\x.wav", MakeWav(1, 22050, 16, 22050));
    r.fs.Put("A\\x.toml", std::string("pt = \"Ol\xC3\xA1\"\nen = \"Hello\"\n"));
    r.engine->SetGameLanguage("ptbr");
    int h = r.engine->PlayFile("A/x.wav", 0, 1.0f, "", "", false);
    CHECK(h > 0);
    CHECK(r.engine->IsHandlePlaying(h));
    CHECK(std::fabs(r.engine->GetHandleDuration(h) - 1.0f) < 1e-6f);
    CHECK(r.engine->GetHandlePath(h) == "A\\x.wav");
    CHECK(r.engine->GetHandleCaption(h) == "Ol\xC3\xA1");
    CHECK(r.audio.Live(0)->started);
    CHECK(r.engine->PlayFile("A/missing.wav", 0, 1, "", "", false) == 0);
    CHECK(r.engine->PlayFile("../x.wav", 0, 1, "", "", false) == 0);
    CHECK(r.engine->PlayFile("A/x.toml", 0, 1, "", "", false) == 0);
    CHECK(r.engine->PlayFile("A/x.wav", 0, NAN, "", "", false) == 0);
    CHECK(!r.engine->StopHandle(9999));
    CHECK(!r.engine->StopHandle(0));
    CHECK(!r.engine->StopHandle(-3));
    CHECK(!r.engine->IsHandlePlaying(9999));
    r.Step(1.1);
    CHECK(!r.engine->IsHandlePlaying(h));
    CHECK(r.engine->GetHandlePath(h) == "A\\x.wav");  // preservado após o fim
    CHECK(!r.engine->StopHandle(h));
    int h2 = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    CHECK(h2 > h);
    CHECK(r.engine->StopHandle(h2));
    CHECK(!r.engine->StopHandle(h2));
    CHECK(r.engine->FileExists("A/x.wav") && !r.engine->FileExists("A/y.wav") && !r.engine->FileExists("C:/x.wav"));
}

TEST(engine_channels_replace) {
    Rig r;
    r.fs.Put("A\\x.wav", MakeWav(1, 22050, 16, 22050));
    int a = r.engine->PlayFile("A/x.wav", 0, 1, "", "Chat", false);
    int b = r.engine->PlayFile("A/x.wav", 0, 1, "", "chat", false);  // mesmo canal (sem maiúsculas)
    CHECK(a > 0 && b > 0 && !r.engine->IsHandlePlaying(a) && r.engine->IsHandlePlaying(b));
    r.audio.failCreate = true;
    CHECK(r.engine->PlayFile("A/x.wav", 0, 1, "", "chat", false) == 0);
    CHECK(r.engine->IsHandlePlaying(b));  // falha não derruba a voz anterior
    r.audio.failCreate = false;
    int c = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    int d = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    CHECK(r.engine->IsHandlePlaying(c) && r.engine->IsHandlePlaying(d));  // canal vazio não substitui
    r.engine->StopChannel("CHAT");
    CHECK(!r.engine->IsHandlePlaying(b) && r.engine->IsHandlePlaying(c));
    r.engine->StopAllAudio();
    CHECK(r.engine->ActiveVoiceCount() == 0);
}

TEST(engine_groups_multiply) {
    Rig r;
    r.fs.Put("A\\x.wav", MakeWav(1, 22050, 16, 22050));
    int h = r.engine->PlayFile("A/x.wav", 0, 0.8f, "SFX", "", false);
    auto* v = r.audio.Live(0);
    CHECK(std::fabs(v->gain - 0.8f * 0.5f) < 1e-6f);  // ganho base do [groups]
    r.engine->SetGroupVolume("sfx", 0.5f);
    CHECK(std::fabs(v->gain - 0.8f * 0.5f * 0.5f) < 1e-6f);
    r.engine->DuckGroup("Sfx", 0.25f);
    CHECK(std::fabs(v->gain - 0.8f * 0.5f * 0.5f * 0.25f) < 1e-6f);
    r.engine->SetHandleVolume(h, 1.0f);
    CHECK(std::fabs(v->gain - 1.0f * 0.5f * 0.5f * 0.25f) < 1e-6f);
    r.engine->UnduckGroup("sfx");
    CHECK(std::fabs(v->gain - 0.25f) < 1e-6f);
    r.engine->DuckGroup("sfx", -1.0f);  // fator inválido é limitado a 0
    CHECK(v->gain == 0.0f);
    r.engine->StopGroup("SFX");
    CHECK(!r.engine->IsHandlePlaying(h));
}

TEST(engine_actor_attenuation_and_cleanup) {
    Rig r;
    r.fs.Put("A\\x.wav", MakeWav(1, 22050, 16, 22050 * 5));
    auto& actor = r.game.Actor(77);
    actor.x = 1088.0f;  // 128 + 960 -> metade
    int h = r.engine->PlayFile("A/x.wav", 77, 1, "", "", false);
    auto* v = r.audio.Live(0);
    CHECK(!v->started);  // só começa no tick, já atenuada
    r.engine->Tick();
    CHECK(v->started && std::fabs(v->gain - 0.5f) < 1e-3f);
    r.game.actors[77].x = 100.0f;
    r.Step(0.1);
    CHECK(std::fabs(v->gain - 1.0f) < 1e-6f);
    r.game.actors[77].x = 3000.0f;
    r.Step(0.1);
    CHECK(v->gain == 0.0f && r.engine->IsHandlePlaying(h));  // longe: mudo, não encerrado
    CHECK(DistanceAttenuation(128) == 1.0f && DistanceAttenuation(2048) == 0.0f);
    r.game.actors[77].has3D = false;
    r.Step(0.1);
    CHECK(!r.engine->IsHandlePlaying(h));  // 3D invalidado
    int h2 = r.engine->PlayFile("A/x.wav", 77, 1, "", "", false);
    r.game.actors[77].has3D = true;
    r.Step(0.1);
    CHECK(r.engine->IsHandlePlaying(h2));
    r.game.actors.erase(77);
    r.Step(0.1);
    CHECK(!r.engine->IsHandlePlaying(h2));  // referência inválida
    // interior: jogador entra em outra célula
    r.game.snap.player.interior = true;
    auto& a2 = r.game.Actor(78);
    int h3 = r.engine->PlayFile("A/x.wav", 78, 1, "", "", false);
    r.Step(0.1);
    CHECK(r.engine->IsHandlePlaying(h3));
    r.game.snap.player.cellId = 0x200;
    r.Step(0.1);
    CHECK(!r.engine->IsHandlePlaying(h3));
    (void)a2;
}

TEST(engine_pause_resume_and_lifecycle) {
    Rig r;
    r.fs.Put("A\\x.wav", MakeWav(1, 22050, 16, 22050 * 3));
    int h = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    auto* v = r.audio.Live(0);
    r.game.snap.paused = true;
    r.Step(0.1);
    CHECK(v->paused && r.engine->IsGamePaused() && r.engine->IsHandlePlaying(h));
    const uint64_t at = v->played;
    r.Step(1.0);
    CHECK(v->played == at);  // pausado não avança
    r.game.snap.paused = false;
    r.Step(0.1);
    CHECK(!v->paused);
    for (auto why : {Engine::ResetReason::PreLoadGame, Engine::ResetReason::NewGame, Engine::ResetReason::VmRevert,
                     Engine::ResetReason::MainMenu}) {
        int k = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
        CHECK(k > 0);
        r.engine->ResetForLifecycle(why);
        CHECK(r.engine->ActiveVoiceCount() == 0);
    }
    r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    r.engine->OnMenuChange("MainMenu", true);
    CHECK(r.engine->ActiveVoiceCount() == 0);
    CHECK(r.audio.LiveCount() == 0);
}

TEST(engine_forwards_menus_to_head) {
    Rig r;
    r.engine->OnMenuChange("LooksMenu", true);
    r.engine->OnMenuChange("LooksMenu", false);
    CHECK(r.head.menus.size() == 2);
    CHECK(r.head.menus[0].first == "LooksMenu" && r.head.menus[0].second);
    CHECK(r.head.menus[1].first == "LooksMenu" && !r.head.menus[1].second);
}

TEST(engine_reload_keeps_old_on_error) {
    Rig r;
    CHECK(r.engine->GetSlotForActor(0x14) == "player");
    CHECK(r.engine->GetSlotForActor(0x1234) == "player");  // default
    r.fs.Put("F4SE\\Plugins\\AudioHead\\AudioHead.toml", std::string("[groups]\nvoice = 99\n"));
    CHECK(!r.engine->ReloadConfig());
    CHECK(r.engine->GetSlotForActor(0x14) == "player");  // antiga mantida
    r.fs.Put("F4SE\\Plugins\\AudioHead\\AudioHead.toml", std::string("[slots]\nx = \"A\"\n"));
    CHECK(r.engine->ReloadConfig());
    CHECK(r.engine->GetSlotForActor(0x14).empty());
}

TEST(engine_slots_and_sfx) {
    Rig r;
    auto w = MakeWav(1, 22050, 16, 100);
    r.fs.Put("Sound\\FX\\AudioHeadTest\\Slots\\Player\\Combat\\l1.wav", w);
    r.fs.Put("Sound\\FX\\AudioHeadTest\\Slots\\Player\\Combat\\l2.wav", w);
    r.fs.Put("Sound\\FX\\AudioHeadTest\\SFX\\Beep\\b.wav", w);
    int h = r.engine->PlayVoiceFromSlot("PLAYER", "Combat", 0, 1, "voice", "", false);
    CHECK(h > 0 && r.engine->GetHandlePath(h).find("Slots\\Player\\Combat\\l") != std::string::npos);
    CHECK(r.engine->PlayVoiceFromSlot("player", "../Combat", 0, 1, "", "", false) == 0);
    CHECK(r.engine->PlayVoiceFromSlot("player", "Combat/Sub", 0, 1, "", "", false) == 0);
    CHECK(r.engine->PlayVoiceFromSlot("ghost", "Combat", 0, 1, "", "", false) == 0);
    int s = r.engine->PlaySFX("Beep", 0, 1, "sfx", "");
    CHECK(s > 0 && r.engine->GetHandlePath(s) == "Sound\\FX\\AudioHeadTest\\SFX\\Beep\\b.wav");
}

TEST(caption_arbiter_cycle) {
    Rig r;
    r.fs.Put("A\\x.wav", MakeWav(1, 22050, 16, 22050 * 2));
    r.fs.Put("A\\x.toml", std::string("pt = \"Fala A\"\nen = \"Line A\"\n"));
    r.fs.Put("A\\y.wav", MakeWav(1, 22050, 16, 22050 * 2));
    r.fs.Put("A\\y.toml", std::string("en = \"Line B\"\n"));
    r.engine->SetGameLanguage("en");
    r.hud.state.text = "velho";
    r.hud.state.clipVisible = false;  // texto antigo de NPC, já oculto
    r.hud.state.clipAlpha = 0.0;
    int a = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    r.Step(0.05);
    CHECK(r.hud.state.text == "Line A" && r.hud.state.clipVisible && r.hud.state.clipAlpha == 1.0);
    CHECK(r.engine->CaptionOwner() == a);
    int b = r.engine->PlayFile("A/y.wav", 0, 1, "", "", false);
    r.Step(0.05);
    CHECK(r.hud.state.text == "Line B" && r.engine->CaptionOwner() == b);  // mais recente
    r.engine->StopHandle(b);
    r.Step(0.05);
    CHECK(r.hud.state.text == "Line A");  // volta para a elegível restante
    r.engine->StopHandle(a);
    r.Step(0.05);
    CHECK(r.hud.state.text == "velho" && !r.hud.state.clipVisible && r.hud.state.clipAlpha == 0.0);  // restaurado
    CHECK(r.engine->CaptionOwner() == 0);

    // O jogo assume o campo: cede sem apagar e não disputa de novo.
    int c = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    r.Step(0.05);
    CHECK(r.hud.state.text == "Line A");
    r.hud.GameWrites("Piper: Ei, Blue!");
    r.Step(0.05);
    CHECK(r.hud.state.text == "Piper: Ei, Blue!" && r.engine->CaptionOwner() == 0);
    const int showsBefore = r.hud.shows;
    r.hud.state.clipVisible = false;
    r.Step(0.05);
    CHECK(r.hud.shows == showsBefore);  // não retoma a mesma legenda
    r.engine->StopHandle(c);
    r.Step(0.05);
    CHECK(r.hud.state.text == "Piper: Ei, Blue!");  // não apagou o texto do jogo

    // Legenda de NPC visível tem prioridade: espera.
    r.hud.GameWrites("NPC falando");
    int d = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    r.Step(0.05);
    CHECK(r.hud.state.text == "NPC falando" && r.engine->CaptionOwner() == 0);
    r.hud.state.clipAlpha = 0.0;  // NPC terminou (fade)
    r.Step(0.05);
    CHECK(r.hud.state.text == "Line A" && r.engine->CaptionOwner() == d);

    // DialogueMenu solta; pausa solta.
    r.game.snap.dialogueMenuOpen = true;
    r.Step(0.05);
    CHECK(r.engine->CaptionOwner() == 0 && r.hud.state.text == "NPC falando");
    r.game.snap.dialogueMenuOpen = false;
    r.Step(0.05);
    CHECK(r.engine->CaptionOwner() == d);
    r.game.snap.paused = true;
    r.Step(0.05);
    CHECK(r.engine->CaptionOwner() == 0);
    r.game.snap.paused = false;
    r.Step(0.05);
    CHECK(r.engine->CaptionOwner() == d);

    // Legendas desligadas: GetHandleCaption continua disponível.
    r.engine->SetCaptionsEnabled(false);
    r.Step(0.05);
    CHECK(r.engine->CaptionOwner() == 0 && !r.engine->AreCaptionsEnabled());
    CHECK(r.engine->GetHandleCaption(d) == "Line A");
    r.engine->SetCaptionsEnabled(true);

    // HUD ausente: áudio segue.
    r.hud.available = false;
    int e = r.engine->PlayFile("A/y.wav", 0, 1, "", "", false);
    r.Step(0.05);
    CHECK(r.engine->IsHandlePlaying(e) && r.engine->CaptionOwner() == 0);
}

TEST(lip_driver_ownership) {
    Rig r;
    const std::string base = g_ownSamples + "/Sound/FX/AudioHeadTest/";
    r.fs.Put("L\\Fala.fuz", ReadAll(base + "Tom3/Fala.fuz"));
    r.fs.Put("L\\Fala2.wav", ReadAll(base + "LipWav/Fala.wav"));
    r.fs.Put("L\\Fala2.lip", ReadAll(base + "LipWav/Fala.lip"));
    r.fs.Put("L\\Amp.wav", ReadAll(base + "Amplitude/Fala.wav"));
    r.engine->SetLipConversion(TestTables(), {true, true});
    r.game.Actor(5);
    auto& face = r.face.Bind(5, 500);
    face[7] = 0.25f;   // morph alheio já em uso: nunca adquirido
    face[2] = 0.01f;   // dentro de [0, 0,02]: adquirível
    const FaceWeights orig = face;

    // Sem animação solicitada: só áudio.
    int plain = r.engine->PlayFile("L/Fala.fuz", 5, 1, "", "", false);
    r.Step(0.02);
    r.Step(0.3);
    CHECK(!r.engine->IsLipSyncActive(5) && r.face.writes == 0);
    r.engine->StopHandle(plain);

    // TOM3: adquire JawOpen (2), guarda a base e restaura ao parar.
    int h = r.engine->PlayFile("L/Fala.fuz", 5, 1, "", "", true);
    r.Step(0.02);
    r.Step(0.3);
    CHECK(r.engine->IsLipSyncActive(5));
    CHECK(r.face.instances[500].w[2] > 0.015f);
    CHECK(r.face.instances[500].w[7] == 0.25f);
    CHECK(r.face.instances[500].refs == 1);  // referência retida
    r.engine->StopHandle(h);
    r.Step(0.02);
    CHECK(!r.engine->IsLipSyncActive(5));
    CHECK(r.face.instances[500].w == orig);   // base devolvida
    CHECK(r.face.instances[500].refs == 0);

    // Outro escritor muda o morph: cede só aquele e não readquire.
    h = r.engine->PlayFile("L/Fala.fuz", 5, 1, "", "", true);
    r.Step(0.02);
    r.Step(0.3);
    CHECK(r.engine->IsLipSyncActive(5));
    r.face.instances[500].w[2] = 0.9f;
    r.Step(0.05);
    CHECK(r.face.instances[500].w[2] == 0.9f);
    CHECK(!r.engine->IsLipSyncActive(5));  // nenhum outro morph possuído
    r.engine->StopHandle(h);
    r.Step(0.02);
    CHECK(r.face.instances[500].w[2] == 0.9f);  // não sobrescreve o alheio
    r.face.instances[500].w = orig;

    // LIP v1 com a pose da instância.
    r.face.instances[500].pose = 1;
    h = r.engine->PlayFile("L/Fala2.wav", 5, 1, "", "", true);
    r.Step(0.02);
    r.Step(0.3);
    CHECK(r.engine->IsLipSyncActive(5));
    CHECK(r.face.instances[500].w[1] > 0.0f);   // fala 0 -> morph 1 na pose 1 (tabela de teste)
    // Troca da instância FaceGen: restaura a antiga pela referência retida.
    auto& face2 = r.face.Bind(5, 501);
    face2 = orig;
    r.Step(0.05);
    CHECK(r.face.instances[500].w == orig && r.face.instances[500].refs == 0);
    CHECK(r.face.instances[501].refs == 1);
    // PoseSet inválido: não toca na face.
    r.face.instances[501].pose = 2;
    const int writes = r.face.writes;
    r.Step(0.05);
    CHECK(r.face.writes == writes);
    r.face.instances[501].pose = 0;
    // Diálogo vanilla assume: devolve e não disputa.
    r.Step(0.05);
    r.face.vanilla[5] = true;
    r.Step(0.05);
    CHECK(!r.engine->IsLipSyncActive(5) && r.face.instances[501].refs == 0);
    CHECK(r.engine->IsHandlePlaying(h));
    r.face.vanilla[5] = false;
    // Pausa devolve; ao retomar adquire de novo.
    r.Step(0.05);
    r.game.snap.paused = true;
    r.Step(0.05);
    CHECK(!r.engine->IsLipSyncActive(5) && r.face.instances[501].w == orig);
    r.game.snap.paused = false;
    r.Step(0.05);
    r.Step(0.05);
    // Recarga devolve na hora (thread do jogo).
    r.engine->ResetForLifecycle(Engine::ResetReason::PreLoadGame, true);
    CHECK(!r.engine->IsLipSyncActive(5) && r.face.instances[501].w == orig && r.face.instances[501].refs == 0);

    // PCM sem LIP: JawOpen por amplitude.
    int a = r.engine->PlayFile("L/Amp.wav", 5, 1, "", "", true);
    r.Step(0.02);
    for (int i = 0; i < 20; ++i) r.Step(0.05);
    CHECK(r.engine->IsHandlePlaying(a));
    CHECK(r.face.instances[501].w[2] > 0.015f || !r.engine->IsLipSyncActive(5));
    r.engine->StopHandle(a);
    r.Step(0.02);
    CHECK(r.face.instances[501].w == orig);

    // Conversão v1 desativada: LIP v1 vira amplitude (PCM).
    r.engine->SetLipConversion(LipConversionTables{}, {false, true});
    int b = r.engine->PlayFile("L/Fala2.wav", 5, 1, "", "", true);
    r.Step(0.02);
    for (int i = 0; i < 10; ++i) r.Step(0.05);
    CHECK(r.face.instances[501].w[1] == orig[1]);  // nada de LIP v1 sem tabela
    r.engine->StopHandle(b);
    r.Step(0.02);

    // Face indisponível: áudio segue.
    r.face.available = false;
    int c = r.engine->PlayFile("L/Fala.fuz", 5, 1, "", "", true);
    r.Step(0.3);
    CHECK(r.engine->IsHandlePlaying(c) && !r.engine->IsLipSyncActive(5));
}

TEST(head_tracking_flow) {
    Rig r;
    r.fs.Put("A\\x.wav", MakeWav(1, 22050, 16, 22050 * 2));
    r.game.Actor(9).x = 300.0f;
    int h = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    CHECK(!r.engine->TrackPlayerHead(9999, 9));
    CHECK(r.engine->TrackPlayerHead(h, 9));
    r.Step(0.05);
    CHECK(r.head.target == 9);
    r.game.actors[9].x = 5000.0f;  // perdeu o alvo: solta e encerra o pedido
    r.Step(0.05);
    CHECK(r.head.target == 0);
    r.game.actors[9].x = 300.0f;
    r.Step(0.05);
    CHECK(r.head.target == 0);
    CHECK(r.engine->TrackPlayerHead(h, 9));
    r.Step(0.05);
    CHECK(r.head.target == 9);
    r.game.snap.dialogueMenuOpen = true;
    r.Step(0.05);
    CHECK(r.head.target == 0);
    r.game.snap.dialogueMenuOpen = false;
    CHECK(r.engine->TrackPlayerHead(h, 9));
    r.Step(0.05);
    r.game.snap.cameraAllowsHeadTracking = false;  // primeira pessoa
    r.Step(0.05);
    CHECK(r.head.target == 0);
    r.game.snap.cameraAllowsHeadTracking = true;
    CHECK(r.engine->TrackPlayerHead(h, 9));
    r.Step(0.05);
    CHECK(r.engine->TrackPlayerHead(0, 0));  // handle 0 libera
    r.Step(0.05);
    CHECK(r.head.target == 0);
    CHECK(r.engine->TrackPlayerHead(h, 9));
    r.Step(0.05);
    r.Step(2.5);  // fala terminou
    CHECK(r.head.target == 0);
    CHECK(!r.engine->TrackHelloSpeaker(h));  // sem reação consumida
    // recarga
    int h2 = r.engine->PlayFile("A/x.wav", 0, 1, "", "", false);
    CHECK(r.engine->TrackPlayerHead(h2, 9));
    r.Step(0.05);
    r.engine->ResetForLifecycle(Engine::ResetReason::PreLoadGame, true);
    CHECK(r.head.target == 0 && r.head.resets >= 1);

    // Ambiente: desligado por padrão; ligado, olha durante fala vanilla detectada.
    r.game.Actor(20).x = 200.0f;
    r.engine->OnSubtitleObserved(20, 0xABCDEF, false);  // INFO não catalogado
    r.Step(0.05);
    CHECK(r.head.target == 0);
    r.engine->SetAmbientHeadTracking(true);
    r.engine->OnSubtitleObserved(20, 0xABCDEF, false);
    r.Step(0.05);
    CHECK(r.head.target == 20);
    CHECK(r.engine->TakeHelloResponse() == 0);  // sem resposta presumida
    r.Step(5.0);  // sem IsTalking verificado: janela curta
    CHECK(r.head.target == 0);
    r.game.actors[20].talkingKnown = true;
    r.game.actors[20].talking = true;
    r.engine->OnSubtitleObserved(20, 0xABCDEF, false);
    r.Step(0.05);
    r.Step(5.0);
    CHECK(r.head.target == 20);  // ainda falando
    r.game.actors[20].talking = false;
    r.Step(0.05);
    CHECK(r.head.target == 0);
}

TEST(head_yaw_math) {
    HeadTrackingParams p;
    p.maxYaw = 0.7f;  // StepHeadYaw (modo simples antigo)
    CHECK(std::fabs(SignedYawTo(0, 1, 1, 0) + 1.5707963f) < 1e-5f);  // alvo à direita: negativo (horário)
    CHECK(std::fabs(SignedYawTo(0, 1, -1, 0) - 1.5707963f) < 1e-5f);
    CHECK(SignedYawTo(0, 1, 0, 1) == 0.0f);
    float y = 0;
    for (int i = 0; i < 60; ++i) y = StepHeadYaw(y, 1.5f, true, 1.0f / 60.0f, p);
    CHECK(y <= p.maxYaw + 1e-6f && y > 0.68f);  // limitado a 0,7 rad
    const float after1 = StepHeadYaw(0, 0.7f, true, 0.1f, p);
    CHECK(std::fabs(after1 - 0.7f * (1 - std::exp(-0.7f))) < 1e-5f);  // 7/s
    float back = 0.7f;
    for (int i = 0; i < 300; ++i) back = StepHeadYaw(back, 0.0f, false, 1.0f / 60.0f, p);
    CHECK(back == 0.0f);  // volta ao neutro
    CHECK(StepHeadYaw(0.3f, 0.0f, false, 0.0f, p) == 0.3f);
    CHECK(std::fabs(StepHeadYaw(0, 0.7f, true, 10.0f, p) - 0.7f * (1 - std::exp(-7.0f * 0.25f))) < 1e-5f);
}

// ------------------------------------------------------------------ olhar: rig de 4 ossos
static bool NearM(const Mat3& a, const Mat3& b, float tol = 1e-4f) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (std::fabs(a.m[i][j] - b.m[i][j]) > tol) return false;
    return true;
}
static Mat3 RandomRotation(std::mt19937& rng) {
    std::uniform_real_distribution<float> d(-1.0f, 1.0f), a(-3.1f, 3.1f);
    return Mul(Mul(RowRotation(d(rng), d(rng), d(rng) + 0.01f, a(rng)), RowRotation(0, 0, 1, a(rng))),
               RowRotation(1, d(rng), 0, a(rng)));
}

TEST(head_rig_matrix_conventions) {
    // Yaw positivo = anti-horário: a frente (0,1,0) vai para a esquerda (-1,0,0).
    const Mat3 q = RowRotation(0, 0, 1, 1.5707963f);
    const float fx = 0 * q.m[0][0] + 1 * q.m[1][0], fy = 0 * q.m[0][1] + 1 * q.m[1][1];
    CHECK(std::fabs(fx + 1.0f) < 1e-5f && std::fabs(fy) < 1e-5f);
    CHECK(std::fabs(SignedYawTo(0, 1, fx, fy) - 1.5707963f) < 1e-4f);
    // Pitch positivo em torno do eixo "direita" (1,0,0): a frente sobe.
    const Mat3 up = RowRotation(1, 0, 0, 0.5f);
    CHECK(std::fabs(up.m[1][2] - std::sin(0.5f)) < 1e-5f);
    // Ortonormal.
    CHECK(NearM(Mul(q, Transpose(q)), Mat3::Identity()));

    std::mt19937 rng(1234);
    int crossAgree = 0;
    for (int i = 0; i < 200; ++i) {
        const Mat3 P = RandomRotation(rng), L = RandomRotation(rng), Q = RandomRotation(rng);
        // Linhas: W = L P.
        const Mat3 Lr = LocalForWorldRotation(MatrixConvention::Rows, L, P, Q);
        const Mat3 Wb = Mul(L, P), Wa = Mul(Lr, P);
        CHECK(NearM(Wa, Mul(Wb, Q)));
        CHECK(WorldRotatedBy(MatrixConvention::Rows, Wb, Wa, Q));
        // Colunas: W = P L.
        const Mat3 Lc = LocalForWorldRotation(MatrixConvention::Columns, L, P, Q);
        const Mat3 Wb2 = Mul(P, L), Wa2 = Mul(P, Lc);
        CHECK(WorldRotatedBy(MatrixConvention::Columns, Wb2, Wa2, Q));
        // A convenção errada quase nunca confere: é isso que a calibração usa.
        if (WorldRotatedBy(MatrixConvention::Columns, Wb, Wa, Q)) ++crossAgree;
    }
    CHECK(crossAgree < 5);
    // Frente conforme convenção.
    Mat3 w = Mat3::Identity();
    w = Mul(w, RowRotation(0, 0, 1, 0.3f));
    float x, y, z;
    ForwardOf(MatrixConvention::Rows, w, x, y, z);
    CHECK(std::fabs(SignedYawTo(0, 1, x, y) - 0.3f) < 1e-4f);
    ForwardOf(MatrixConvention::Columns, Transpose(w), x, y, z);
    CHECK(std::fabs(SignedYawTo(0, 1, x, y) - 0.3f) < 1e-4f);
}

TEST(head_rig_spring) {
    float v = 0, x = 0;
    float prev = 0;
    bool monotonic = true;
    for (int i = 0; i < 120; ++i) {
        x = SmoothDamp(x, 1.0f, v, 0.16f, 100.0f, 1.0f / 60.0f);
        if (x < prev - 1e-6f || x > 1.0f + 1e-6f) monotonic = false;  // sem ultrapassar
        prev = x;
    }
    CHECK(monotonic);
    CHECK(std::fabs(x - 1.0f) < 1e-3f);
    // Começa devagar (sem tranco): o primeiro quadro anda pouco.
    float v2 = 0, x2 = SmoothDamp(0, 1.0f, v2, 0.16f, 100.0f, 1.0f / 60.0f);
    CHECK(x2 > 0.0f && x2 < 0.05f);
    // Velocidade máxima.
    float v3 = 0, x3 = 0;
    for (int i = 0; i < 6; ++i) x3 = SmoothDamp(x3, 10.0f, v3, 0.16f, 2.0f, 1.0f / 60.0f);
    CHECK(x3 <= 2.0f * 6.0f / 60.0f + 0.02f);
    // dt inválido não mexe.
    float v4 = 0;
    CHECK(SmoothDamp(0.4f, 0.0f, v4, 0.2f, 5.0f, 0.0f) == 0.4f);
}

TEST(head_rig_solver) {
    HeadTrackingParams p;
    std::array<bool, kHeadBoneCount> all{true, true, true, true};
    std::array<float, kHeadBoneCount> ys{}, ps{};
    HeadShares(p, all, ys, ps);
    CHECK(std::fabs(ys[0] + ys[1] + ys[2] + ys[3] - 1.0f) < 1e-5f);
    CHECK(ys[kBoneHead] > ys[kBoneNeck] && ys[kBoneNeck] > ys[kBoneChest] && ys[kBoneChest] > ys[kBoneSpine]);
    CHECK(ps[kBoneSpine] == 0 && ps[kBoneChest] == 0 && std::fabs(ps[2] + ps[3] - 1.0f) < 1e-5f);
    // Esqueleto sem SPINE2: renormaliza.
    std::array<bool, kHeadBoneCount> noSpine{false, true, true, true};
    HeadShares(p, noSpine, ys, ps);
    CHECK(ys[kBoneSpine] == 0 && std::fabs(ys[1] + ys[2] + ys[3] - 1.0f) < 1e-5f);

    // Por cima do ombro: ~110° no total, a cabeça chega antes do tronco.
    HeadAimSolver s;
    AimResult aim;
    aim.active = true;
    aim.yaw = 1.9f;
    aim.pitch = 0.2f;
    s.Update(aim, all, 0.1f, p);
    HeadShares(p, all, ys, ps);
    const float headFrac = s.Yaw(kBoneHead) / (1.9f * ys[kBoneHead]);
    const float spineFrac = s.Yaw(kBoneSpine) / (1.9f * ys[kBoneSpine]);
    CHECK(headFrac > spineFrac);
    for (int i = 0; i < 180; ++i) s.Update(aim, all, 1.0f / 60.0f, p);
    CHECK(std::fabs(s.TotalYaw() - 1.9f) < 0.01f);
    CHECK(std::fabs(s.TotalPitch() - 0.2f) < 0.01f);
    CHECK(s.Yaw(kBoneHead) < 1.0f);  // nenhum osso sozinho passa de ~57°
    // Zona morta: tremor pequeno do alvo (±0,01 rad a cada quadro) quase não mexe a pose.
    const float before = s.TotalYaw();
    float maxDev = 0;
    for (int i = 0; i < 60; ++i) {
        aim.yaw = 1.9f + ((i & 1) ? 0.01f : -0.01f);
        s.Update(aim, all, 1.0f / 60.0f, p);
        maxDev = std::max(maxDev, std::fabs(s.TotalYaw() - before));
    }
    CHECK(maxDev < 0.002f);
    // Mudança real passa da zona e é seguida sem degraus.
    aim.yaw = 1.5f;
    float last = s.TotalYaw(), maxStep = 0;
    for (int i = 0; i < 120; ++i) {
        s.Update(aim, all, 1.0f / 60.0f, p);
        maxStep = std::max(maxStep, std::fabs(s.TotalYaw() - last));
        last = s.TotalYaw();
    }
    CHECK(std::fabs(s.TotalYaw() - 1.5f) < 0.01f);
    CHECK(maxStep < p.maxSpeed / 60.0f + 1e-3f);
    aim.yaw = 1.9f;
    for (int i = 0; i < 180; ++i) s.Update(aim, all, 1.0f / 60.0f, p);
    // Volta gradual: não zera no primeiro quadro, mas chega exatamente a zero.
    AimResult none;
    s.Update(none, all, 1.0f / 60.0f, p);
    CHECK(s.TotalYaw() > 1.5f);
    for (int i = 0; i < 240; ++i) s.Update(none, all, 1.0f / 60.0f, p);
    CHECK(s.Neutral());
    // Quadro longo (carregamento) não vira salto.
    s.Update(aim, all, 5.0f, p);
    CHECK(s.TotalYaw() < 1.9f);
    s.Snap();
    CHECK(s.Neutral());
}

TEST(head_rig_aim) {
    HeadTrackingParams p;
    // Alvo à esquerda e acima.
    AimResult r = AimAtPoint(0, 1, 0, 0, 100, -200, 0, 150, p);
    CHECK(r.active && r.yaw > 1.5f && r.pitch > 0.2f && r.pitch <= p.maxPitchUp + 1e-6f);
    // Atrás: limitado ao máximo.
    r = AimAtPoint(0, 1, 0, 0, 0, 10, -300, 0, p);
    CHECK(r.active && std::fabs(r.yaw) <= p.maxYaw + 1e-6f);
    // Em cima da cabeça: sem direção horizontal, inativo.
    r = AimAtPoint(0, 1, 0, 0, 0, 0.5f, 0, 300, p);
    CHECK(!r.active);

    CameraAimState st;
    CameraAimInput in;
    in.headZ = 120;
    // Câmera atrás, olhando para frente: segue a câmera (yaw ~0).
    in.camX = 0; in.camY = -250; in.camZ = 150;
    in.camFwdX = 0; in.camFwdY = 1; in.camFwdZ = -0.1f;
    r = AimFromCamera(in, st, p);
    CHECK(r.active && !st.eyeContact && std::fabs(r.yaw) < 1e-4f && r.pitch < 0);
    // Câmera girada para a direita, apontando para a esquerda-frente: olha por cima do ombro esquerdo.
    in.camX = 250; in.camY = 80; in.camFwdX = -1; in.camFwdY = -0.3f; in.camFwdZ = 0;
    r = AimFromCamera(in, st, p);
    CHECK(r.active && r.yaw > 1.5f && r.yaw <= p.maxYaw + 1e-6f);
    // Câmera de frente para o rosto: contato visual (olha PARA a câmera, à direita).
    in.camX = 100; in.camY = 250; in.camFwdX = -0.3f; in.camFwdY = -1;
    r = AimFromCamera(in, st, p);
    CHECK(r.active && st.eyeContact && r.yaw < 0 && r.yaw > -0.785f);
    // Histerese: um pouco além do limite mantém o contato visual...
    const float a = p.eyeContactAngle + 0.08f;
    in.camX = std::sin(a) * 250.0f; in.camY = std::cos(a) * 250.0f;  // à direita, a rad da frente
    r = AimFromCamera(in, st, p);
    CHECK(st.eyeContact);
    // ...mas não entra nele partindo de fora.
    CameraAimState fresh;
    r = AimFromCamera(in, fresh, p);
    CHECK(!fresh.eyeContact);
    // Câmera à frente com look_at_camera desligado: a direção aponta para trás → neutro.
    p.lookAtCamera = false;
    CameraAimState st2;
    in.camX = 0; in.camY = 250; in.camFwdX = 0; in.camFwdY = -1;
    r = AimFromCamera(in, st2, p);
    CHECK(!r.active);
}

TEST(head_rig_chain_composition) {
    // Simula o gancho: cadeia coluna→peito→pescoço→cabeça, aplicando do pai para o
    // filho e recalculando os mundos (como CallNodeUpdate). A cabeça termina girada
    // exatamente pelo produto das rotações, nas duas convenções.
    std::mt19937 rng(77);
    for (auto conv : {MatrixConvention::Rows, MatrixConvention::Columns}) {
        for (int trial = 0; trial < 50; ++trial) {
            Mat3 root = RandomRotation(rng);
            std::array<Mat3, kHeadBoneCount> local;
            for (auto& l : local) l = RandomRotation(rng);
            auto worlds = [&]() {
                std::array<Mat3, kHeadBoneCount> w;
                Mat3 parent = root;
                for (int b = 0; b < kHeadBoneCount; ++b) {
                    w[b] = conv == MatrixConvention::Rows ? Mul(local[b], parent) : Mul(parent, local[b]);
                    parent = w[b];
                }
                return w;
            };
            const Mat3 headBefore = worlds()[kBoneHead];
            Mat3 qTotal = Mat3::Identity();
            for (int b = 0; b < kHeadBoneCount; ++b) {
                const Mat3 q = Mul(RowRotation(0, 0, 1, 0.3f + 0.1f * b), RowRotation(1, 0.2f, 0, 0.05f * b));
                const Mat3 parent = b == 0 ? root : worlds()[b - 1];
                local[b] = LocalForWorldRotation(conv, local[b], parent, q);
                qTotal = Mul(qTotal, q);
            }
            CHECK(WorldRotatedBy(conv, headBefore, worlds()[kBoneHead], qTotal, 1e-3f));
        }
    }
}

TEST(own_assets_play_through_std_fs) {
    auto fs = MakeStdFileSystem(g_ownSamples);
    FakeAudio audio;
    EngineDeps d;
    d.fs = fs.get();
    d.audio = &audio;
    Engine e(d);
    const char* files[] = {"Sound/FX/AudioHeadTest/Caption/Fala.wav", "Sound/FX/AudioHeadTest/LipSparse/Fala.fuz",
                           "Sound/FX/AudioHeadTest/Tom3/Fala.fuz", "Sound/FX/AudioHeadTest/Formats/pcm8_stereo_11k.wav"};
    for (const char* f : files) CHECK(e.PlayFile(f, 0, 1, "", "", false) > 0);
    e.SetGameLanguage("ptbr");
    int h = e.PlayFile("Sound/FX/AudioHeadTest/Caption/Fala.wav", 0, 1, "", "", false);
    CHECK(e.GetHandleCaption(h).find("\xC3\x81rea") == 0);
    std::set<std::string> seen;
    for (int i = 0; i < 8; ++i) seen.insert(e.GetHandlePath(e.PlayFolder("Sound/FX/AudioHeadTest/Folder", 0, 1, "", "", false)));
    CHECK(seen.size() == 4 && !seen.count(""));
    CHECK(e.LookupAudioStem("F4SE/Plugins/AudioHead/Test/StemMap.toml", "Fallout4.esm/151446") == "Starlight Drive-In");
    CHECK(e.LookupAudioStem("F4SE/Plugins/AudioHead/Test/StemMap.toml", "fallout4.esm/151446").empty());  // exata
    CHECK(e.LookupAudioStem("F4SE/Plugins/AudioHead/Test/StemMap.toml", "Fallout4.esm/1").empty());
    CHECK(e.LookupAudioStem("F4SE/Plugins/AudioHead/Test/StemMap.toml", "Fallout4.esm/2").empty());
    CHECK(e.NearbyDiscoveryMarker("F4SE/Plugins/AudioHead/Test/Discovery.toml", "Fallout4.esm/3988", -79100, 90100, 7800) == "Sanctuary");
    CHECK(e.NearbyDiscoveryMarker("F4SE/Plugins/AudioHead/Test/Discovery.toml", "Fallout4.esm/3988", 0, 0, 0).empty());
}

// Concorrência: chamadas do "Papyrus" em várias threads enquanto o "tick de UI" roda.
// O backend falso é protegido por um mutex próprio, como o XAudio2 real.
class LockedAudio : public FakeAudio {
public:
    std::mutex mu;
    uint64_t CreateVoice(std::shared_ptr<const AudioClip> c) override { std::lock_guard<std::mutex> l(mu); return FakeAudio::CreateVoice(std::move(c)); }
    bool Start(uint64_t id) override { std::lock_guard<std::mutex> l(mu); return FakeAudio::Start(id); }
    bool Pause(uint64_t id) override { std::lock_guard<std::mutex> l(mu); return FakeAudio::Pause(id); }
    bool Resume(uint64_t id) override { std::lock_guard<std::mutex> l(mu); return FakeAudio::Resume(id); }
    void Destroy(uint64_t id) override { std::lock_guard<std::mutex> l(mu); FakeAudio::Destroy(id); }
    bool SetGain(uint64_t id, float g) override { std::lock_guard<std::mutex> l(mu); return FakeAudio::SetGain(id, g); }
    bool Query(uint64_t id, uint64_t& p, bool& f) override { std::lock_guard<std::mutex> l(mu); return FakeAudio::Query(id, p, f); }
    void Advance(double s) { std::lock_guard<std::mutex> l(mu); FakeAudio::Advance(s); }
};

TEST(engine_concurrent_calls) {
    MemFs fs;
    LockedAudio audio;
    FakeGame game;
    FakeHud hud;
    FakeFace face;
    FakeHead head;
    game.Actor(5);
    face.Bind(5, 77);
    fs.Put("F4SE\\Plugins\\AudioHead\\AudioHead.toml", std::string(kGoodConfig));
    auto w = MakeWav(1, 22050, 16, 4410);
    for (int i = 0; i < 4; ++i) fs.Put("C\\f" + std::to_string(i) + ".wav", w);
    fs.Put("C\\f0.toml", std::string("en = \"x\"\n"));
    EngineDeps d;
    d.fs = &fs; d.audio = &audio; d.game = &game; d.hud = &hud; d.face = &face; d.head = &head;
    d.rngSeed = 5;
    Engine e(d);
    e.ReloadConfig();
    std::atomic<bool> stop{false};
    std::thread ui([&] {
        while (!stop.load()) { audio.Advance(0.02); e.Tick(); }
    });
    std::vector<std::thread> vm;
    for (int t = 0; t < 4; ++t) {
        vm.emplace_back([&, t] {
            for (int i = 0; i < 300; ++i) {
                int h = (i % 3 == 0) ? e.PlayFolder("C", t == 0 ? 5 : 0, 1.0f, "voice", t == 1 ? "ch" : "", true)
                                     : e.PlayFile("C/f0.wav", 0, 0.5f, "sfx", "", false);
                e.IsHandlePlaying(h);
                e.GetHandleCaption(h);
                e.SetGroupVolume("sfx", 0.5f + 0.1f * (i % 3));
                e.DuckGroup("voice", 0.3f);
                if (i % 5 == 0) e.StopHandle(h);
                if (i % 50 == 0) e.ReloadConfig();
                if (i % 97 == 0) e.StopAllAudio();
                e.IsLipSyncActive(5);
                e.TrackPlayerHead(h, 5);
            }
        });
    }
    for (auto& th : vm) th.join();
    e.ResetForLifecycle(Engine::ResetReason::PreLoadGame);
    stop.store(true);
    ui.join();
    CHECK(e.ActiveVoiceCount() == 0);
}

TEST(headtracking_pause_menus) {
    // Padrão: criação de personagem e posar pausam o olhar.
    HeadTrackingParams p;
    CHECK(MenuPausesHead(p, "LooksMenu") && MenuPausesHead(p, "looksmenu") && MenuPausesHead(p, "ScreenArcherMenu"));
    CHECK(!MenuPausesHead(p, "PipboyMenu") && !MenuPausesHead(p, "DialogueMenu"));
    auto c = ParseConfig("[headtracking]\npause_menus = [\"LooksMenu\", \"WorkshopMenu\"]\n");
    CHECK(c.ok && c.value.warnings.empty());
    CHECK(MenuPausesHead(c.value.headTracking, "WorkshopMenu") && !MenuPausesHead(c.value.headTracking, "ScreenArcherMenu"));
    auto none = ParseConfig("[headtracking]\npause_menus = []\n");
    CHECK(none.ok && !MenuPausesHead(none.value.headTracking, "LooksMenu"));
    CHECK(!ParseConfig("[headtracking]\npause_menus = \"LooksMenu\"\n").ok);
    CHECK(!ParseConfig("[headtracking]\npause_menus = [\"\"]\n").ok);
    CHECK(!ParseConfig("[headtracking]\npause_menus = [1]\n").ok);
    auto d = ReadAll(std::string(CONFIG_DIR) + "/AudioHead.toml");
    auto shipped = ParseConfig(std::string_view(reinterpret_cast<const char*>(d.data()), d.size()));
    CHECK(shipped.ok && MenuPausesHead(shipped.value.headTracking, "LooksMenu"));
}

TEST(config_headtracking_keys) {
    auto c = ParseConfig("[headtracking]\nmax_yaw = 2.0\nmax_pitch_up = 0.6\nmax_pitch_down = 0.3\n"
                         "share_spine = 0\nshare_head = 0.7\nsmooth_time = 0.2\nbody_lag = 2.5\n"
                         "follow_with_weapon_drawn = true\neye_contact_angle = 1.0\n");
    CHECK(c.ok && c.value.warnings.empty());
    const auto& h = c.value.headTracking;
    CHECK(h.maxYaw == 2.0f && h.maxPitchUp == 0.6f && h.maxPitchDown == 0.3f);
    CHECK(h.shareSpine == 0.0f && h.shareHead == 0.7f && h.smoothTime == 0.2f && h.bodyLag == 2.5f);
    CHECK(h.followWithWeaponDrawn && h.eyeContactAngle == 1.0f);
    // Nomes antigos continuam valendo (configs antigas).
    auto old = ParseConfig("[headtracking]\nmax_yaw = 0.7\naim_rate = 7.0\nrelease_rate = 6.0\ncamera_max_pitch = 0.35\n");
    CHECK(old.ok && old.value.warnings.empty());
    CHECK(old.value.headTracking.maxPitchUp == 0.35f && old.value.headTracking.maxPitchDown == 0.35f);
    CHECK(std::fabs(old.value.headTracking.smoothTime - 1.2f / 7.0f) < 1e-5f);
    // Nome novo vence o antigo quando os dois aparecem.
    auto both = ParseConfig("[headtracking]\naim_rate = 7.0\nsmooth_time = 0.3\n");
    CHECK(both.ok && both.value.headTracking.smoothTime == 0.3f);
    CHECK(!ParseConfig("[headtracking]\nmax_yaw = 3.0\n").ok);
    CHECK(!ParseConfig("[headtracking]\nbody_lag = 0.5\n").ok);
    CHECK(!ParseConfig("[headtracking]\nfollow_in_combat = 1\n").ok);
    CHECK(!ParseConfig("[headtracking]\nshare_spine = 0\nshare_chest = 0\nshare_neck = 0\nshare_head = 0\n").ok);
    // Config enviada: amplitude de ~110°.
    auto d = ReadAll(std::string(CONFIG_DIR) + "/AudioHead.toml");
    auto shipped = ParseConfig(std::string_view(reinterpret_cast<const char*>(d.data()), d.size()));
    CHECK(shipped.ok && shipped.value.headTracking.maxYaw > 1.8f);
}

TEST(shipped_config_files_are_valid) {
    for (const char* f : {"/AudioHead.toml", "/test/AudioHead.toml"}) {
        auto d = ReadAll(std::string(CONFIG_DIR) + f);
        auto c = ParseConfig(std::string_view(reinterpret_cast<const char*>(d.data()), d.size()));
        CHECK(!d.empty() && c.ok);
        CHECK(c.value.warnings.empty());
    }
    auto h = ReadAll(std::string(CONFIG_DIR) + "/HelloCatalog.toml");
    auto hc = ParseHelloCatalog(std::string_view(reinterpret_cast<const char*>(h.data()), h.size()));
    CHECK(hc.ok && hc.value.size() == 77);
    CHECK(hc.value.at("Fallout4.esm/249887").reaction == 5 && hc.value.at("Fallout4.esm/249887").requiredQuest == "Fallout4.esm/392592");
    CHECK(hc.value.at("Fallout4.esm/1869964").reaction == 1);
}

int main(int argc, char** argv) {
    g_ownSamples = SAMPLES_DIR;
    if (argc > 1) g_userSamples = argv[1];
    SetLogLevel(LogLevel::Warn);
    SetLogSink([](LogLevel, const std::string& m) { std::printf("    log: %s\n", m.c_str()); });
    for (auto& t : Registry()) {
        g_current = t.first;
        const int before = g_failures;
        std::printf("[ RUN  ] %s\n", t.first.c_str());
        t.second();
        std::printf("[ %s ] %s\n", g_failures == before ? " OK " : "FAIL", t.first.c_str());
    }
    std::printf("\n%d verificações, %d falhas, %zu testes\n", g_checks, g_failures, Registry().size());
    return g_failures ? 1 : 0;
}
