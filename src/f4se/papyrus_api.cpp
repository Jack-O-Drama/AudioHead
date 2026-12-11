// Registro das funções nativas do script AudioHead (contrato FO4).
// Nomes, tipos e ordem dos argumentos seguem papyrus/AudioHead.psc.
#include "common/IPrefix.h"

#include "f4se/GameReferences.h"
#include "f4se/PapyrusNativeFunctions.h"
#include "f4se/PapyrusVM.h"

#include "core/common.h"
#include "f4se/game_bridge.h"
#include "f4se/plugin_state.h"

namespace ah::f4se {

namespace {

constexpr const char* kScript = "AudioHead";

std::string S(const BSFixedString& s) {
    const char* c = s.c_str();
    return c ? std::string(c) : std::string();
}

Engine* E() { return GetEngine(); }

// Ator opcional: None -> 0 (sem ator, 2D). Ator inválido -> falha.
bool ActorArg(Actor* a, uint32_t& handle) {
    handle = 0;
    if (!a) return true;
    handle = HandleFromActor(a);
    return handle != 0;
}

// ------------------------------------------------------------------ configuração e reprodução
bool ReloadConfig(StaticFunctionTag*) { return E() && E()->ReloadConfig(); }

SInt32 PlayVoiceFromSlot(StaticFunctionTag*, BSFixedString slot, BSFixedString category, Actor* akFollow, float volume,
                         BSFixedString asGroup, BSFixedString channel, bool blockLipSync) {
    uint32_t h;
    if (!E() || !ActorArg(akFollow, h)) return 0;
    return E()->PlayVoiceFromSlot(S(slot), S(category), h, volume, S(asGroup), S(channel), blockLipSync);
}

SInt32 PlaySFX(StaticFunctionTag*, BSFixedString sfxName, Actor* akFollow, float volume, BSFixedString asGroup,
               BSFixedString channel) {
    uint32_t h;
    if (!E() || !ActorArg(akFollow, h)) return 0;
    return E()->PlaySFX(S(sfxName), h, volume, S(asGroup), S(channel));
}

SInt32 PlayFile(StaticFunctionTag*, BSFixedString path, Actor* akFollow, float volume, BSFixedString asGroup,
                BSFixedString channel) {
    uint32_t h;
    if (!E() || !ActorArg(akFollow, h)) return 0;
    return E()->PlayFile(S(path), h, volume, S(asGroup), S(channel), false);
}

SInt32 PlayFolder(StaticFunctionTag*, BSFixedString folder, Actor* akFollow, float volume, BSFixedString asGroup,
                  BSFixedString channel) {
    uint32_t h;
    if (!E() || !ActorArg(akFollow, h)) return 0;
    return E()->PlayFolder(S(folder), h, volume, S(asGroup), S(channel), false);
}

SInt32 PlayFileWithLipSync(StaticFunctionTag*, BSFixedString path, Actor* akFollow, float volume, BSFixedString asGroup,
                           BSFixedString channel) {
    uint32_t h;
    if (!E() || !ActorArg(akFollow, h)) return 0;
    return E()->PlayFile(S(path), h, volume, S(asGroup), S(channel), true);
}

SInt32 PlayFolderWithLipSync(StaticFunctionTag*, BSFixedString folder, Actor* akFollow, float volume,
                             BSFixedString asGroup, BSFixedString channel) {
    uint32_t h;
    if (!E() || !ActorArg(akFollow, h)) return 0;
    return E()->PlayFolder(S(folder), h, volume, S(asGroup), S(channel), true);
}

SInt32 PlayVoice(StaticFunctionTag*, Actor* akActor, BSFixedString category, float volume, BSFixedString asGroup,
                 BSFixedString channel, bool blockLipSync) {
    if (!E() || !akActor) return 0;
    const std::string slot = E()->GetSlotForActor(FormIdOf(akActor));
    if (slot.empty()) {
        AH_WARN("PlayVoice: nenhum slot para o ator %08X e sem 'default' em [actors]", FormIdOf(akActor));
        return 0;
    }
    uint32_t h;
    if (!ActorArg(akActor, h)) return 0;
    return E()->PlayVoiceFromSlot(slot, S(category), h, volume, S(asGroup), S(channel), blockLipSync);
}

BSFixedString GetSlotForActor(StaticFunctionTag*, Actor* akActor) {
    if (!E() || !akActor) return BSFixedString("");
    return BSFixedString(E()->GetSlotForActor(FormIdOf(akActor)).c_str());
}

// ------------------------------------------------------------------ handles
bool IsHandlePlaying(StaticFunctionTag*, SInt32 handle) { return E() && E()->IsHandlePlaying(handle); }
bool StopHandle(StaticFunctionTag*, SInt32 handle) { return E() && E()->StopHandle(handle); }
float GetHandleDuration(StaticFunctionTag*, SInt32 handle) { return E() ? E()->GetHandleDuration(handle) : 0.0f; }
BSFixedString GetHandlePath(StaticFunctionTag*, SInt32 handle) {
    return BSFixedString(E() ? E()->GetHandlePath(handle).c_str() : "");
}
BSFixedString GetHandleCaption(StaticFunctionTag*, SInt32 handle) {
    return BSFixedString(E() ? E()->GetHandleCaption(handle).c_str() : "");
}
void SetHandleVolume(StaticFunctionTag*, SInt32 handle, float volume) {
    if (E()) E()->SetHandleVolume(handle, volume);
}

// ------------------------------------------------------------------ grupos e canais
void SetGroupVolume(StaticFunctionTag*, BSFixedString g, float v) {
    if (E()) E()->SetGroupVolume(S(g), v);
}
void DuckGroup(StaticFunctionTag*, BSFixedString g, float factor) {
    if (E()) E()->DuckGroup(S(g), factor);
}
void UnduckGroup(StaticFunctionTag*, BSFixedString g) {
    if (E()) E()->UnduckGroup(S(g));
}
void StopGroup(StaticFunctionTag*, BSFixedString g) {
    if (E()) E()->StopGroup(S(g));
}
void StopAllAudio(StaticFunctionTag*) {
    if (E()) E()->StopAllAudio();
}
void StopChannel(StaticFunctionTag*, BSFixedString c) {
    if (E()) E()->StopChannel(S(c));
}
bool FileExists(StaticFunctionTag*, BSFixedString path) { return E() && E()->FileExists(S(path)); }
bool IsGamePaused(StaticFunctionTag*) { return E() && E()->IsGamePaused(); }

// ------------------------------------------------------------------ extensões Living Player
BSFixedString NearbyDiscoveryMarker(StaticFunctionTag*, BSFixedString mapPath, BSFixedString scope, float x, float y,
                                    float z) {
    return BSFixedString(E() ? E()->NearbyDiscoveryMarker(S(mapPath), S(scope), x, y, z).c_str() : "");
}
BSFixedString LookupAudioStem(StaticFunctionTag*, BSFixedString mapPath, BSFixedString aliasKey) {
    return BSFixedString(E() ? E()->LookupAudioStem(S(mapPath), S(aliasKey)).c_str() : "");
}

// ------------------------------------------------------------------ lip e legendas
bool IsLipSyncActive(StaticFunctionTag*, Actor* akActor) {
    if (!E() || !akActor) return false;
    return E()->IsLipSyncActive(HandleFromActor(akActor));
}
void SetCaptionsEnabled(StaticFunctionTag*, bool enable) {
    if (E()) E()->SetCaptionsEnabled(enable);
}
bool AreCaptionsEnabled(StaticFunctionTag*) { return E() && E()->AreCaptionsEnabled(); }

// ------------------------------------------------------------------ olhar e Hello
bool TrackPlayerHead(StaticFunctionTag*, SInt32 speechHandle, Actor* target) {
    if (!E()) return false;
    if (speechHandle == 0) return E()->TrackPlayerHead(0, 0);
    const uint32_t h = HandleFromActor(target);
    return h && E()->TrackPlayerHead(speechHandle, h);
}
SInt32 TakeHelloResponse(StaticFunctionTag*) { return E() ? E()->TakeHelloResponse() : 0; }
bool TrackHelloSpeaker(StaticFunctionTag*, SInt32 speechHandle) { return E() && E()->TrackHelloSpeaker(speechHandle); }
void SetAmbientHeadTracking(StaticFunctionTag*, bool enabled) {
    if (E()) E()->SetAmbientHeadTracking(enabled);
}
SInt32 GetHelloRequiredQuest(StaticFunctionTag*) { return E() ? E()->GetHelloRequiredQuest() : -1; }
Actor* GetHelloSpeaker(StaticFunctionTag*) { return E() ? ActorFromHandle(E()->GetHelloSpeaker()) : nullptr; }

const char* const kNames[] = {
    "ReloadConfig",       "PlayVoiceFromSlot",     "PlaySFX",          "PlayFile",
    "PlayFolder",         "IsHandlePlaying",       "StopHandle",       "GetHandleDuration",
    "GetHandlePath",      "SetHandleVolume",       "SetGroupVolume",   "DuckGroup",
    "UnduckGroup",        "StopGroup",             "StopAllAudio",     "StopChannel",
    "FileExists",         "NearbyDiscoveryMarker", "LookupAudioStem",  "IsGamePaused",
    "PlayVoice",          "GetSlotForActor",       "PlayFileWithLipSync", "IsLipSyncActive",
    "GetHandleCaption",   "SetCaptionsEnabled",    "AreCaptionsEnabled", "TrackPlayerHead",
    "PlayFolderWithLipSync", "TakeHelloResponse",  "TrackHelloSpeaker", "SetAmbientHeadTracking",
    "GetHelloRequiredQuest", "GetHelloSpeaker",
};

}  // namespace

const char* const* RegisteredNativeNames(size_t& count) {
    count = sizeof(kNames) / sizeof(kNames[0]);
    return kNames;
}

bool RegisterPapyrus(VirtualMachine* vm) {
    vm->RegisterFunction(new NativeFunction0<StaticFunctionTag, bool>("ReloadConfig", kScript, ReloadConfig, vm));
    vm->RegisterFunction(new NativeFunction7<StaticFunctionTag, SInt32, BSFixedString, BSFixedString, Actor*, float,
                                             BSFixedString, BSFixedString, bool>("PlayVoiceFromSlot", kScript,
                                                                                 PlayVoiceFromSlot, vm));
    vm->RegisterFunction(new NativeFunction5<StaticFunctionTag, SInt32, BSFixedString, Actor*, float, BSFixedString,
                                             BSFixedString>("PlaySFX", kScript, PlaySFX, vm));
    vm->RegisterFunction(new NativeFunction5<StaticFunctionTag, SInt32, BSFixedString, Actor*, float, BSFixedString,
                                             BSFixedString>("PlayFile", kScript, PlayFile, vm));
    vm->RegisterFunction(new NativeFunction5<StaticFunctionTag, SInt32, BSFixedString, Actor*, float, BSFixedString,
                                             BSFixedString>("PlayFolder", kScript, PlayFolder, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, bool, SInt32>("IsHandlePlaying", kScript, IsHandlePlaying, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, bool, SInt32>("StopHandle", kScript, StopHandle, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, float, SInt32>("GetHandleDuration", kScript, GetHandleDuration, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, BSFixedString, SInt32>("GetHandlePath", kScript, GetHandlePath, vm));
    vm->RegisterFunction(new NativeFunction2<StaticFunctionTag, void, SInt32, float>("SetHandleVolume", kScript, SetHandleVolume, vm));
    vm->RegisterFunction(new NativeFunction2<StaticFunctionTag, void, BSFixedString, float>("SetGroupVolume", kScript, SetGroupVolume, vm));
    vm->RegisterFunction(new NativeFunction2<StaticFunctionTag, void, BSFixedString, float>("DuckGroup", kScript, DuckGroup, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, void, BSFixedString>("UnduckGroup", kScript, UnduckGroup, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, void, BSFixedString>("StopGroup", kScript, StopGroup, vm));
    vm->RegisterFunction(new NativeFunction0<StaticFunctionTag, void>("StopAllAudio", kScript, StopAllAudio, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, void, BSFixedString>("StopChannel", kScript, StopChannel, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, bool, BSFixedString>("FileExists", kScript, FileExists, vm));
    vm->RegisterFunction(new NativeFunction5<StaticFunctionTag, BSFixedString, BSFixedString, BSFixedString, float, float,
                                             float>("NearbyDiscoveryMarker", kScript, NearbyDiscoveryMarker, vm));
    vm->RegisterFunction(new NativeFunction2<StaticFunctionTag, BSFixedString, BSFixedString, BSFixedString>(
        "LookupAudioStem", kScript, LookupAudioStem, vm));
    vm->RegisterFunction(new NativeFunction0<StaticFunctionTag, bool>("IsGamePaused", kScript, IsGamePaused, vm));
    vm->RegisterFunction(new NativeFunction6<StaticFunctionTag, SInt32, Actor*, BSFixedString, float, BSFixedString,
                                             BSFixedString, bool>("PlayVoice", kScript, PlayVoice, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, BSFixedString, Actor*>("GetSlotForActor", kScript, GetSlotForActor, vm));
    vm->RegisterFunction(new NativeFunction5<StaticFunctionTag, SInt32, BSFixedString, Actor*, float, BSFixedString,
                                             BSFixedString>("PlayFileWithLipSync", kScript, PlayFileWithLipSync, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, bool, Actor*>("IsLipSyncActive", kScript, IsLipSyncActive, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, BSFixedString, SInt32>("GetHandleCaption", kScript, GetHandleCaption, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, void, bool>("SetCaptionsEnabled", kScript, SetCaptionsEnabled, vm));
    vm->RegisterFunction(new NativeFunction0<StaticFunctionTag, bool>("AreCaptionsEnabled", kScript, AreCaptionsEnabled, vm));
    vm->RegisterFunction(new NativeFunction2<StaticFunctionTag, bool, SInt32, Actor*>("TrackPlayerHead", kScript, TrackPlayerHead, vm));
    vm->RegisterFunction(new NativeFunction5<StaticFunctionTag, SInt32, BSFixedString, Actor*, float, BSFixedString,
                                             BSFixedString>("PlayFolderWithLipSync", kScript, PlayFolderWithLipSync, vm));
    vm->RegisterFunction(new NativeFunction0<StaticFunctionTag, SInt32>("TakeHelloResponse", kScript, TakeHelloResponse, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, bool, SInt32>("TrackHelloSpeaker", kScript, TrackHelloSpeaker, vm));
    vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, void, bool>("SetAmbientHeadTracking", kScript, SetAmbientHeadTracking, vm));
    vm->RegisterFunction(new NativeFunction0<StaticFunctionTag, SInt32>("GetHelloRequiredQuest", kScript, GetHelloRequiredQuest, vm));
    vm->RegisterFunction(new NativeFunction0<StaticFunctionTag, Actor*>("GetHelloSpeaker", kScript, GetHelloSpeaker, vm));

    // Mesma prática do F4SE: as funções são seguras entre threads e não precisam
    // esperar o quadro; leitura de arquivo fica fora da thread principal.
    size_t n = 0;
    const char* const* names = RegisteredNativeNames(n);
    for (size_t i = 0; i < n; ++i) vm->SetFunctionFlags(kScript, names[i], IFunction::kFunctionFlag_NoWait);
    AH_INFO("papyrus: %zu funções nativas registradas em %s", n, kScript);
    return true;
}

}  // namespace ah::f4se
