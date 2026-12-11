#include "common/IPrefix.h"

#include "f4se/game_bridge.h"

#include "f4se/GameCamera.h"
#include "f4se/GameData.h"
#include "f4se/GameForms.h"
#include "f4se/GameHandle.h"
#include "f4se/GameMenus.h"
#include "f4se/GameReferences.h"
#include "f4se/GameSettings.h"
#include "f4se/PapyrusArgs.h"
#include "f4se/PapyrusEvents.h"
#include "f4se/ScaleformMovie.h"
#include "f4se/ScaleformValue.h"

#include <cstring>

#include "core/common.h"
#include "core/fo4og.h"
#include "f4se/runtime_image.h"

namespace ah::f4se {

// ================================================================== utilitários
uint32_t HandleFromActor(Actor* actor) {
    if (!actor) return 0;
    UInt32 handle = *g_invalidRefHandle;
    if (!CreateHandleByREFR(handle, actor)) return 0;
    if (handle == *g_invalidRefHandle) return 0;
    return handle;
}

Actor* ActorFromHandle(uint32_t handle) {
    if (!handle) return nullptr;
    NiPointer<TESObjectREFR> ref;
    UInt32 h = handle;
    if (!LookupREFRByHandle(h, ref) || !ref) return nullptr;
    if (ref->formType != kFormType_ACHR) return nullptr;
    // A referência continua viva no gerenciador de handles; o Papyrus a retém ao recebê-la.
    return static_cast<Actor*>(static_cast<TESObjectREFR*>(ref));
}

uint32_t FormIdOf(Actor* actor) { return actor ? actor->formID : 0; }

uint32_t ResolveFormKey(const std::string& key) {
    const size_t slash = key.find('/');
    if (slash == std::string::npos || !*g_dataHandler) return 0;
    const std::string plugin = key.substr(0, slash);
    const unsigned long local = std::strtoul(key.c_str() + slash + 1, nullptr, 10);
    DataHandler* dh = *g_dataHandler;
    const UInt16 light = dh->GetLoadedLightModIndex(plugin.c_str());
    if (light != 0xFFFF) return 0xFE000000u | (static_cast<uint32_t>(light) << 12) | (local & 0xFFFu);
    const UInt8 full = dh->GetLoadedModIndex(plugin.c_str());
    if (full != 0xFF) return (static_cast<uint32_t>(full) << 24) | (local & 0xFFFFFFu);
    return 0;
}

std::string ReadGameLanguage() {
    Setting* s = GetINISetting("sLanguage:General");
    if (s && s->GetType() == Setting::kType_String && s->data.s) return s->data.s;
    return "en";
}

std::string DataFolderUtf8() {
    wchar_t exe[MAX_PATH * 2] = {};
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    if (!n || n >= MAX_PATH * 2) return {};
    std::wstring dir(exe, n);
    dir = dir.substr(0, dir.find_last_of(L"\\/")) + L"\\Data";
    const int len = WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), static_cast<int>(dir.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), static_cast<int>(dir.size()), &out[0], len, nullptr, nullptr);
    return out;
}

// ================================================================== jogo
namespace {

void FillSample(TESObjectREFR* ref, ActorSample& s) {
    if (!ref || (ref->flags & TESForm::kFlag_IsDeleted)) return;
    s.exists = true;
    s.isActor = ref->formType == kFormType_ACHR;
    s.isPlayer = ref == *g_player;
    if (s.isActor) s.talking = ActorIsTalking(static_cast<Actor*>(ref), s.talkingKnown);
    s.has3D = ref->GetObjectRootNode() != nullptr;
    s.x = ref->pos.x;
    s.y = ref->pos.y;
    s.z = ref->pos.z;
    if (TESObjectCELL* cell = ref->parentCell) {
        s.cellId = cell->formID;
        s.interior = (cell->flags & TESObjectCELL::kFlag_IsInterior) != 0;
        // TESWorldSpace só é declarado (incompleto) no F4SE 0.6.23: compara a identidade do ponteiro.
        s.worldspaceKey = reinterpret_cast<uint64_t>(cell->worldSpace);
    }
    const char* name = CALL_MEMBER_FN(ref, GetReferenceName)();
    if (name) s.displayName = name;
}

}  // namespace

GameSnapshot GameBridge::SampleGame() {
    GameSnapshot g;
    UI* ui = *g_ui;
    if (ui) {
        g.paused = ui->numPauseGame > 0;
        static BSFixedString dialogue("DialogueMenu");
        g.dialogueMenuOpen = ui->IsMenuOpen(dialogue);
    }
    if (PlayerCharacter* player = *g_player) FillSample(player, g.player);
    g.cameraAllowsHeadTracking = false;
    if (PlayerCamera* cam = *g_playerCamera) {
        const SInt32 id = cam->GetCameraStateId(cam->cameraState);
        g.cameraAllowsHeadTracking =
            id == PlayerCamera::kCameraState_ThirdPerson1 || id == PlayerCamera::kCameraState_ThirdPerson2;
    }
    return g;
}

ActorSample GameBridge::SampleActor(uint32_t refHandle) {
    ActorSample s;
    NiPointer<TESObjectREFR> ref;
    UInt32 h = refHandle;
    if (refHandle && LookupREFRByHandle(h, ref) && ref) FillSample(static_cast<TESObjectREFR*>(ref), s);
    return s;
}

