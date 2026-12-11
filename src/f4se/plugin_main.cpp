// Ponto de entrada F4SE do AudioHead (Fallout 4 1.10.163, F4SE 0.6.23).
#include "common/IPrefix.h"

#include "f4se/GameEvents.h"
#include "f4se/GameMenus.h"
#include "f4se/GameThreads.h"
#include "f4se/PluginAPI.h"
#include "f4se_common/f4se_version.h"

#include <objbase.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include "core/compat.h"
#include "core/engine.h"
#include "f4se/face_gen.h"
#include "f4se/game_bridge.h"
#include "f4se/hooks.h"
#include "f4se/runtime_image.h"
#include "f4se/log_win.h"
#include "f4se/plugin_state.h"
#include "win/xaudio2_backend.h"

#ifndef AUDIOHEAD_VERSION_STRING
#define AUDIOHEAD_VERSION_STRING "dev"
#endif
#ifndef AUDIOHEAD_VERSION_PACKED
#define AUDIOHEAD_VERSION_PACKED 1
#endif

namespace ah::f4se {

namespace {

PluginHandle g_handle = kPluginHandle_Invalid;
F4SEMessagingInterface* g_messaging = nullptr;
F4SEPapyrusInterface* g_papyrus = nullptr;
F4SETaskInterface* g_tasks = nullptr;
F4SESerializationInterface* g_serialization = nullptr;

std::unique_ptr<IFileSystem> g_fs;
std::unique_ptr<win::XAudio2Backend> g_audio;
GameBridge g_game;
VanillaSubtitleField g_hud;
FaceGenMorphs g_face;
std::unique_ptr<Engine> g_engine;

std::atomic<bool> g_gameReady{false};
std::atomic<bool> g_tickQueued{false};
std::atomic<bool> g_busy{false};
std::atomic<bool> g_menuSinkRegistered{false};

// ------------------------------------------------------------------ tarefa de UI
class TickTask final : public ITaskDelegate {
public:
    void Run() override {
        if (g_engine && g_gameReady.load()) g_busy.store(g_engine->Tick());
        g_tickQueued.store(false);
    }
};

// Thread própria: inicializa XAudio2 com COM e agenda um tick por vez na fila de UI.
// Nunca toca em objetos do jogo diretamente.
void SchedulerThread() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    LogImageHash();
    if (!g_audio->Initialize()) AH_ERROR("xaudio2: %s", g_audio->LastError().c_str());
    else AH_INFO("xaudio2: motor 2.9 pronto");
    for (;;) {
        const bool busy = g_busy.load();
        std::this_thread::sleep_for(std::chrono::milliseconds(busy ? 16 : 100));
        if (g_audio->NeedsReinit()) {
            AH_WARN("xaudio2: dispositivo perdido; reiniciando o motor");
            if (g_engine) g_engine->StopAllAudio();
            if (!g_audio->Initialize()) AH_ERROR("xaudio2: %s", g_audio->LastError().c_str());
        }
        if (!g_gameReady.load() || !g_tasks) continue;
        bool expected = false;
        if (g_tickQueued.compare_exchange_strong(expected, true)) g_tasks->AddUITask(new TickTask());
    }
}

// ------------------------------------------------------------------ eventos
class MenuSink final : public BSTEventSink<MenuOpenCloseEvent> {
public:
    EventResult ReceiveEvent(MenuOpenCloseEvent* evn, void*) override {
        if (evn && g_engine) {
            const char* name = evn->menuName.c_str();
            if (name) g_engine->OnMenuChange(name, evn->isOpen);
        }
        return kEvent_Continue;
    }
};
MenuSink g_menuSink;

void RegisterMenuSink() {
    if (g_menuSinkRegistered.load() || !*g_ui) return;
    (*g_ui)->menuOpenCloseEventSource.AddEventSink(&g_menuSink);
    g_menuSinkRegistered.store(true);
    AH_INFO("eventos: menus observados (MainMenu limpa o estado)");
}

void OnF4SEMessage(F4SEMessagingInterface::Message* msg) {
    if (!msg || !g_engine) return;
    switch (msg->type) {
        case F4SEMessagingInterface::kMessage_GameDataReady:
            if (msg->data) {
                g_engine->SetGameLanguage(ReadGameLanguage());
                {
                    // Tabelas de conversão do próprio jogo, já inicializadas a esta altura.
                    Engine::LipCapabilities caps;
                    LipConversionTables tables = LoadLipTablesFromImage();
                    caps.v1 = tables.speechValid;
                    caps.tom3 = Caps().tom3.ok;
                    g_engine->SetLipConversion(std::move(tables), caps);
                }
                g_engine->ReloadHelloCatalog();  // plugins carregados: resolve FormIDs
                RegisterMenuSink();
                g_gameReady.store(true);
            }
            break;
        case F4SEMessagingInterface::kMessage_GameLoaded:
            RegisterMenuSink();
            break;
        case F4SEMessagingInterface::kMessage_PreLoadGame:
            g_engine->ResetForLifecycle(Engine::ResetReason::PreLoadGame, true);
            break;
        case F4SEMessagingInterface::kMessage_NewGame:
            g_engine->ResetForLifecycle(Engine::ResetReason::NewGame, true);
            break;
        default:
            break;
    }
}

void OnRevert(const F4SESerializationInterface*) {
    // Nada é serializado: vozes e handles não vão para o save.
    if (g_engine) g_engine->ResetForLifecycle(Engine::ResetReason::VmRevert, true);
}

bool OnPapyrusRegister(VirtualMachine* vm) { return RegisterPapyrus(vm); }

}  // namespace

