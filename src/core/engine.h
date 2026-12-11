// Motor do AudioHead: tabela de vozes, grupos, canais, configuração, legendas,
// lip sync, olhar e Hello. Independe de Windows/F4SE; a camada de plugin
// injeta as implementações reais das interfaces.
//
// Threads:
//  - funções de API (Play*, Stop*, Set*...) podem vir de qualquer thread do Papyrus;
//  - Tick() roda só na tarefa de UI do jogo e é o único lugar que toca jogo/HUD/face;
//  - o backend de áudio é chamado sob o mutex do motor.
#pragma once

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <set>

#include "core/arbiters.h"
#include "core/config.h"
#include "core/folder_picker.h"
#include "core/interfaces.h"
#include "core/paths.h"

namespace ah {

// Atenuação por distância: cheio até 128 unidades, linear até zero em 2048.
float DistanceAttenuation(float distance);

struct EngineDeps {
    IFileSystem* fs = nullptr;
    IAudioBackend* audio = nullptr;
    IGame* game = nullptr;           // pode ser nulo nos testes de API pura
    IHudSubtitle* hud = nullptr;
    IFaceMorphs* face = nullptr;
    IHeadTracker* head = nullptr;
    std::function<double()> clock;   // segundos monotônicos
    uint32_t rngSeed = 0;            // 0 = semente aleatória
    std::string configPath = "F4SE\\Plugins\\AudioHead\\AudioHead.toml";
    // Resolve "Plugin.esm/decimal" para FormID completo (0 se o plugin não estiver carregado).
    std::function<uint32_t(const std::string&)> resolveFormKey;
};

struct PlayRequest {
    std::string path;         // relativo a Data, já normalizado
    uint32_t actor = 0;       // handle de referência a seguir (0 = sem ator, 2D)
    float volume = 1.0f;
    std::string group;
    std::string channel;
    bool wantLipSync = false;
};

class Engine {
public:
    explicit Engine(EngineDeps deps);
    ~Engine();

    // ----- configuração
    bool ReloadConfig();
    bool HasConfig() const;
    void SetGameLanguage(const std::string& sLanguage);  // valor de sLanguage:General

    // ----- reprodução (handle > 0 ou 0 em falha)
    int PlayFile(const std::string& dataRelativePath, uint32_t actor, float volume, const std::string& group,
                 const std::string& channel, bool wantLipSync);
    int PlayFolder(const std::string& dataRelativeFolder, uint32_t actor, float volume, const std::string& group,
                   const std::string& channel, bool wantLipSync);
    int PlayVoiceFromSlot(const std::string& slot, const std::string& category, uint32_t actor, float volume,
                          const std::string& group, const std::string& channel, bool blockLipSync);
    int PlaySFX(const std::string& sfxName, uint32_t actor, float volume, const std::string& group,
                const std::string& channel);
    std::string GetSlotForActor(uint32_t formId) const;

    // ----- consultas e controle por handle
    bool IsHandlePlaying(int handle) const;
    bool StopHandle(int handle);
    float GetHandleDuration(int handle) const;
    std::string GetHandlePath(int handle) const;
    std::string GetHandleCaption(int handle) const;
    void SetHandleVolume(int handle, float volume);

    // ----- grupos e canais
    void SetGroupVolume(const std::string& group, float volume);
    void DuckGroup(const std::string& group, float factor);
    void UnduckGroup(const std::string& group);
    void StopGroup(const std::string& group);
    void StopChannel(const std::string& channel);
    void StopAllAudio();

    bool FileExists(const std::string& path) const;
    bool IsGamePaused() const { return paused_.load(); }

    // ----- legendas
    void SetCaptionsEnabled(bool enable);
    bool AreCaptionsEnabled() const;

    // ----- lip sync
    bool IsLipSyncActive(uint32_t actorHandle) const { return lip_.IsActive(actorHandle); }

    // ----- extensões Living Player
    std::string LookupAudioStem(const std::string& mapPath, const std::string& aliasKey);
    std::string NearbyDiscoveryMarker(const std::string& mapPath, const std::string& scope, float x, float y, float z);

    // Capacidades verificadas na imagem do jogo (definidas pela camada de plugin).
    struct LipCapabilities {
        bool v1 = false;    // tabelas de fala (e, se válidas, de modificadores) copiadas e conferidas
        bool tom3 = false;
    };
    void SetLipConversion(LipConversionTables tables, LipCapabilities caps);

    // ----- Hello e olhar
    HelloTracker& Hello() { return hello_; }
    bool ReloadHelloCatalog();
    // Chamado pelo gancho de ShowSubtitle (qualquer thread); só enfileira.
    void OnSubtitleObserved(uint32_t speakerHandle, uint32_t infoFormId, bool directed);
    void SetHelloCaptureAvailable(bool available) { helloCapture_.store(available); }
    int TakeHelloResponse();
    uint32_t GetHelloSpeaker() const;
    int32_t GetHelloRequiredQuest() const;  // -1 sem registro válido
    bool TrackPlayerHead(int speechHandle, uint32_t targetHandle);
    bool TrackHelloSpeaker(int speechHandle);
    void SetAmbientHeadTracking(bool enabled);

