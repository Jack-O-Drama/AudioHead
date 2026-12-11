// Máquinas de estado que só rodam na tarefa de UI: posse do campo de legenda
// vanilla, posse dos morphs faciais e rastreamento de Hello.
#pragma once

#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <set>

#include "core/interfaces.h"

namespace ah {

// ------------------------------------------------------------------ legenda
struct CaptionWish {
    int handle = 0;
    std::string text;
    std::string speaker;
};

class CaptionArbiter {
public:
    // wish nulo = nenhuma legenda elegível agora.
    void Update(const CaptionWish* wish, bool dialogueOpen, IHudSubtitle& hud);
    // Solta imediatamente (pausa, StopAll). Restaura só se o campo ainda for nosso.
    void Release(IHudSubtitle& hud);
    // Esquece tudo sem tocar no HUD (troca de save, menu principal).
    void Reset();
    // Esquece handles cedidos que já não existem.
    void Prune(const std::set<int>& liveHandles);

    int OwnedHandle() const { return owned_; }
    bool HasYielded(int handle) const { return yielded_.count(handle) != 0; }

private:
    void ReleaseOwned(IHudSubtitle& hud, bool restore);

    int owned_ = 0;
    HudState saved_;
    HudState written_;  // como o HUD guardou o nosso texto (lido após escrever)
    int reasserts_ = 0;
    std::set<int> yielded_;
    std::string lastUnavailable_;
};

// ------------------------------------------------------------------ morphs faciais
enum class LipSource { V1, Tom3, Amplitude };

struct LipWish {
    uint32_t actor = 0;  // handle de referência
    int handle = 0;      // voz
    LipSource source = LipSource::V1;
    std::vector<float> raw;  // canais brutos no cursor (V1: 60, TOM3: 53)
    float amplitude = 0;     // Amplitude: valor de JawOpen
};

// Posse por morph:
//  - adquire o morph m quando a contribuição desejada > 0,015 e o peso atual
//    está em [0, 0,02]; guarda o valor atual como base;
//  - se o valor atual divergir da última escrita, cede aquele morph e não o
//    readquire na mesma sessão de posse;
//  - ao fim (voz terminou, troca de voz/canal, pausa, diálogo vanilla, troca da
//    instância FaceGen, descarregamento, recarga) devolve a base só dos morphs
//    que ainda coincidem com a última escrita, na instância retida.
class LipDriver {
public:
    static constexpr float kAcquireThreshold = 0.015f;
    static constexpr float kAcquireMaxCurrent = 0.02f;
    static constexpr float kMatchEpsilon = 1e-4f;

    void Update(const std::vector<LipWish>& wishes, bool blockAll, IFaceMorphs& face,
                const LipConversionTables& tables);
    void ReleaseAll(IFaceMorphs& face);  // restaura e solta as referências
    bool IsActive(uint32_t actor) const;
    size_t SessionCount() const { return sessions_.size(); }

private:
    enum : uint8_t { kFree = 0, kOwned = 1, kCeded = 2 };
    struct Session {
        int handle = 0;
        uint64_t instance = 0;
        std::array<uint8_t, kFaceMorphCount> state{};
        FaceWeights baseline{};
        FaceWeights written{};
        bool AnyOwned() const;
    };
    void End(uint32_t actor, Session& s, IFaceMorphs& face, const char* why);
    void Publish();

    std::map<uint32_t, Session> sessions_;  // por ator
    mutable std::mutex publishMutex_;
    std::set<uint32_t> published_;
};

// ------------------------------------------------------------------ Hello
struct HelloReaction {
    int code = 0;                // 1..14
    uint32_t speaker = 0;        // handle de referência
    uint32_t info = 0;           // FormID do INFO
    uint32_t requiredQuest = 0;  // FormID completo ou 0
    double time = 0;
};

// Separa a observação de fala (capturada no jogo) da regra de resposta (catálogo).
//  - candidato nasce numa fala observada de INFO catalogado e expira em 15 s;
//  - vira resposta pronta após 125 ms sem nova fala observada; a pronta expira em 2 s;
//  - duplicatas (mesmo falante e INFO) não geram reação dupla;
//  - INFO desconhecido nunca gera resposta (pode orientar o olhar ambiente);
//  - Take consome a pronta uma vez; Delivered() descreve essa mesma entrega.
class HelloTracker {
public:
    struct Known {
        int code = 0;
        uint32_t requiredQuest = 0;
    };
    static constexpr double kQuietSec = 0.125;
    static constexpr double kCandidateTtl = 15.0;
    static constexpr double kReadyTtl = 2.0;
    static constexpr double kDuplicateWindow = 15.0;

    void SetCatalog(std::map<uint32_t, Known> catalog);
    size_t CatalogSize() const;
    bool IsKnown(uint32_t info) const;

    // Fala vanilla de um falante já validado (ACHR, 3D, célula, distância, não jogador).
    // Retorna true se criou candidato.
    bool Observe(uint32_t speaker, uint32_t info, bool directed, double now);
    // Promoções e expirações; clear = pausa relevante, diálogo.
    void Update(double now, bool clear);
    int Take(double now);
    bool HasDelivered() const;
    HelloReaction Delivered() const;
    void Reset();

    // Última fala vanilla validada (qualquer INFO), para o olhar ambiente.
    uint32_t LastSpeaker() const;
    double LastSpeechTime() const;

private:
    mutable std::mutex m_;
    std::map<uint32_t, Known> catalog_;
    std::optional<HelloReaction> candidate_, ready_, delivered_;
    std::deque<HelloReaction> recent_;  // entregues/prontas recentes, para duplicatas
    double lastSpeech_ = -1e9;
    uint32_t lastSpeaker_ = 0;
};

// ------------------------------------------------------------------ yaw da cabeça
// Matemática pura do olhar do jogador (aplicada pelo gancho no update do jogador).
// Ângulo assinado (rad) entre a frente (fx, fy) e a direção ao alvo (dx, dy) no plano XY.
float SignedYawTo(float fx, float fy, float dx, float dy);
// Aproximação exponencial do yaw atual ao desejado (limitado a ±maxYaw).
float StepHeadYaw(float current, float desired, bool tracking, float dt, const HeadTrackingParams& p);

}  // namespace ah
