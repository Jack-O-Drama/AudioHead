// Implementações falsas das interfaces do núcleo, para testes fora do jogo.
#pragma once

#include <map>

#include "core/interfaces.h"
#include "core/paths.h"

namespace ah::test {

class MemFs : public IFileSystem {
public:
    std::map<std::string, std::vector<uint8_t>> files;  // chave: caminho com '\\', minúsculas
    std::map<std::string, int64_t> mtimes;

    void Put(const std::string& rel, const std::vector<uint8_t>& data) {
        files[ToLowerAscii(rel)] = data;
        mtimes[ToLowerAscii(rel)]++;
    }
    void Put(const std::string& rel, const std::string& text) { Put(rel, std::vector<uint8_t>(text.begin(), text.end())); }
    void Remove(const std::string& rel) { files.erase(ToLowerAscii(rel)); }

    bool IsFile(const std::string& rel) override { return files.count(ToLowerAscii(rel)) != 0; }
    bool IsDirectory(const std::string& rel) override {
        const std::string p = ToLowerAscii(rel) + "\\";
        for (auto& kv : files) {
            if (kv.first.compare(0, p.size(), p) == 0) return true;
        }
        return false;
    }
    std::optional<FileStamp> Stamp(const std::string& rel) override {
        auto it = files.find(ToLowerAscii(rel));
        if (it == files.end()) return std::nullopt;
        return FileStamp{it->second.size(), mtimes[it->first]};
    }
    bool ReadFile(const std::string& rel, size_t maxBytes, std::vector<uint8_t>& out) override {
        auto it = files.find(ToLowerAscii(rel));
        if (it == files.end() || it->second.size() > maxBytes) return false;
        out = it->second;
        return true;
    }
    bool ListFiles(const std::string& relDir, std::vector<std::string>& names) override {
        names.clear();
        const std::string p = ToLowerAscii(relDir) + "\\";
        bool any = false;
        for (auto& kv : files) {
            if (kv.first.compare(0, p.size(), p) != 0) continue;
            any = true;
            const std::string rest = kv.first.substr(p.size());
            if (rest.find('\\') == std::string::npos) names.push_back(rest);
        }
        return any;
    }
};

class FakeAudio : public IAudioBackend {
public:
    struct V {
        std::shared_ptr<const AudioClip> clip;
        bool started = false, paused = false, destroyed = false;
        float gain = -1;
        uint64_t played = 0;
        bool finished = false;
    };
    std::map<uint64_t, V> voices;
    uint64_t next = 1;
    bool failCreate = false;