Engine* GetEngine() { return g_engine.get(); }

}  // namespace ah::f4se

using namespace ah::f4se;

extern "C" {

__declspec(dllexport) bool F4SEPlugin_Query(const F4SEInterface* f4se, PluginInfo* info) {
    OpenLog();
    AH_INFO("AudioHead %s — consulta", AUDIOHEAD_VERSION_STRING);
    info->infoVersion = PluginInfo::kInfoVersion;
    info->name = "AudioHead";
    info->version = AUDIOHEAD_VERSION_PACKED;
    const auto compat = ah::CheckCompatibility(f4se->isEditor != 0, f4se->runtimeVersion, f4se->f4seVersion);
    if (!compat.ok) {
        AH_ERROR("plugin recusado: %s (runtime %08X, F4SE %08X)", compat.reason.c_str(), f4se->runtimeVersion,
                 f4se->f4seVersion);
        return false;
    }
    g_handle = f4se->GetPluginHandle();
    g_messaging = static_cast<F4SEMessagingInterface*>(f4se->QueryInterface(kInterface_Messaging));
    g_papyrus = static_cast<F4SEPapyrusInterface*>(f4se->QueryInterface(kInterface_Papyrus));
    g_tasks = static_cast<F4SETaskInterface*>(f4se->QueryInterface(kInterface_Task));
    g_serialization = static_cast<F4SESerializationInterface*>(f4se->QueryInterface(kInterface_Serialization));
    if (!g_messaging || !g_papyrus || !g_tasks || !g_serialization) {
        AH_ERROR("plugin recusado: interface F4SE ausente (mensagens/papyrus/tarefas/serialização)");
        return false;
    }
    if (g_tasks->interfaceVersion < 2) {
        AH_ERROR("plugin recusado: interface de tarefas sem AddUITask");
        return false;
    }
    return true;
}

__declspec(dllexport) bool F4SEPlugin_Load(const F4SEInterface*) {
    using namespace ah;
    const std::string data = DataFolderUtf8();
    if (data.empty()) {
        AH_ERROR("não foi possível localizar a pasta Data");
        return false;
    }
    if (!InitImage()) {
        AH_ERROR("não foi possível ler a imagem do executável");
        return false;
    }
    VerifyAllCapabilities();
    g_fs = MakeStdFileSystem(data);
    g_audio = std::make_unique<win::XAudio2Backend>();
    EngineDeps deps;
    deps.fs = g_fs.get();
    deps.audio = g_audio.get();
    deps.game = &g_game;
    deps.hud = &g_hud;
    deps.face = &g_face;
    deps.head = &PlayerHeadYaw::Get();
    deps.resolveFormKey = &ResolveFormKey;
    g_engine = std::make_unique<Engine>(deps);
    if (!g_engine->ReloadConfig()) AH_WARN("sem AudioHead.toml válido: PlayFile/PlayFolder funcionam, slots não");
    if (!g_face.Available()) AH_WARN("lip sync facial: %s; áudio e legenda seguem", g_face.UnavailableReason().c_str());
    std::string why;
    if (InstallHelloHook(why)) {
        g_engine->SetHelloCaptureAvailable(true);
        AH_INFO("hello: captura em ShowSubtitle instalada");
    } else {
        AH_WARN("hello: captura DESATIVADA (%s); TakeHelloResponse devolve 0", why.c_str());
    }
    if (PlayerHeadYaw::Get().Install(why)) AH_INFO("olhar: update do PlayerCharacter instalado (inativo até um pedido)");
    else AH_WARN("olhar: DESATIVADO (%s); TrackPlayerHead devolve false", why.c_str());

    g_serialization->SetUniqueID(g_handle, 'AUFO');
    g_serialization->SetRevertCallback(g_handle, OnRevert);
    g_messaging->RegisterListener(g_handle, "F4SE", OnF4SEMessage);
    g_papyrus->Register(OnPapyrusRegister);
    std::thread(SchedulerThread).detach();
    AH_INFO("carregado; Data = %s", data.c_str());
    return true;
}

}  // extern "C"
