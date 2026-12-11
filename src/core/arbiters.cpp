#include "core/arbiters.h"

#include <algorithm>
#include <cmath>

namespace ah {

// ================================================================== legenda
namespace {
bool LooksLikeForeignSubtitle(const HudState& s) {
    // Uma legenda de NPC já exibida: texto presente, clipe visível e opaco.
    return !s.text.empty() && s.clipVisible && s.textVisible && s.clipAlpha > 0.05;
}
bool VisibilityDiffers(const HudState& cur) {
    return !cur.clipVisible || !cur.textVisible || cur.clipAlpha < 0.999;
}
}  // namespace

void CaptionArbiter::ReleaseOwned(IHudSubtitle& hud, bool restore) {
    if (!owned_) return;
    if (restore) {
        HudState cur;
        // Restaura somente se o campo ainda mostra o nosso texto.
        if (hud.Read(cur) && cur.text == written_.text) hud.Restore(saved_);
    }
    owned_ = 0;
    reasserts_ = 0;
}

void CaptionArbiter::Update(const CaptionWish* wish, bool dialogueOpen, IHudSubtitle& hud) {
    if (owned_) {
        HudState cur;
        if (!hud.Read(cur)) {
            AH_WARN("legenda: campo do HUD sumiu enquanto exibia o handle %d", owned_);
            owned_ = 0;
            reasserts_ = 0;
        } else if (cur.text != written_.text) {
            // O jogo assumiu o conteúdo: cede sem apagar e não disputa de novo.
            AH_INFO("legenda: o jogo assumiu o campo; handle %d cedido", owned_);
            yielded_.insert(owned_);
            owned_ = 0;
            reasserts_ = 0;
        } else if (!wish || wish->handle != owned_ || dialogueOpen) {
            ReleaseOwned(hud, true);
        } else if (VisibilityDiffers(cur) && reasserts_ < 3) {
            // Algo escondeu o clipe mas o texto ainda é nosso: reafirma poucas vezes.
            ++reasserts_;
            hud.Show(wish->text, wish->speaker);
            HudState after;
            if (hud.Read(after)) written_ = after;
        }
    }
    if (owned_ || !wish || dialogueOpen || yielded_.count(wish->handle)) return;

    HudState cur;
    if (!hud.Read(cur)) {
        const std::string why = hud.LastError();
        if (why != lastUnavailable_) {
            AH_WARN("legenda: campo vanilla indisponível (%s); áudio e GetHandleCaption seguem normais", why.c_str());
            lastUnavailable_ = why;
        }
        return;
    }
    lastUnavailable_.clear();
    if (LooksLikeForeignSubtitle(cur)) return;  // legenda de NPC em exibição tem prioridade
    saved_ = cur;
    if (!hud.Show(wish->text, wish->speaker)) {
        AH_WARN("legenda: falha ao escrever no campo (%s)", hud.LastError().c_str());
        return;
    }
    HudState after;
    if (!hud.Read(after)) return;
    written_ = after;
    owned_ = wish->handle;
    reasserts_ = 0;
}

void CaptionArbiter::Release(IHudSubtitle& hud) { ReleaseOwned(hud, true); }

void CaptionArbiter::Reset() {
    owned_ = 0;
    reasserts_ = 0;
    yielded_.clear();
    lastUnavailable_.clear();
}

void CaptionArbiter::Prune(const std::set<int>& live) {
    for (auto it = yielded_.begin(); it != yielded_.end();) {
        it = live.count(*it) ? std::next(it) : yielded_.erase(it);
    }
}

// ================================================================== morphs
bool LipDriver::Session::AnyOwned() const {
    for (uint8_t st : state) {
        if (st == kOwned) return true;
    }
    return false;
}

void LipDriver::End(uint32_t actor, Session& s, IFaceMorphs& face, const char* why) {
    FaceWeights cur{};
    uint32_t pose = 0;
    if (s.AnyOwned() && face.Read(s.instance, cur, pose)) {
        MorphMask mask{};
        size_t restored = 0;
        for (int m = 0; m < kFaceMorphCount; ++m) {
            // Só devolve o que ainda é nosso (valor atual = última escrita).
            if (s.state[m] == kOwned && std::fabs(cur[m] - s.written[m]) <= kMatchEpsilon) {
                mask[m] = true;
                ++restored;
            }
        }
        if (restored) face.Write(s.instance, mask, s.baseline);
        AH_DEBUG("lip: ator %08X voz %d solta (%s), %zu pesos restaurados", actor, s.handle, why, restored);
    } else {
        AH_DEBUG("lip: ator %08X voz %d solta (%s)", actor, s.handle, why);
    }
    face.Release(s.instance);
}

void LipDriver::Update(const std::vector<LipWish>& wishes, bool blockAll, IFaceMorphs& face,
                       const LipConversionTables& tables) {
    if (!face.Available()) {
        if (!sessions_.empty()) {
            for (auto& kv : sessions_) face.Release(kv.second.instance);
            sessions_.clear();
            Publish();
        }
        return;
    }
    std::map<uint32_t, const LipWish*> want;
    if (!blockAll) {
        for (const auto& w : wishes) want[w.actor] = &w;
    }
    std::map<uint32_t, uint64_t> instanceNow;
    std::map<uint32_t, bool> vanillaNow;
    auto inst = [&](uint32_t a) {
        auto it = instanceNow.find(a);
        if (it == instanceNow.end()) it = instanceNow.emplace(a, face.Resolve(a)).first;
        return it->second;
    };
    auto vanilla = [&](uint32_t a) {
        auto it = vanillaNow.find(a);
        if (it == vanillaNow.end()) it = vanillaNow.emplace(a, face.VanillaOwnsFace(a)).first;
        return it->second;
    };

    // 1) encerra sessões que não valem mais
    for (auto it = sessions_.begin(); it != sessions_.end();) {
        const uint32_t actor = it->first;
        Session& s = it->second;
        auto w = want.find(actor);
        const char* why = nullptr;
        if (blockAll) why = "pausa ou recarga";
        else if (w == want.end()) why = "voz terminou ou sem curva";
        else if (w->second->handle != s.handle) why = "outra voz no ator";
        else if (vanilla(actor)) why = "diálogo vanilla assumiu";
        else if (inst(actor) != s.instance) why = "instância FaceGen trocou ou ator descarregado";
        if (why) {
            End(actor, s, face, why);
            it = sessions_.erase(it);
        } else {
            ++it;
        }
    }
    // 2) aplica
    for (auto& kv : want) {
        const uint32_t actor = kv.first;
        const LipWish& w = *kv.second;
        auto it = sessions_.find(actor);
        if (it == sessions_.end()) {
            if (vanilla(actor)) continue;
            const uint64_t i = inst(actor);
            if (!i || !face.Retain(i)) continue;
            Session s;
            s.handle = w.handle;
            s.instance = i;
            it = sessions_.emplace(actor, s).first;
        }
        Session& s = it->second;
        FaceWeights cur{};
        uint32_t pose = 0;
        if (!face.Read(s.instance, cur, pose)) continue;
        FaceWeights desired{};
        bool ok = true;
        if (w.source == LipSource::Amplitude) {
            desired[kJawOpenMorph] = std::min(1.0f, std::max(0.0f, w.amplitude));
        } else {
            ok = ConvertLipToFace(w.source == LipSource::Tom3 ? LipKind::Tom3 : LipKind::V1Dense, w.raw.data(),
                                  w.raw.size(), tables, pose, desired);
        }
        if (!ok) continue;  // PoseSet fora de 0..1 ou tabelas indisponíveis: não toca na face
        MorphMask mask{};
        bool any = false;
        for (int m = 0; m < kFaceMorphCount; ++m) {
            if (s.state[m] == kOwned && std::fabs(cur[m] - s.written[m]) > kMatchEpsilon) {
                s.state[m] = kCeded;  // outro escritor assumiu este morph
                AH_DEBUG("lip: ator %08X cedeu o morph %d", actor, m);
            }
            if (s.state[m] == kFree && desired[m] > kAcquireThreshold && cur[m] >= 0.0f &&
                cur[m] <= kAcquireMaxCurrent) {
                s.state[m] = kOwned;
                s.baseline[m] = cur[m];
            }
            if (s.state[m] == kOwned) {
                mask[m] = true;
                any = true;
            }
        }
        if (any && face.Write(s.instance, mask, desired)) {
            for (int m = 0; m < kFaceMorphCount; ++m) {
                if (mask[m]) s.written[m] = desired[m];
            }
        }
    }
    Publish();
}

void LipDriver::ReleaseAll(IFaceMorphs& face) {
    for (auto& kv : sessions_) End(kv.first, kv.second, face, "liberação geral");
    sessions_.clear();
    Publish();
}

void LipDriver::Publish() {
    std::lock_guard<std::mutex> lock(publishMutex_);
    published_.clear();
    for (auto& kv : sessions_) {
        if (kv.second.AnyOwned()) published_.insert(kv.first);
    }
}

bool LipDriver::IsActive(uint32_t actor) const {
    std::lock_guard<std::mutex> lock(publishMutex_);
    return published_.count(actor) != 0;
}

// ================================================================== Hello
void HelloTracker::SetCatalog(std::map<uint32_t, Known> catalog) {
    std::lock_guard<std::mutex> lock(m_);
    catalog_ = std::move(catalog);
}

size_t HelloTracker::CatalogSize() const {
    std::lock_guard<std::mutex> lock(m_);
    return catalog_.size();
}

bool HelloTracker::IsKnown(uint32_t info) const {
    std::lock_guard<std::mutex> lock(m_);
    return info && catalog_.count(info);
}

bool HelloTracker::Observe(uint32_t speaker, uint32_t info, bool /*directed*/, double now) {
    // O sinal "dirigido" pode vir falso mesmo num Hello válido: não é requisito.
    std::lock_guard<std::mutex> lock(m_);
    lastSpeech_ = now;
    lastSpeaker_ = speaker;
    auto it = info ? catalog_.find(info) : catalog_.end();
    if (it == catalog_.end()) return false;  // desconhecido: nunca presume resposta
    auto same = [&](const HelloReaction& r) { return r.speaker == speaker && r.info == info; };
    if (candidate_ && same(*candidate_)) return false;  // repetição da mesma linha
    if (ready_ && same(*ready_)) return false;
    for (const auto& r : recent_) {
        if (same(r) && now - r.time <= kDuplicateWindow) return false;
    }
    candidate_ = HelloReaction{it->second.code, speaker, info, it->second.requiredQuest, now};
    return true;
}

void HelloTracker::Update(double now, bool clear) {
    std::lock_guard<std::mutex> lock(m_);
    if (clear) {
        candidate_.reset();
        ready_.reset();
        return;
    }
    if (ready_ && now - ready_->time > kReadyTtl) ready_.reset();
    if (candidate_) {
        if (now - candidate_->time > kCandidateTtl) {
            candidate_.reset();
        } else if (now - lastSpeech_ >= kQuietSec) {
            ready_ = *candidate_;
            ready_->time = now;
            recent_.push_back(*ready_);
            candidate_.reset();
        }
    }
    while (!recent_.empty() && now - recent_.front().time > kDuplicateWindow) recent_.pop_front();
}

int HelloTracker::Take(double now) {
    std::lock_guard<std::mutex> lock(m_);
    if (!ready_ || now - ready_->time > kReadyTtl) {
        ready_.reset();
        return 0;
    }
    delivered_ = *ready_;
    ready_.reset();
    return delivered_->code;
}

bool HelloTracker::HasDelivered() const {
    std::lock_guard<std::mutex> lock(m_);
    return delivered_.has_value();
}

HelloReaction HelloTracker::Delivered() const {
    std::lock_guard<std::mutex> lock(m_);
    return delivered_.value_or(HelloReaction{});
}

void HelloTracker::Reset() {
    std::lock_guard<std::mutex> lock(m_);
    candidate_.reset();
    ready_.reset();
    delivered_.reset();
    recent_.clear();
    lastSpeech_ = -1e9;
    lastSpeaker_ = 0;
}

uint32_t HelloTracker::LastSpeaker() const {
    std::lock_guard<std::mutex> lock(m_);
    return lastSpeaker_;
}

double HelloTracker::LastSpeechTime() const {
    std::lock_guard<std::mutex> lock(m_);
    return lastSpeech_;
}

// ================================================================== yaw
float SignedYawTo(float fx, float fy, float dx, float dy) {
    const float cross = fx * dy - fy * dx;
    const float dot = fx * dx + fy * dy;
    if (cross == 0.0f && dot == 0.0f) return 0.0f;
    return std::atan2(cross, dot);
}

float StepHeadYaw(float current, float desired, bool tracking, float dt, const HeadTrackingParams& p) {
    if (!(dt > 0.0f)) return current;
    if (dt > 0.25f) dt = 0.25f;  // quadros muito longos (carregamento) não dão salto
    if (desired > p.maxYaw) desired = p.maxYaw;
    if (desired < -p.maxYaw) desired = -p.maxYaw;
    const float rate = tracking ? p.aimRate : p.releaseRate;
    const float k = 1.0f - std::exp(-rate * dt);
    float next = current + (desired - current) * k;
    if (!tracking && std::fabs(next) < 1e-3f) next = 0.0f;  // chega ao neutro
    return next;
}

}  // namespace ah
