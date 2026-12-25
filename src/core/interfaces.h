// Fronteiras entre o núcleo portátil e o mundo externo (XAudio2, jogo, HUD,
// FaceGen, olhar). A camada F4SE implementa estas interfaces; os testes usam
// versões falsas.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/audio_formats.h"
#include "core/lip.h"

namespace ah {

// ------------------------------------------------------------------ áudio
class IAudioBackend {
public:
    virtual ~IAudioBackend() = default;
    // 0 = falha. A voz é criada parada; Start a inicia.
    virtual uint64_t CreateVoice(std::shared_ptr<const AudioClip> clip) = 0;
    virtual bool Start(uint64_t id) = 0;
    virtual bool Pause(uint64_t id) = 0;
    virtual bool Resume(uint64_t id) = 0;
    virtual void Destroy(uint64_t id) = 0;
    virtual bool SetGain(uint64_t id, float gain) = 0;
    // Amostras (quadros) efetivamente reproduzidas e se a fila terminou.
    virtual bool Query(uint64_t id, uint64_t& samplesPlayed, bool& finished) = 0;
};

// ------------------------------------------------------------------ jogo
struct ActorSample {
    bool exists = false;   // referência resolvida pelo handle e não deletada
    bool has3D = false;
    bool isActor = false;  // ACHR
    bool isPlayer = false;
    bool talkingKnown = false;  // IsTalking verificado para este runtime
    bool talking = false;
    float x = 0, y = 0, z = 0;
    uint32_t cellId = 0;
    bool interior = false;
    uint64_t worldspaceKey = 0;  // identidade do espaço exterior
    std::string displayName;
};

struct GameSnapshot {
    bool paused = false;
    bool dialogueMenuOpen = false;
    bool cameraAllowsHeadTracking = true;  // terceira pessoa
    ActorSample player;
};

class IGame {
public:
    virtual ~IGame() = default;
    // Chamados somente dentro do tick (tarefa de UI do jogo).
    virtual GameSnapshot SampleGame() = 0;
    virtual ActorSample SampleActor(uint32_t refHandle) = 0;
};

// ------------------------------------------------------------------ HUD
struct HudState {
    std::string text;
    std::string speaker;
    bool clipVisible = false;
    bool textVisible = false;
    bool speakerVisible = false;
    double clipAlpha = 0.0;
};

class IHudSubtitle {
public:
    virtual ~IHudSubtitle() = default;
    virtual bool Read(HudState& out) = 0;
    virtual bool Show(const std::string& text, const std::string& speaker) = 0;
    virtual bool Restore(const HudState& saved) = 0;
    virtual std::string LastError() const = 0;
};

// ------------------------------------------------------------------ FaceGen
using MorphMask = std::array<bool, kFaceMorphCount>;

// Instâncias FaceGen são identificadas por um id opaco (não é ponteiro cru para
// o chamador). Retain/Release mantêm uma referência intrusiva enquanto houver
// pesos do plugin, para restaurar a instância antiga mesmo que ela saia do ator.
class IFaceMorphs {
public:
    virtual ~IFaceMorphs() = default;
    virtual bool Available() const = 0;
    virtual std::string UnavailableReason() const = 0;
    // Instância FaceGen atual do ator (0 = sem instância ou guardas falharam).
    virtual uint64_t Resolve(uint32_t actorHandle) = 0;
    // Diálogo vanilla dirige a face (IsTalking, sinal de diálogo do ator ou DialogueMenu).
    virtual bool VanillaOwnsFace(uint32_t actorHandle) = 0;
    virtual bool Retain(uint64_t instance) = 0;
    virtual void Release(uint64_t instance) = 0;
    // Só para instâncias retidas. Leitura e escrita sob o lock da instância.
    virtual bool Read(uint64_t instance, FaceWeights& current, uint32_t& poseSet) = 0;
    virtual bool Write(uint64_t instance, const MorphMask& mask, const FaceWeights& values) = 0;
};

// ------------------------------------------------------------------ olhar
struct HeadTrackingParams {
    // Amplitude (rad). Yaw total distribuído entre coluna, peito, pescoço e cabeça.
    float maxYaw = 1.92f;        // ~110°: quase por cima do ombro
    float maxPitchUp = 0.50f;
    float maxPitchDown = 0.40f;
    float maxYawWeapon = 0.9f;   // com arma em punho: só pescoço e cabeça, até este ângulo
    // Parcelas do yaw por osso (renormalizadas conforme os ossos existentes).
    float shareSpine = 0.10f;
    float shareChest = 0.17f;
    float shareNeck = 0.28f;
    float shareHead = 0.45f;
    // Movimento: mola criticamente amortecida.
    float smoothTime = 0.16f;    // s, cabeça ao mirar
    float releaseTime = 0.35f;   // s, volta ao neutro
    float bodyLag = 1.8f;        // o tronco é este tanto mais lento que a cabeça
    float maxSpeed = 7.0f;       // rad/s
    float deadZone = 0.03f;      // rad: variações menores não mexem a cabeça
    float maxDistance = 1024.0f;
    bool invertYaw = false;
    // Câmera (sem pedido de fala).
    bool followCamera = false;
    bool lookAtCamera = true;
    // Câmera à frente do rosto (até este ângulo): olha PARA a câmera.
    float eyeContactAngle = 0.785f;
    // Senão segue a direção da câmera até este ângulo (por cima do ombro); além: neutro.
    float cameraMaxAngle = 2.10f;
    bool followWithWeaponDrawn = false;
    bool followInCombat = false;
    // Menus que pausam o olhar (cabeça reta e parada enquanto abertos): criação de
    // personagem e posar, onde o giro atrapalha.
    std::vector<std::string> pauseMenus = {"LooksMenu", "ScreenArcherMenu"};
    // Compatibilidade (versões anteriores): exponencial simples.
    float aimRate = 7.0f;
    float releaseRate = 6.0f;
};

class IHeadTracker {
public:
    virtual ~IHeadTracker() = default;
    virtual bool Available() const = 0;
    virtual std::string UnavailableReason() const = 0;
    virtual void SetParams(const HeadTrackingParams& p) = 0;
    // Alvo do olhar do jogador (handle de referência); 0 = soltar com retorno gradual.
    virtual void SetTarget(uint32_t targetHandle) = 0;
    // Corta imediatamente (recarga): sem retorno gradual, restaura se ainda for nossa a pose.
    virtual void Reset() = 0;
    // Abertura/fechamento de menu (nome do jogo, ex.: "LooksMenu").
    virtual void OnMenu(const std::string& menu, bool opening) {
        (void)menu;
        (void)opening;
    }
};

// O menu está na lista pause_menus? (sem diferenciar maiúsculas ASCII)
bool MenuPausesHead(const HeadTrackingParams& p, const std::string& menu);

}  // namespace ah