    uint64_t CreateVoice(std::shared_ptr<const AudioClip> clip) override {
        if (failCreate) return 0;
        voices[next].clip = std::move(clip);
        return next++;
    }
    bool Start(uint64_t id) override { return voices[id].started = true; }
    bool Pause(uint64_t id) override { return voices[id].paused = true; }
    bool Resume(uint64_t id) override {
        voices[id].paused = false;
        return true;
    }
    void Destroy(uint64_t id) override { voices[id].destroyed = true; }
    bool SetGain(uint64_t id, float g) override {
        voices[id].gain = g;
        return true;
    }
    bool Query(uint64_t id, uint64_t& played, bool& finished) override {
        auto& v = voices[id];
        played = v.played;
        finished = v.finished;
        return true;
    }
    // Avança o "tempo" de todas as vozes em execução.
    void Advance(double sec) {
        for (auto& kv : voices) {
            auto& v = kv.second;
            if (!v.started || v.paused || v.destroyed || !v.clip) continue;
            v.played += static_cast<uint64_t>(sec * v.clip->sampleRate);
            if (v.played >= v.clip->totalFrames) {
                v.played = v.clip->totalFrames;
                v.finished = true;
            }
        }
    }
    V* Live(size_t index) {  // n-ésima voz não destruída
        for (auto& kv : voices) {
            if (!kv.second.destroyed && index-- == 0) return &kv.second;
        }
        return nullptr;
    }
    size_t LiveCount() const {
        size_t n = 0;
        for (auto& kv : voices) n += !kv.second.destroyed;
        return n;
    }
};

class FakeGame : public IGame {
public:
    GameSnapshot snap;
    std::map<uint32_t, ActorSample> actors;
    FakeGame() {
        snap.player.exists = snap.player.has3D = snap.player.isActor = snap.player.isPlayer = true;
        snap.player.cellId = 0x100;
        snap.player.worldspaceKey = 0x3C;
    }
    ActorSample& Actor(uint32_t h) {
        auto& a = actors[h];
        a.exists = a.has3D = a.isActor = true;
        a.cellId = snap.player.cellId;
        a.worldspaceKey = snap.player.worldspaceKey;
        a.interior = snap.player.interior;
        return a;
    }
    GameSnapshot SampleGame() override { return snap; }
    ActorSample SampleActor(uint32_t h) override {
        auto it = actors.find(h);
        return it == actors.end() ? ActorSample{} : it->second;
    }
};

class FakeHud : public IHudSubtitle {
public:
    bool available = true;
    HudState state;
    int shows = 0, restores = 0;
    bool Read(HudState& out) override {
        if (!available) return false;
        out = state;
        return true;
    }
    bool Show(const std::string& text, const std::string& speaker) override {
        if (!available) return false;
        state.text = text;
        state.speaker = speaker;
        state.clipVisible = state.textVisible = state.speakerVisible = true;
        state.clipAlpha = 1.0;
        ++shows;
        return true;
    }
    bool Restore(const HudState& s) override {
        state = s;
        ++restores;
        return true;
    }
    std::string LastError() const override { return available ? "" : "HUD ausente"; }
    // O jogo escreve uma legenda de NPC.
    void GameWrites(const std::string& t) {
        state.text = t;
        state.clipVisible = state.textVisible = true;
        state.clipAlpha = 1.0;
    }
};

class FakeFace : public IFaceMorphs {
public:
    bool available = true;
    struct Inst {
        FaceWeights w{};
        uint32_t pose = 0;
        int refs = 0;
    };
    std::map<uint64_t, Inst> instances;       // instância -> estado
    std::map<uint32_t, uint64_t> actorInst;   // ator -> instância atual (0 = sem)
    std::map<uint32_t, bool> vanilla;
    int writes = 0;
    bool Available() const override { return available; }
    std::string UnavailableReason() const override { return "teste"; }
    uint64_t Resolve(uint32_t a) override {
        auto it = actorInst.find(a);
        return it == actorInst.end() ? 0 : it->second;
    }
    bool VanillaOwnsFace(uint32_t a) override { return vanilla[a]; }
    bool Retain(uint64_t i) override {
        auto it = instances.find(i);
        if (it == instances.end()) return false;
        ++it->second.refs;
        return true;
    }
    void Release(uint64_t i) override { --instances[i].refs; }
    bool Read(uint64_t i, FaceWeights& out, uint32_t& pose) override {
        auto it = instances.find(i);
        if (it == instances.end() || it->second.refs <= 0) return false;
        out = it->second.w;
        pose = it->second.pose;
        return true;
    }
    bool Write(uint64_t i, const MorphMask& mask, const FaceWeights& v) override {
        auto it = instances.find(i);
        if (it == instances.end() || it->second.refs <= 0) return false;
        for (int m = 0; m < kFaceMorphCount; ++m) {
            if (mask[m]) it->second.w[m] = v[m];
        }
        ++writes;
        return true;
    }
    // Cria a instância 'i' como a atual do ator 'a'.
    FaceWeights& Bind(uint32_t a, uint64_t i) {
        actorInst[a] = i;
        return instances[i].w;
    }
};

class FakeHead : public IHeadTracker {
public:
    uint32_t target = 0;
    int resets = 0, sets = 0;
    HeadTrackingParams params;
    bool Available() const override { return true; }
    std::string UnavailableReason() const override { return {}; }
    void SetParams(const HeadTrackingParams& p) override { params = p; }
    std::vector<std::pair<std::string, bool>> menus;
    void OnMenu(const std::string& m, bool opening) override { menus.emplace_back(m, opening); }
    void SetTarget(uint32_t t) override {
        target = t;
        ++sets;
    }
    void Reset() override {
        target = 0;
        ++resets;
    }
};

}  // namespace ah::test
