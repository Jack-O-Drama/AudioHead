#include "win/xaudio2_backend.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmreg.h>
#include <xaudio2.h>

#include <cstdio>

namespace ah::win {

namespace {

using XAudio2CreateFn = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);

std::string Hr(const char* what, HRESULT hr) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%s (HRESULT 0x%08lX)", what, static_cast<unsigned long>(hr));
    return buf;
}

class EngineCallback final : public IXAudio2EngineCallback {
public:
    explicit EngineCallback(XAudio2Backend* owner) : owner_(owner) {}
    void STDMETHODCALLTYPE OnProcessingPassStart() override {}
    void STDMETHODCALLTYPE OnProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnCriticalError(HRESULT) override { owner_->MarkCriticalError(); }

private:
    XAudio2Backend* owner_;
};

}  // namespace

XAudio2Backend::XAudio2Backend() = default;

XAudio2Backend::~XAudio2Backend() {
    std::lock_guard<std::mutex> lock(m_);
    ShutdownLocked();
    if (module_) {
        FreeLibrary(static_cast<HMODULE>(module_));
        module_ = nullptr;
    }
}

void XAudio2Backend::ShutdownLocked() {
    for (auto& kv : voices_) {
        if (kv.second.voice) kv.second.voice->DestroyVoice();
    }
    voices_.clear();
    if (master_) {
        master_->DestroyVoice();
        master_ = nullptr;
    }
    if (xaudio_) {
        if (callback_) xaudio_->UnregisterForCallbacks(static_cast<EngineCallback*>(callback_));
        xaudio_->StopEngine();
        xaudio_->Release();
        xaudio_ = nullptr;
    }
    delete static_cast<EngineCallback*>(callback_);
    callback_ = nullptr;
}

bool XAudio2Backend::Initialize() {
    std::lock_guard<std::mutex> lock(m_);
    ShutdownLocked();
    critical_ = false;
    if (!module_) {
        // Só da pasta do sistema: evita carregar uma DLL plantada na pasta do jogo.
        module_ = LoadLibraryExW(L"XAudio2_9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module_) {
            lastError_ = "XAudio2_9.dll não encontrada (requer Windows 10 ou superior)";
            return false;
        }
    }
    auto create = reinterpret_cast<XAudio2CreateFn>(GetProcAddress(static_cast<HMODULE>(module_), "XAudio2Create"));
    if (!create) {
        lastError_ = "XAudio2Create ausente em XAudio2_9.dll";
        return false;
    }
    HRESULT hr = create(&xaudio_, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr)) {
        lastError_ = Hr("XAudio2Create falhou", hr);
        xaudio_ = nullptr;
        return false;
    }
    callback_ = new EngineCallback(this);
    xaudio_->RegisterForCallbacks(static_cast<EngineCallback*>(callback_));
    hr = xaudio_->CreateMasteringVoice(&master_);
    if (FAILED(hr)) {
        lastError_ = Hr("CreateMasteringVoice falhou", hr);
        ShutdownLocked();
        return false;
    }
    lastError_.clear();
    return true;
}

bool XAudio2Backend::IsReady() const {
    std::lock_guard<std::mutex> lock(m_);
    return xaudio_ && master_ && !critical_;
}

bool XAudio2Backend::NeedsReinit() const {
    std::lock_guard<std::mutex> lock(m_);
    return critical_;
}

std::string XAudio2Backend::LastError() const {
    std::lock_guard<std::mutex> lock(m_);
    return lastError_;
}

void XAudio2Backend::MarkCriticalError() {
    // Chamado na thread do XAudio2: não toma o mutex (evita inversão com DestroyVoice).
    critical_ = true;
}

