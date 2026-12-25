#include "core/engine.h"

#include <algorithm>
#include <climits>
#include <cmath>

namespace ah {

namespace {

constexpr size_t kMaxHistory = 256;
constexpr size_t kClipCacheBudget = 64u * 1024u * 1024u;
constexpr size_t kMaxSidecarBytes = 64u * 1024u;
constexpr size_t kMaxLipBytes = 8u * 1024u * 1024u;
constexpr size_t kMaxMapBytes = 4u * 1024u * 1024u;
constexpr size_t kMaxConfigBytes = 1u * 1024u * 1024u;

float ClampVolume(float v, float hi) {
    if (!std::isfinite(v)) return -1.0f;
    return v < 0.0f ? 0.0f : (v > hi ? hi : v);
}

bool NormalizeTag(const std::string& in, std::string& out) {
    // Grupos e canais: texto curto e imprimível, comparado sem maiúsculas ASCII.
    if (in.size() > 64 || !IsValidUtf8(in)) return false;
    for (unsigned char c : in) {
        if (c < 0x20 || c == 0x7F) return false;
    }
    out = ToLowerAscii(TrimAscii(in));
    return true;
}

float Distance(const ActorSample& a, const ActorSample& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// A voz continua acessível? (mesma célula interior, ou mesmo espaço exterior)
const char* AccessibilityProblem(const ActorSample& actor, const ActorSample& player) {
    if (!actor.exists) return "referência inválida";
    if (!actor.has3D) return "3D descarregado";
    if (!player.exists) return nullptr;  // sem jogador (menu/carregamento): não decide
    if (actor.interior || player.interior) {
        if (actor.cellId != player.cellId) return "célula interior inacessível";
    } else if (actor.worldspaceKey != player.worldspaceKey) {
        return "outro espaço exterior";
    }
    return nullptr;
}

}  // namespace

float DistanceAttenuation(float d) {
    if (!(d >= 0.0f)) return 0.0f;
    if (d <= 128.0f) return 1.0f;
    if (d >= 2048.0f) return 0.0f;
    return 1.0f - (d - 128.0f) / (2048.0f - 128.0f);
}

Engine::Engine(EngineDeps deps) : deps_(std::move(deps)) {
    if (deps_.rngSeed) {
        rng_.seed(deps_.rngSeed);
    } else {
        std::random_device rd;
        rng_.seed(rd());
    }
}

Engine::~Engine() {
    std::lock_guard<std::mutex> lock(m_);
    for (auto& kv : voices_) {
        if (kv.second.backendId) deps_.audio->Destroy(kv.second.backendId);
    }
    voices_.clear();
}

double Engine::Now() const {
    if (deps_.clock) return deps_.clock();
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ================================================================== configuração
bool Engine::ReloadConfig() {
    std::vector<uint8_t> bytes;
    if (!deps_.fs->ReadFile(deps_.configPath, kMaxConfigBytes, bytes)) {
        AH_WARN("config: não foi possível ler Data\\%s; configuração anterior mantida", deps_.configPath.c_str());
        return false;
    }
    auto parsed = ParseConfig(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    if (!parsed.ok) {
        AH_ERROR("config: rejeitada, configuração anterior mantida: %s", parsed.error.c_str());
        return false;
    }
    for (const auto& w : parsed.value.warnings) AH_WARN("config: %s", w.c_str());
    {
        std::lock_guard<std::mutex> lock(m_);
        config_ = std::move(parsed.value);
        SetLogLevel(config_->logLevel);
        for (auto& kv : voices_) ApplyGainLocked(kv.second);
        clipCache_.clear();  // limites podem ter mudado
        clipCacheBytes_ = 0;
        AH_INFO("config: %zu grupos, %zu slots, %zu atores%s, legendas %s/%s/%s, lip %s, amplitude %s",
                config_->groups.size(), config_->slots.size(), config_->actors.size(),
                config_->defaultSlot ? " + default" : "", config_->captions.enable ? "on" : "off",
                config_->captions.language.c_str(), config_->captions.hud.c_str(),
                config_->lipsync.enable ? "on" : "off", config_->lipsync.amplitudeFallback ? "on" : "off");
        if (deps_.head) deps_.head->SetParams(config_->headTracking);
    }
    ReloadHelloCatalog();
    return true;
}

bool Engine::HasConfig() const {
    std::lock_guard<std::mutex> lock(m_);
    return config_.has_value();
}

void Engine::SetGameLanguage(const std::string& sLanguage) {
    std::lock_guard<std::mutex> lock(m_);
    gameLanguage_ = MapGameLanguage(sLanguage);
    AH_INFO("idioma do jogo: '%s' -> '%s'", sLanguage.c_str(), gameLanguage_.c_str());
}

std::string Engine::CaptionLanguageLocked() const {
    if (config_ && config_->captions.language != "auto") return config_->captions.language;
    return gameLanguage_;
}

// ================================================================== carregamento
std::shared_ptr<const AudioClip> Engine::LoadClip(const std::string& rel, std::string& error) {
    auto stamp = deps_.fs->Stamp(rel);
    if (!stamp) {
        error = "arquivo não encontrado";
        return nullptr;
    }
    AudioLimits limits;
    {
        std::lock_guard<std::mutex> lock(m_);
        if (config_) limits = config_->limits;
        const std::string key = ToLowerAscii(rel);
        auto it = clipCache_.find(key);
        if (it != clipCache_.end() && it->second.stamp == *stamp) {
            it->second.lastUse = ++cacheClock_;
            return it->second.clip;
        }
    }
    const bool fuz = EndsWithIgnoreCaseAscii(rel, ".fuz");
    const size_t maxBytes = fuz ? limits.maxFuzBytes : limits.maxWavBytes;
    if (stamp->size > maxBytes) {
        error = "arquivo acima do limite configurado";
        return nullptr;
    }
    std::vector<uint8_t> bytes;
    if (!deps_.fs->ReadFile(rel, maxBytes, bytes)) {
        error = "falha de leitura";
        return nullptr;
    }
    auto parsed = ParseAudioFile(rel, bytes.data(), bytes.size(), limits);
    if (!parsed.ok) {
        error = parsed.error;
        return nullptr;
    }
    auto clip = std::make_shared<const AudioClip>(std::move(parsed.value));
    std::lock_guard<std::mutex> lock(m_);
    const std::string key = ToLowerAscii(rel);
    auto old = clipCache_.find(key);
    if (old != clipCache_.end()) {
        clipCacheBytes_ -= old->second.clip->data.size();
        clipCache_.erase(old);
    }
    const size_t sz = clip->data.size();
    if (sz <= kClipCacheBudget / 4) {
        while (clipCacheBytes_ + sz > kClipCacheBudget && !clipCache_.empty()) {
            auto lru = std::min_element(clipCache_.begin(), clipCache_.end(),
                                        [](auto& a, auto& b) { return a.second.lastUse < b.second.lastUse; });
            clipCacheBytes_ -= lru->second.clip->data.size();
            clipCache_.erase(lru);
        }
        clipCache_[key] = {*stamp, clip, ++cacheClock_};
        clipCacheBytes_ += sz;
    }
    return clip;
}

std::shared_ptr<const LipTrack> Engine::LoadLipFor(const std::string& rel, const AudioClip& clip) {
    std::vector<uint8_t> own;
    const std::vector<uint8_t>* src = nullptr;
    std::string where;
    if (clip.fromFuz) {
        if (clip.embeddedLip.empty()) return nullptr;
        src = &clip.embeddedLip;
        where = "LIP embutido";
    } else {
        const std::string lipRel = JoinRel(ParentOf(rel), std::string(StemOf(FileNameOf(rel))) + ".lip");
        if (!deps_.fs->IsFile(lipRel)) return nullptr;
        if (!deps_.fs->ReadFile(lipRel, kMaxLipBytes, own)) {
            AH_WARN("lip: falha ao ler %s", lipRel.c_str());
            return nullptr;
        }
        src = &own;
        where = lipRel;
    }
    auto parsed = ParseLip(src->data(), src->size());
    if (!parsed.ok) {
        AH_WARN("lip: %s de %s rejeitado: %s", where.c_str(), rel.c_str(), parsed.error.c_str());
        return nullptr;
    }
    return std::make_shared<const LipTrack>(std::move(parsed.value));
}

std::string Engine::ResolveCaptionFor(const std::string& rel) {
    const std::string sidecar = JoinRel(ParentOf(rel), std::string(StemOf(FileNameOf(rel))) + ".toml");
    if (!deps_.fs->IsFile(sidecar)) return {};
    std::vector<uint8_t> bytes;
    if (!deps_.fs->ReadFile(sidecar, kMaxSidecarBytes, bytes)) {
        AH_WARN("legenda: %s ilegível ou grande demais", sidecar.c_str());
        return {};
    }
    auto parsed = ParseCaptionSidecar(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    if (!parsed.ok) {
        AH_WARN("legenda: %s inválido: %s", sidecar.c_str(), parsed.error.c_str());
        return {};
    }
    std::string lang;
    {
        std::lock_guard<std::mutex> lock(m_);
        lang = CaptionLanguageLocked();
    }
    auto text = ResolveCaption(parsed.value, lang);
    if (!text) {
        AH_DEBUG("legenda: %s sem texto para '%s' nem 'en'", sidecar.c_str(), lang.c_str());
        return {};
    }
    return *text;
}

// ================================================================== reprodução
int Engine::PlayFile(const std::string& path, uint32_t actor, float volume, const std::string& group,
                     const std::string& channel, bool wantLipSync) {
    auto rel = NormalizeDataRelative(path);
    if (!rel) {
        AH_WARN("PlayFile: caminho rejeitado: '%s'", path.c_str());
        return 0;
    }
    if (!EndsWithIgnoreCaseAscii(*rel, ".wav") && !EndsWithIgnoreCaseAscii(*rel, ".fuz")) {
        AH_WARN("PlayFile: extensão não suportada: '%s'", rel->c_str());
        return 0;
    }
    PlayRequest req;
    req.path = *rel;
    req.actor = actor;
    req.volume = volume;
    req.wantLipSync = wantLipSync;
    if (!NormalizeTag(group, req.group) || !NormalizeTag(channel, req.channel)) {
        AH_WARN("PlayFile: grupo ou canal inválido");
        return 0;
    }
    return StartVoice(std::move(req));
}

int Engine::PlayFolder(const std::string& folder, uint32_t actor, float volume, const std::string& group,
                       const std::string& channel, bool wantLipSync) {
    auto rel = NormalizeDataRelative(folder);
    if (!rel) {
        AH_WARN("PlayFolder: pasta rejeitada: '%s'", folder.c_str());
        return 0;
    }
    std::optional<std::string> pick;
    {
        std::lock_guard<std::mutex> lock(pickerM_);
        pick = picker_.Pick(*deps_.fs, *rel, rng_);
    }
    if (!pick) {
        AH_WARN("PlayFolder: nenhum WAV/FUZ em Data\\%s", rel->c_str());
        return 0;
    }
    return PlayFile(*pick, actor, volume, group, channel, wantLipSync);
}

int Engine::PlayVoiceFromSlot(const std::string& slot, const std::string& category, uint32_t actor, float volume,
                              const std::string& group, const std::string& channel, bool blockLipSync) {
    std::string folder;
    {
        std::lock_guard<std::mutex> lock(m_);
        if (!config_) {
            AH_WARN("PlayVoiceFromSlot: sem configuração carregada");
            return 0;
        }
        auto it = config_->slots.find(ToLowerAscii(slot));
        if (it == config_->slots.end()) {
            AH_WARN("PlayVoiceFromSlot: slot desconhecido '%s'", slot.c_str());
            return 0;
        }
        folder = it->second;
    }
    if (!IsSafeComponent(category)) {
        AH_WARN("PlayVoiceFromSlot: categoria precisa ser uma subpasta direta: '%s'", category.c_str());
        return 0;
    }
    return PlayFolder(JoinRel(folder, category), actor, volume, group, channel, !blockLipSync);
}

int Engine::PlaySFX(const std::string& sfxName, uint32_t actor, float volume, const std::string& group,
                    const std::string& channel) {
    return PlayVoiceFromSlot("SFX0", sfxName, actor, volume, group, channel, /*blockLipSync=*/true);
}

std::string Engine::GetSlotForActor(uint32_t formId) const {
    std::lock_guard<std::mutex> lock(m_);
    if (!config_) return {};
    auto it = config_->actors.find(formId);
    if (it != config_->actors.end()) return it->second;
    return config_->defaultSlot.value_or(std::string());
}

int Engine::StartVoice(PlayRequest req) {
    const float vol = ClampVolume(req.volume, 4.0f);
    if (vol < 0.0f) {
        AH_WARN("Play: volume inválido");
        return 0;
    }
    std::string error;
    auto clip = LoadClip(req.path, error);
    if (!clip) {
        AH_WARN("Play: Data\\%s rejeitado: %s", req.path.c_str(), error.c_str());
        return 0;
    }

    bool lipEnabled = true, amplitudeFallback = true;
    LipCapabilities caps;
    {
        std::lock_guard<std::mutex> lock(m_);
        if (config_) {
            lipEnabled = config_->lipsync.enable;
            amplitudeFallback = config_->lipsync.amplitudeFallback;
        }
        caps = lipCaps_;
    }
    const bool faceOk = deps_.face && deps_.face->Available();
    std::shared_ptr<const LipTrack> lip;
    std::shared_ptr<const AmplitudeEnvelope> env;
    LipSource lipSource = LipSource::V1;
    if (req.wantLipSync && req.actor && lipEnabled) {
        lip = LoadLipFor(req.path, *clip);
        if (lip) {
            const bool tom3 = lip->kind == LipKind::Tom3;
            if (tom3 ? !caps.tom3 : !caps.v1) {
                AH_INFO("lip: %s tem %s, mas a conversão correspondente está desativada neste runtime",
                        req.path.c_str(), tom3 ? "TOM3" : "LIP v1");
                lip.reset();
            } else if (!LipHasUsableCurves(*lip)) {
                AH_INFO("lip: %s sem curvas utilizáveis", req.path.c_str());
                lip.reset();
            } else {
                lipSource = tom3 ? LipSource::Tom3 : LipSource::V1;
            }
        }
        if (!lip && clip->codec == Codec::Pcm && amplitudeFallback && faceOk) {
            env = std::make_shared<const AmplitudeEnvelope>(BuildAmplitudeEnvelope(
                clip->data.data(), clip->data.size(), clip->channels, clip->bitsPerSample, clip->sampleRate));
            lipSource = LipSource::Amplitude;
            AH_INFO("lip: %s anima JawOpen por amplitude (APROXIMAÇÃO, sem curva LIP utilizável)", req.path.c_str());
        } else if (!lip && clip->codec == Codec::Xwma) {
            AH_INFO("lip: %s é xWMA sem curva utilizável; só áudio", req.path.c_str());
        }
        if (!faceOk) AH_DEBUG("lip: FaceGen indisponível (%s); só áudio",
                              deps_.face ? deps_.face->UnavailableReason().c_str() : "sem interface");
    }
    std::string caption = ResolveCaptionFor(req.path);  // resolvida no início da reprodução

    std::lock_guard<std::mutex> lock(m_);
    const uint64_t backendId = deps_.audio->CreateVoice(clip);
    if (!backendId) {
        AH_WARN("Play: backend recusou Data\\%s", req.path.c_str());
        return 0;
    }
    // Canal não vazio substitui a voz anterior do mesmo canal (só depois do sucesso acima).
    if (!req.channel.empty()) {
        std::vector<int> old;
        for (auto& kv : voices_) {
            if (kv.second.channel == req.channel) old.push_back(kv.first);
        }
        for (int h : old) FinishLocked(h, "substituída no canal");
    }
    int handle = nextHandle_;
    while (voices_.count(handle)) handle = (handle == INT_MAX) ? 1 : handle + 1;
    nextHandle_ = (handle == INT_MAX) ? 1 : handle + 1;

    Voice v;
    v.handle = handle;
    v.seq = nextSeq_++;
    v.path = req.path;
    v.duration = clip->durationSec;
    v.group = req.group;
    v.channel = req.channel;
    v.volume = vol;
    v.actor = req.actor;
    v.backendId = backendId;
    v.sampleRate = clip->sampleRate;
    v.caption = std::move(caption);
    v.clip = clip;
    v.lipTrack = std::move(lip);
    v.lipSource = lipSource;
    v.envelope = std::move(env);
    auto& slot = voices_[handle] = std::move(v);
    ApplyGainLocked(slot);
    if (!slot.actor) {
        // 2D: começa já. Com ator: o tick aplica a atenuação e então inicia.
        if (!deps_.audio->Start(backendId)) {
            AH_WARN("Play: falha ao iniciar a voz");
            deps_.audio->Destroy(backendId);
            voices_.erase(handle);
            return 0;
        }
        slot.started = true;
        if (paused_.load()) {
            deps_.audio->Pause(backendId);
            slot.pausedByGame = true;
        }
    }
    AH_DEBUG("Play: handle %d Data\\%s (%.2fs, grupo '%s', canal '%s', ator %08X, lip %s, legenda %s)", handle,
             slot.path.c_str(), slot.duration, slot.group.c_str(), slot.channel.c_str(), slot.actor,
             slot.lipTrack ? "LIP" : (slot.envelope ? "amplitude" : "não"), slot.caption.empty() ? "não" : "sim");
    return handle;
}

// ================================================================== controle
const Engine::Voice* Engine::FindLocked(int handle) const {
    auto it = voices_.find(handle);
    return it == voices_.end() ? nullptr : &it->second;
}

void Engine::FinishLocked(int handle, const char* reason) {
    auto it = voices_.find(handle);
    if (it == voices_.end()) return;
    Voice& v = it->second;
    if (v.backendId) deps_.audio->Destroy(v.backendId);
    AH_DEBUG("voz %d encerrada: %s", handle, reason);
    history_.push_back({handle, History{v.path, v.duration, v.caption}});
    while (history_.size() > kMaxHistory) history_.pop_front();
    voices_.erase(it);
}

float Engine::EffectiveGainLocked(const Voice& v) const {
    float gain = v.volume * v.attenuation;
    if (!v.group.empty()) {
        if (config_) {
            auto it = config_->groups.find(v.group);
            if (it != config_->groups.end()) gain *= it->second;
        }
        auto g = groups_.find(v.group);
        if (g != groups_.end()) gain *= g->second.volume * g->second.duck;
    }
    return gain;
}

void Engine::ApplyGainLocked(Voice& v) {
    if (v.backendId) deps_.audio->SetGain(v.backendId, EffectiveGainLocked(v));
}

void Engine::ApplyGroupGainsLocked(const std::string& group) {
    for (auto& kv : voices_) {
        if (kv.second.group == group) ApplyGainLocked(kv.second);
    }
}

bool Engine::IsHandlePlaying(int handle) const {
    std::lock_guard<std::mutex> lock(m_);
    return FindLocked(handle) != nullptr;
}

bool Engine::StopHandle(int handle) {
    std::lock_guard<std::mutex> lock(m_);
    if (!FindLocked(handle)) return false;
    FinishLocked(handle, "StopHandle");
    return true;
}

float Engine::GetHandleDuration(int handle) const {
    std::lock_guard<std::mutex> lock(m_);
    if (auto* v = FindLocked(handle)) return static_cast<float>(v->duration);
    for (auto it = history_.rbegin(); it != history_.rend(); ++it) {
        if (it->first == handle) return static_cast<float>(it->second.duration);
    }
    return 0.0f;
}

std::string Engine::GetHandlePath(int handle) const {
    std::lock_guard<std::mutex> lock(m_);
    if (auto* v = FindLocked(handle)) return v->path;
    for (auto it = history_.rbegin(); it != history_.rend(); ++it) {
        if (it->first == handle) return it->second.path;
    }
    return {};
}

std::string Engine::GetHandleCaption(int handle) const {
    std::lock_guard<std::mutex> lock(m_);
    if (auto* v = FindLocked(handle)) return v->caption;
    for (auto it = history_.rbegin(); it != history_.rend(); ++it) {
        if (it->first == handle) return it->second.caption;
    }
    return {};
}

void Engine::SetHandleVolume(int handle, float volume) {
    const float v = ClampVolume(volume, 4.0f);
    if (v < 0.0f) return;
    std::lock_guard<std::mutex> lock(m_);
    auto it = voices_.find(handle);
    if (it == voices_.end()) return;
    it->second.volume = v;
    ApplyGainLocked(it->second);
}

void Engine::SetGroupVolume(const std::string& group, float volume) {
    std::string g;
    const float v = ClampVolume(volume, 4.0f);
    if (!NormalizeTag(group, g) || g.empty() || v < 0.0f) return;
    std::lock_guard<std::mutex> lock(m_);
    groups_[g].volume = v;
    ApplyGroupGainsLocked(g);
}

void Engine::DuckGroup(const std::string& group, float factor) {
    std::string g;
    const float f = ClampVolume(factor, 1.0f);
    if (!NormalizeTag(group, g) || g.empty() || f < 0.0f) return;
    std::lock_guard<std::mutex> lock(m_);
    groups_[g].duck = f;
    ApplyGroupGainsLocked(g);
}

void Engine::UnduckGroup(const std::string& group) {
    std::string g;
    if (!NormalizeTag(group, g) || g.empty()) return;
    std::lock_guard<std::mutex> lock(m_);
    groups_[g].duck = 1.0f;
    ApplyGroupGainsLocked(g);
}

void Engine::StopGroup(const std::string& group) {
    std::string g;
    if (!NormalizeTag(group, g) || g.empty()) return;
    std::lock_guard<std::mutex> lock(m_);
    std::vector<int> hs;
    for (auto& kv : voices_) {
        if (kv.second.group == g) hs.push_back(kv.first);
    }
    for (int h : hs) FinishLocked(h, "StopGroup");
}

void Engine::StopChannel(const std::string& channel) {
    std::string c;
    if (!NormalizeTag(channel, c) || c.empty()) return;
    std::lock_guard<std::mutex> lock(m_);
    std::vector<int> hs;
    for (auto& kv : voices_) {
        if (kv.second.channel == c) hs.push_back(kv.first);
    }
    for (int h : hs) FinishLocked(h, "StopChannel");
}

void Engine::StopAllAudio() {
    std::lock_guard<std::mutex> lock(m_);
    std::vector<int> hs;
    for (auto& kv : voices_) hs.push_back(kv.first);
    for (int h : hs) FinishLocked(h, "StopAllAudio");
    releaseUiPending_ = true;
}

size_t Engine::ActiveVoiceCount() const {
    std::lock_guard<std::mutex> lock(m_);
    return voices_.size();
}

bool Engine::FileExists(const std::string& path) const {
    auto rel = NormalizeDataRelative(path);
    return rel && deps_.fs->IsFile(*rel);
}

// ================================================================== legendas
void Engine::SetCaptionsEnabled(bool enable) {
    std::lock_guard<std::mutex> lock(m_);
    captionsOverride_ = enable;
}

bool Engine::AreCaptionsEnabled() const {
    std::lock_guard<std::mutex> lock(m_);
    if (captionsOverride_) return *captionsOverride_;
    return config_ ? config_->captions.enable : true;
}

// ================================================================== mapas TOML
template <class T>
bool Engine::LoadCachedToml(std::map<std::string, FileCache<T>>& cache, const std::string& rel,
                            Result<T> (*parse)(std::string_view), const T** out) {
    auto stamp = deps_.fs->Stamp(rel);
    if (!stamp) return false;
    const std::string key = ToLowerAscii(rel);
    auto it = cache.find(key);
    if (it != cache.end() && it->second.stamp == *stamp) {
        *out = &it->second.value;
        return true;
    }
    std::vector<uint8_t> bytes;
    if (!deps_.fs->ReadFile(rel, kMaxMapBytes, bytes)) return false;
    auto parsed = parse(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    if (!parsed.ok) {
        AH_WARN("mapa Data\\%s inválido: %s", rel.c_str(), parsed.error.c_str());
        cache.erase(key);
        return false;
    }
    auto& entry = cache[key];
    entry.stamp = *stamp;
    entry.value = std::move(parsed.value);
    *out = &entry.value;
    return true;
}

std::string Engine::LookupAudioStem(const std::string& mapPath, const std::string& aliasKey) {
    auto rel = NormalizeDataRelative(mapPath);
    if (!rel || !EndsWithIgnoreCaseAscii(*rel, ".toml") || aliasKey.empty()) return {};
    std::lock_guard<std::mutex> lock(mapsM_);
    const std::map<std::string, std::string>* map = nullptr;
    if (!LoadCachedToml(stemMaps_, *rel, &ParseStemMap, &map)) return {};
    auto it = map->find(aliasKey);  // chave textual exata
    if (it == map->end()) return {};
    if (!IsValidAudioStem(it->second)) {
        AH_WARN("LookupAudioStem: valor rejeitado para '%s' em %s", aliasKey.c_str(), rel->c_str());
        return {};
    }
    return it->second;
}

std::string Engine::NearbyDiscoveryMarker(const std::string& mapPath, const std::string& scope, float x, float y,
                                          float z) {
    auto rel = NormalizeDataRelative(mapPath);
    if (!rel || !EndsWithIgnoreCaseAscii(*rel, ".toml") || !IsValidScopeKey(scope)) return {};
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return {};
    std::lock_guard<std::mutex> lock(mapsM_);
    const DiscoveryMap* map = nullptr;
    if (!LoadCachedToml(discoveryMaps_, *rel, &ParseDiscoveryMap, &map)) return {};
    auto it = map->find(scope);
    if (it == map->end()) return {};
    return PickDiscoveryMarker(it->second, x, y, z);
}

// ================================================================== Hello e olhar
bool Engine::ReloadHelloCatalog() {
    std::string path;
    {
        std::lock_guard<std::mutex> lock(m_);
        if (!config_) return false;
        path = config_->helloCatalog;
    }
    if (!deps_.fs->IsFile(path)) {
        hello_.SetCatalog({});
        AH_INFO("hello: catálogo Data\\%s ausente; TakeHelloResponse devolve 0", path.c_str());
        return false;
    }
    std::vector<uint8_t> bytes;
    if (!deps_.fs->ReadFile(path, kMaxMapBytes, bytes)) return false;
    auto parsed = ParseHelloCatalog(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    if (!parsed.ok) {
        AH_WARN("hello: catálogo inválido: %s", parsed.error.c_str());
        return false;
    }
    std::map<uint32_t, HelloTracker::Known> resolved;
    size_t skipped = 0;
    for (auto& kv : parsed.value) {
        const uint32_t info = deps_.resolveFormKey ? deps_.resolveFormKey(kv.first) : 0;
        const uint32_t quest =
            kv.second.requiredQuest.empty() || !deps_.resolveFormKey ? 0 : deps_.resolveFormKey(kv.second.requiredQuest);
        if (!info || (!kv.second.requiredQuest.empty() && !quest)) {
            ++skipped;
            continue;
        }
        resolved[info] = {kv.second.reaction, quest};
    }
    AH_INFO("hello: catálogo com %zu INFOs (%zu sem plugin carregado)", resolved.size(), skipped);
    hello_.SetCatalog(std::move(resolved));
    return true;
}

void Engine::SetLipConversion(LipConversionTables tables, LipCapabilities caps) {
    std::lock_guard<std::mutex> ui(uiM_);
    std::lock_guard<std::mutex> lock(m_);
    lipTables_ = std::move(tables);
    lipCaps_ = caps;
    AH_INFO("lip: LIP v1 %s (modificadores %s), TOM3 %s", caps.v1 ? "ativo" : "desativado",
            lipTables_.modifiersValid ? "ativos" : "desativados", caps.tom3 ? "ativo" : "desativado");
}

void Engine::OnSubtitleObserved(uint32_t speakerHandle, uint32_t infoFormId, bool directed) {
    if (!speakerHandle) return;
    std::lock_guard<std::mutex> lock(obsM_);
    if (observations_.size() >= 64) observations_.erase(observations_.begin());
    observations_.push_back({speakerHandle, infoFormId, directed, Now()});
}

int Engine::TakeHelloResponse() { return hello_.Take(Now()); }
uint32_t Engine::GetHelloSpeaker() const { return hello_.HasDelivered() ? hello_.Delivered().speaker : 0; }
int32_t Engine::GetHelloRequiredQuest() const {
    if (!hello_.HasDelivered()) return -1;
    return static_cast<int32_t>(hello_.Delivered().requiredQuest);
}

bool Engine::TrackPlayerHead(int speechHandle, uint32_t targetHandle) {
    std::lock_guard<std::mutex> lock(m_);
    if (speechHandle == 0) {  // handle 0 libera
        headPending_.reset();
        headClearPending_ = true;
        return true;
    }
    if (!deps_.head || !deps_.head->Available()) return false;  // headtracking desativado neste runtime
    if (!FindLocked(speechHandle) || !targetHandle) return false;
    headPending_ = HeadTrackRequest{speechHandle, targetHandle};
    return true;  // aceito; alcance, câmera e estado são validados no tick
}

bool Engine::TrackHelloSpeaker(int speechHandle) {
    const uint32_t speaker = GetHelloSpeaker();  // falante da reação consumida
    if (!speaker) return false;
    return TrackPlayerHead(speechHandle, speaker);
}

void Engine::SetAmbientHeadTracking(bool enabled) {
    std::lock_guard<std::mutex> lock(m_);
    ambientHeadTracking_ = enabled;
}

// ================================================================== ciclo de vida
void Engine::ResetUiLocked() {
    captions_.Reset();
    if (deps_.face) lip_.ReleaseAll(*deps_.face);
    if (deps_.head) deps_.head->Reset();
    headIsActive_ = false;
    headTargetSent_ = 0;
}

void Engine::ResetForLifecycle(ResetReason why, bool onGameThread) {
    static const char* kNames[] = {"PreLoadGame", "NewGame", "VM revert", "menu principal", "desligamento"};
    size_t n = 0;
    {
        std::lock_guard<std::mutex> lock(m_);
        std::vector<int> hs;
        for (auto& kv : voices_) hs.push_back(kv.first);
        n = hs.size();
        for (int h : hs) FinishLocked(h, kNames[static_cast<int>(why)]);
        headPending_.reset();
        headClearPending_ = false;
        uiResetPending_ = !onGameThread;
        paused_.store(false);
    }
    {
        std::lock_guard<std::mutex> lock(obsM_);
        observations_.clear();
    }
    hello_.Reset();
    if (onGameThread) {
        std::lock_guard<std::mutex> ui(uiM_);
        ResetUiLocked();
    }
    AH_INFO("ciclo de vida: %s — vozes, legenda, face, olhar e Hello limpos (%zu vozes)", kNames[static_cast<int>(why)], n);
}

void Engine::OnMenuChange(const std::string& menu, bool opening) {
    if (opening && menu == "MainMenu") ResetForLifecycle(ResetReason::MainMenu, true);
    if (deps_.head) deps_.head->OnMenu(menu, opening);
}

// ================================================================== tick (tarefa de UI)
bool Engine::Tick() {
    if (!deps_.game) return false;
    std::lock_guard<std::mutex> ui(uiM_);
    const double now = Now();

    // Fase 1: o que amostrar.
    std::set<uint32_t> actors;
    bool doUiReset = false, doRelease = false, doHeadClear = false, ambient = false;
    std::optional<HeadTrackRequest> headReq;
    float helloMax = 420.0f;
    bool helloCaptureOn = true;
    {
        std::lock_guard<std::mutex> lock(m_);
        for (auto& kv : voices_) {
            if (kv.second.actor) actors.insert(kv.second.actor);
        }
        doUiReset = uiResetPending_;
        doRelease = releaseUiPending_;
        doHeadClear = headClearPending_;
        uiResetPending_ = releaseUiPending_ = headClearPending_ = false;
        headReq = headPending_;
        headPending_.reset();
        ambient = ambientHeadTracking_;
        if (config_) {
            helloMax = config_->hello.speakerMaxDistance;
            helloCaptureOn = config_->hello.capture;
        }
    }
    std::vector<SubtitleObservation> obs;
    {
        std::lock_guard<std::mutex> lock(obsM_);
        obs.swap(observations_);
    }
    if (doUiReset) ResetUiLocked();
    if (headReq) actors.insert(headReq->target);
    if (headIsActive_ && headActive_.target) actors.insert(headActive_.target);
    for (const auto& o : obs) actors.insert(o.speaker);
    const uint32_t lastSpeaker = hello_.LastSpeaker();
    if (ambient && lastSpeaker) actors.insert(lastSpeaker);

    // Fase 2: jogo (sem trava do motor).
    const GameSnapshot snap = deps_.game->SampleGame();
    std::map<uint32_t, ActorSample> samples;
    for (uint32_t a : actors) samples[a] = deps_.game->SampleActor(a);

    // Hello: valida o falante de cada fala observada e alimenta o rastreador.
    if (helloCaptureOn) {
        for (const auto& o : obs) {
            const ActorSample& sp = samples[o.speaker];
            const bool valid = sp.exists && sp.isActor && sp.has3D && !sp.isPlayer && snap.player.exists &&
                               sp.cellId == snap.player.cellId && Distance(sp, snap.player) <= helloMax;
            if (!valid) continue;
            if (hello_.Observe(o.speaker, o.info, o.directed, o.time)) {
                AH_DEBUG("hello: candidato INFO %08X falante %08X", o.info, o.speaker);
            }
        }
    }
    hello_.Update(now, snap.paused || snap.dialogueMenuOpen);

    // Fase 3: atualiza vozes e decide o que mostrar.
    std::optional<CaptionWish> captionWish;
    std::vector<LipWish> lipWishes;
    std::set<int> live;
    bool busy = false;
    float headMax = 1024.0f;
    {
        std::lock_guard<std::mutex> lock(m_);
        paused_.store(snap.paused);
        std::vector<std::pair<int, const char*>> toFinish;
        for (auto& kv : voices_) {
            Voice& v = kv.second;
            if (v.actor) {
                const ActorSample& s = samples[v.actor];
                if (const char* why = AccessibilityProblem(s, snap.player)) {
                    toFinish.push_back({v.handle, why});
                    continue;
                }
                const float att = snap.player.exists ? DistanceAttenuation(Distance(s, snap.player)) : v.attenuation;
                if (std::fabs(att - v.attenuation) > 0.001f || !v.started) {
                    v.attenuation = att;
                    ApplyGainLocked(v);
                }
                v.speakerName = s.displayName;
                if (!v.started) {
                    if (!deps_.audio->Start(v.backendId)) {
                        toFinish.push_back({v.handle, "falha ao iniciar"});
                        continue;
                    }
                    v.started = true;
                }
            }
            if (snap.paused && !v.pausedByGame) {
                deps_.audio->Pause(v.backendId);
                v.pausedByGame = true;
            } else if (!snap.paused && v.pausedByGame) {
                deps_.audio->Resume(v.backendId);
                v.pausedByGame = false;
            }
            bool finished = false;
            uint64_t played = v.samplesPlayed;
            if (deps_.audio->Query(v.backendId, played, finished)) v.samplesPlayed = played;
            if (finished) toFinish.push_back({v.handle, "fim"});
        }
        for (auto& f : toFinish) FinishLocked(f.first, f.second);

        const bool captionsOn = (captionsOverride_ ? *captionsOverride_ : (!config_ || config_->captions.enable)) &&
                                (!config_ || config_->captions.hud == "vanilla");
        const bool lipOn = !config_ || config_->lipsync.enable;
        const Voice* best = nullptr;
        std::map<uint32_t, const Voice*> lipVoice;  // voz mais recente com animação por ator
        for (auto& kv : voices_) {
            const Voice& v = kv.second;
            live.insert(v.handle);
            if (captionsOn && !snap.paused && !v.caption.empty() && v.started && !captions_.HasYielded(v.handle)) {
                if (!best || v.seq > best->seq) best = &v;
            }
            if (lipOn && v.actor && v.started && (v.lipTrack || v.envelope)) {
                auto& slot = lipVoice[v.actor];
                if (!slot || v.seq > slot->seq) slot = &v;
            }
        }
        for (auto& kv : lipVoice) {
            const Voice& v = *kv.second;
            const double t = static_cast<double>(v.samplesPlayed) / v.sampleRate;
            LipWish w;
            w.actor = v.actor;
            w.handle = v.handle;
            w.source = v.lipSource;
            bool any = false;
            if (v.lipTrack) {
                any = SampleLipRaw(*v.lipTrack, t, w.raw);
            } else if (v.envelope) {
                w.amplitude = v.envelope->At(t);
                any = t <= v.duration;
            }
            if (any) lipWishes.push_back(std::move(w));
        }
        if (best) captionWish = CaptionWish{best->handle, best->caption, best->speakerName};
        busy = !voices_.empty();
        if (config_) headMax = config_->headTracking.maxDistance;
    }

    // Fase 4: HUD, face e olhar (sem trava do motor).
    if (deps_.hud) {
        if (doRelease) captions_.Release(*deps_.hud);
        captions_.Update(captionWish ? &*captionWish : nullptr, snap.dialogueMenuOpen, *deps_.hud);
        captions_.Prune(live);
    }
    if (deps_.face) lip_.Update(lipWishes, snap.paused, *deps_.face, lipTables_);

    if (deps_.head && deps_.head->Available()) {
        auto targetOk = [&](uint32_t target, const char** why) {
            const ActorSample& s = samples[target];
            if (!s.exists || !s.has3D || s.isPlayer) *why = "alvo inválido";
            else if (!snap.player.exists) *why = "jogador indisponível";
            else if (s.cellId != snap.player.cellId) *why = "outra célula";
            else if (Distance(s, snap.player) > headMax) *why = "fora de alcance";
            else if (snap.paused) *why = "pausa";
            else if (snap.dialogueMenuOpen) *why = "conversa vanilla";
            else if (!snap.cameraAllowsHeadTracking) *why = "câmera fora da 3ª pessoa";
            else return true;
            return false;
        };
        if (doHeadClear) headIsActive_ = false;
        if (headReq) {
            const char* why = nullptr;
            if (!live.count(headReq->speechHandle)) AH_DEBUG("olhar: fala %d já terminou", headReq->speechHandle);
            else if (!targetOk(headReq->target, &why)) AH_INFO("olhar: pedido recusado (%s)", why);
            else {
                headActive_ = *headReq;
                headIsActive_ = true;
            }
        }
        uint32_t target = 0;
        if (headIsActive_) {
            const char* why = nullptr;
            if (!live.count(headActive_.speechHandle) || !targetOk(headActive_.target, &why)) {
                AH_DEBUG("olhar: devolvendo controle (%s)", why ? why : "fala terminou");
                headIsActive_ = false;  // perda do alvo encerra o pedido
            } else {
                target = headActive_.target;
            }
        }
        if (!target && ambient && lastSpeaker) {
            // Ambiente: olha durante uma fala vanilla detectada, mesmo sem resposta.
            const ActorSample& s = samples[lastSpeaker];
            const double since = now - hello_.LastSpeechTime();
            const bool speaking = s.talkingKnown ? (s.talking && since <= 15.0) : since <= 4.0;
            const char* why = nullptr;
            if (speaking && targetOk(lastSpeaker, &why)) target = lastSpeaker;
        }
        if (target != headTargetSent_) {
            deps_.head->SetTarget(target);
            headTargetSent_ = target;
        }
    }
    return busy || captions_.OwnedHandle() != 0 || headIsActive_ || headTargetSent_ != 0 || lip_.SessionCount() != 0;
}

}  // namespace ah