    // ----- ciclo de vida
    enum class ResetReason { PreLoadGame, NewGame, VmRevert, MainMenu, Shutdown };
    // onGameThread: chamado na thread principal do jogo (mensagens do F4SE, revert,
    // menus); devolve pesos faciais, legenda e olhar na hora. Senão, no próximo tick.
    void ResetForLifecycle(ResetReason why, bool onGameThread = false);
    void OnMenuChange(const std::string& menu, bool opening);

    // Chamado pela tarefa de UI. Retorna true enquanto houver trabalho (vozes,
    // legenda, lip ou olhar ativos) para o agendador manter a frequência alta.
    bool Tick();

    // Diagnóstico / testes
    size_t ActiveVoiceCount() const;
    int CaptionOwner() const { return captions_.OwnedHandle(); }

private:
    struct GroupState {
        float volume = 1.0f;
        float duck = 1.0f;
    };
    struct Voice {
        int handle = 0;
        uint64_t seq = 0;
        std::string path;
        double duration = 0;
        std::string group;    // minúsculas
        std::string channel;  // minúsculas
        float volume = 1.0f;
        uint32_t actor = 0;
        float attenuation = 1.0f;
        uint64_t backendId = 0;
        uint32_t sampleRate = 1;
        uint64_t samplesPlayed = 0;
        bool pausedByGame = false;
        std::string caption;
        std::string speakerName;
        std::shared_ptr<const AudioClip> clip;
        std::shared_ptr<const LipTrack> lipTrack;
        LipSource lipSource = LipSource::V1;
        std::shared_ptr<const AmplitudeEnvelope> envelope;
        bool started = false;  // vozes com ator só começam no tick, já com a atenuação aplicada
    };
    struct History {
        std::string path;
        double duration = 0;
        std::string caption;
    };
    struct ClipCacheEntry {
        FileStamp stamp;
        std::shared_ptr<const AudioClip> clip;
        uint64_t lastUse = 0;
    };
    template <class T>
    struct FileCache {
        FileStamp stamp;
        T value;
    };

    int StartVoice(PlayRequest req);
    std::shared_ptr<const AudioClip> LoadClip(const std::string& rel, std::string& error);
    std::shared_ptr<const LipTrack> LoadLipFor(const std::string& rel, const AudioClip& clip);
    std::string ResolveCaptionFor(const std::string& rel);
    float EffectiveGainLocked(const Voice& v) const;
    void ApplyGainLocked(Voice& v);
    void ApplyGroupGainsLocked(const std::string& group);
    void FinishLocked(int handle, const char* reason);
    const Voice* FindLocked(int handle) const;
    std::string CaptionLanguageLocked() const;
    double Now() const;
    template <class T>
    bool LoadCachedToml(std::map<std::string, FileCache<T>>& cache, const std::string& rel,
                        Result<T> (*parse)(std::string_view), const T** out);

    EngineDeps deps_;
    mutable std::mutex m_;
    std::optional<Config> config_;
    std::map<int, Voice> voices_;
    std::deque<std::pair<int, History>> history_;
    std::map<std::string, GroupState> groups_;
    std::map<std::string, ClipCacheEntry> clipCache_;
    size_t clipCacheBytes_ = 0;
    uint64_t cacheClock_ = 0;
    int nextHandle_ = 1;
    uint64_t nextSeq_ = 1;
    std::mutex pickerM_;  // sorteio e listagem de pasta fora de m_ (não segura o tick)
    FolderPicker picker_;
    std::mt19937 rng_;
    std::string gameLanguage_ = "en";
    std::optional<bool> captionsOverride_;
    std::atomic<bool> paused_{false};

    mutable std::mutex mapsM_;  // caches de mapas TOML (I/O fora de m_)
    std::map<std::string, FileCache<std::map<std::string, std::string>>> stemMaps_;
    std::map<std::string, FileCache<DiscoveryMap>> discoveryMaps_;

    // Estado só da tarefa de UI
    CaptionArbiter captions_;
    LipDriver lip_;
    HelloTracker hello_;

    struct HeadTrackRequest {
        int speechHandle = 0;
        uint32_t target = 0;
    };
    std::optional<HeadTrackRequest> headPending_;  // sob m_
    bool headClearPending_ = false;                 // sob m_
    bool ambientHeadTracking_ = false;              // sob m_ (começa desligado)
    HeadTrackRequest headActive_;                   // só UI
    bool headIsActive_ = false;                     // só UI
    uint32_t headTargetSent_ = 0;                   // só UI

    struct SubtitleObservation {
        uint32_t speaker = 0;
        uint32_t info = 0;
        bool directed = false;
        double time = 0;
    };
    std::mutex obsM_;
    std::vector<SubtitleObservation> observations_;
    std::atomic<bool> helloCapture_{false};

    LipConversionTables lipTables_;  // escrito antes do jogo rodar; lido na UI
    LipCapabilities lipCaps_;        // sob m_
    std::mutex uiM_;                 // estado só-UI (legenda, face, olhar) entre tick e reset
    void ResetUiLocked();
    bool uiResetPending_ = false;                   // sob m_: reset solicitado fora da UI
    bool releaseUiPending_ = false;                 // sob m_: soltar HUD/face/olhar (pausa, StopAll)
};

}  // namespace ah