uint64_t XAudio2Backend::CreateVoice(std::shared_ptr<const AudioClip> clip) {
    if (!clip || clip->data.empty()) return 0;
    std::lock_guard<std::mutex> lock(m_);
    if (!xaudio_ || !master_ || critical_) {
        lastError_ = "motor XAudio2 indisponível";
        return 0;
    }
    WAVEFORMATEX wfx = {};
    wfx.nChannels = clip->channels;
    wfx.nSamplesPerSec = clip->sampleRate;
    wfx.nAvgBytesPerSec = clip->avgBytesPerSec;
    wfx.nBlockAlign = clip->blockAlign;
    wfx.wBitsPerSample = clip->bitsPerSample;
    wfx.cbSize = 0;
    if (clip->codec == Codec::Pcm) {
        wfx.wFormatTag = WAVE_FORMAT_PCM;
    } else {
        wfx.wFormatTag = clip->formatTag;  // WAVE_FORMAT_WMAUDIO2 / WAVE_FORMAT_WMAUDIO3
        wfx.wBitsPerSample = 16;
    }
    IXAudio2SourceVoice* voice = nullptr;
    HRESULT hr = xaudio_->CreateSourceVoice(&voice, &wfx, 0, XAUDIO2_DEFAULT_FREQ_RATIO, nullptr, nullptr, nullptr);
    if (FAILED(hr) || !voice) {
        lastError_ = Hr("CreateSourceVoice falhou", hr);
        return 0;
    }
    XAUDIO2_BUFFER buf = {};
    buf.Flags = XAUDIO2_END_OF_STREAM;
    buf.AudioBytes = static_cast<UINT32>(clip->data.size());
    buf.pAudioData = clip->data.data();
    if (clip->codec == Codec::Xwma) {
        XAUDIO2_BUFFER_WMA wma = {};
        wma.pDecodedPacketCumulativeBytes = clip->dpds.data();
        wma.PacketCount = static_cast<UINT32>(clip->dpds.size());
        hr = voice->SubmitSourceBuffer(&buf, &wma);
    } else {
        hr = voice->SubmitSourceBuffer(&buf, nullptr);
    }
    if (FAILED(hr)) {
        lastError_ = Hr("SubmitSourceBuffer falhou", hr);
        voice->DestroyVoice();
        return 0;
    }
    const uint64_t id = next_++;
    voices_[id] = Voice{voice, std::move(clip)};
    return id;
}

bool XAudio2Backend::Start(uint64_t id) {
    std::lock_guard<std::mutex> lock(m_);
    auto it = voices_.find(id);
    return it != voices_.end() && SUCCEEDED(it->second.voice->Start(0));
}

bool XAudio2Backend::Pause(uint64_t id) {
    std::lock_guard<std::mutex> lock(m_);
    auto it = voices_.find(id);
    return it != voices_.end() && SUCCEEDED(it->second.voice->Stop(0));
}

bool XAudio2Backend::Resume(uint64_t id) {
    std::lock_guard<std::mutex> lock(m_);
    auto it = voices_.find(id);
    return it != voices_.end() && SUCCEEDED(it->second.voice->Start(0));
}

void XAudio2Backend::Destroy(uint64_t id) {
    std::lock_guard<std::mutex> lock(m_);
    auto it = voices_.find(id);
    if (it == voices_.end()) return;
    it->second.voice->DestroyVoice();  // bloqueia até o XAudio2 soltar o buffer
    voices_.erase(it);
}

bool XAudio2Backend::SetGain(uint64_t id, float gain) {
    std::lock_guard<std::mutex> lock(m_);
    auto it = voices_.find(id);
    return it != voices_.end() && SUCCEEDED(it->second.voice->SetVolume(gain));
}

bool XAudio2Backend::Query(uint64_t id, uint64_t& samplesPlayed, bool& finished) {
    std::lock_guard<std::mutex> lock(m_);
    auto it = voices_.find(id);
    if (it == voices_.end()) {
        finished = true;
        return false;
    }
    if (critical_) {
        finished = true;  // dispositivo perdido: a voz não vai avançar
        return true;
    }
    XAUDIO2_VOICE_STATE st = {};
    it->second.voice->GetState(&st, 0);
    samplesPlayed = st.SamplesPlayed;
    finished = st.BuffersQueued == 0;
    return true;
}

}  // namespace ah::win
