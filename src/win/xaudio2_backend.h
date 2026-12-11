// Backend XAudio2 2.9 (xaudio2_9.dll do Windows 10+), carregado dinamicamente.
// Reproduz PCM e pacotes xWMA (WMA2/WMA3) usando a tabela dpds validada.
#pragma once

#include <atomic>
#include <map>
#include <mutex>
#include <string>

#include "core/interfaces.h"

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

namespace ah::win {

class XAudio2Backend final : public IAudioBackend {
public:
    XAudio2Backend();
    ~XAudio2Backend() override;

    // Chamar numa thread com COM (MTA) inicializado. Pode ser repetido após falha.
    bool Initialize();
    bool IsReady() const;
    bool NeedsReinit() const;
    std::string LastError() const;

    uint64_t CreateVoice(std::shared_ptr<const AudioClip> clip) override;
    bool Start(uint64_t id) override;
    bool Pause(uint64_t id) override;
    bool Resume(uint64_t id) override;
    void Destroy(uint64_t id) override;
    bool SetGain(uint64_t id, float gain) override;
    bool Query(uint64_t id, uint64_t& samplesPlayed, bool& finished) override;

    void MarkCriticalError();  // chamado pelo callback do motor XAudio2

private:
    struct Voice {
        IXAudio2SourceVoice* voice = nullptr;
        std::shared_ptr<const AudioClip> clip;  // mantém os bytes vivos enquanto a voz existir
    };
    void ShutdownLocked();

    mutable std::mutex m_;
    void* module_ = nullptr;  // HMODULE
    IXAudio2* xaudio_ = nullptr;
    IXAudio2MasteringVoice* master_ = nullptr;
    void* callback_ = nullptr;  // EngineCallback*
    std::map<uint64_t, Voice> voices_;
    uint64_t next_ = 1;
    std::atomic<bool> critical_{false};
    std::string lastError_;
};

}  // namespace ah::win