// ================================================================== HUD
namespace {

struct Fields {
    GFxValue clip, text, speaker;
    bool hasSpeaker = false;
};

bool Locate(Fields& f, std::string& err) {
    UI* ui = *g_ui;
    if (!ui) {
        err = "UI ainda não criada";
        return false;
    }
    static BSFixedString hudName("HUDMenu");
    IMenu* hud = ui->GetMenu(hudName);
    if (!hud || !hud->movie || !hud->movie->movieRoot) {
        err = "HUDMenu não carregado";
        return false;
    }
    GFxMovieRoot* root = hud->movie->movieRoot;
    if (!root->GetVariable(&f.clip, "root.BottomCenterGroup_mc.SubtitleText_mc") || !f.clip.IsDisplayObject()) {
        err = "root.BottomCenterGroup_mc.SubtitleText_mc ausente ou não é DisplayObject (HUD modificado?)";
        return false;
    }
    GFxValue probe;
    if (!f.clip.GetMember("SubtitleText_tf", &f.text) || !f.text.IsDisplayObject() ||
        !f.text.GetMember("text", &probe) || !probe.IsString()) {
        err = "SubtitleText_tf ausente ou não é campo de texto";
        return false;
    }
    GFxValue probe2;
    f.hasSpeaker = f.clip.GetMember("SpeakerName_tf", &f.speaker) && f.speaker.IsDisplayObject() &&
                   f.speaker.GetMember("text", &probe2) && probe2.IsString();
    return true;
}

std::string GetString(GFxValue& obj, const char* member) {
    GFxValue v;
    if (obj.GetMember(member, &v) && v.IsString() && v.GetString()) return v.GetString();
    return {};
}

bool GetBool(GFxValue& obj, const char* member, bool fallback) {
    GFxValue v;
    return (obj.GetMember(member, &v) && v.IsBool()) ? v.GetBool() : fallback;
}

double GetNumber(GFxValue& obj, const char* member, double fallback) {
    GFxValue v;
    if (!obj.GetMember(member, &v)) return fallback;
    if (v.GetType() == GFxValue::kType_Number) return v.GetNumber();
    if (v.GetType() == GFxValue::kType_Int) return v.GetInt();
    if (v.GetType() == GFxValue::kType_UInt) return v.GetUInt();
    return fallback;
}

void SetString(GFxValue& obj, const char* member, const std::string& s) {
    GFxValue v(s.c_str());
    obj.SetMember(member, &v);
}

void SetBool(GFxValue& obj, const char* member, bool b) {
    GFxValue v(b);
    obj.SetMember(member, &v);
}

void SetNumber(GFxValue& obj, const char* member, double d) {
    GFxValue v(d);
    obj.SetMember(member, &v);
}

}  // namespace

bool VanillaSubtitleField::Read(HudState& out) {
    Fields f;
    if (!Locate(f, lastError_)) return false;
    out.text = GetString(f.text, "text");
    out.textVisible = GetBool(f.text, "visible", false);
    out.clipVisible = GetBool(f.clip, "visible", false);
    out.clipAlpha = GetNumber(f.clip, "alpha", 0.0);
    if (f.hasSpeaker) {
        out.speaker = GetString(f.speaker, "text");
        out.speakerVisible = GetBool(f.speaker, "visible", false);
    }
    return true;
}

bool VanillaSubtitleField::Show(const std::string& text, const std::string& speaker) {
    Fields f;
    if (!Locate(f, lastError_)) return false;
    // A primeira tentativa só com texto ficava invisível: liga os dois campos,
    // o clipe e põe a opacidade do clipe em 1 (comportamento confirmado em jogo).
    SetString(f.text, "text", text);
    SetBool(f.text, "visible", true);
    if (f.hasSpeaker) {
        SetString(f.speaker, "text", speaker);
        SetBool(f.speaker, "visible", true);
    }
    SetBool(f.clip, "visible", true);
    SetNumber(f.clip, "alpha", 1.0);
    return true;
}

bool VanillaSubtitleField::Restore(const HudState& s) {
    Fields f;
    if (!Locate(f, lastError_)) return false;
    SetString(f.text, "text", s.text);
    SetBool(f.text, "visible", s.textVisible);
    if (f.hasSpeaker) {
        SetString(f.speaker, "text", s.speaker);
        SetBool(f.speaker, "visible", s.speakerVisible);
    }
    SetBool(f.clip, "visible", s.clipVisible);
    SetNumber(f.clip, "alpha", s.clipAlpha);
    return true;
}

// ================================================================== diálogo
bool ActorIsTalking(Actor* actor, bool& known) {
    known = false;
    if (!actor || !Caps().face.ok) return false;
    const uintptr_t vtbl = ReadField(actor, 0);
    if (!Image().InImage(vtbl)) return false;
    using IsTalkingFn = bool (*)(Actor*);
    const auto fn = ReadField<IsTalkingFn>(reinterpret_cast<void*>(vtbl), fo4og::kActorIsTalkingVtblOffset);
    if (!Image().InImage(reinterpret_cast<uintptr_t>(fn))) return false;
    known = true;
    return fn(actor);
}

bool ActorInVanillaDialogue(Actor* actor) {
    if (!actor) return false;
    UI* ui = *g_ui;
    static BSFixedString dialogue("DialogueMenu");
    if (ui && ui->IsMenuOpen(dialogue)) return true;
    bool known = false;
    if (ActorIsTalking(actor, known)) return true;
    // Sinal conservador adicional; sozinho não equivale a IsInDialogueWithPlayer.
    if (Caps().face.ok && (ReadField<uint8_t>(actor, fo4og::kActorDialogueFlags) & fo4og::kActorDialogueBit)) return true;
    return false;
}

}  // namespace ah::f4se
