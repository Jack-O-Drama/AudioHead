// Implementações das interfaces do núcleo sobre o F4SE 0.6.23 / Fallout 4 1.10.163.
// Só usa endereços e layouts que o próprio F4SE 0.6.23 publica para este runtime.
#pragma once

#include "core/interfaces.h"

class Actor;
class TESObjectREFR;

namespace ah::f4se {

// --------------------------------------------------------------- utilitários (qualquer thread)
uint32_t HandleFromActor(Actor* actor);          // 0 se nulo/inválido
Actor* ActorFromHandle(uint32_t handle);         // nulo se não resolver (referência não retida)
uint32_t FormIdOf(Actor* actor);
uint32_t ResolveFormKey(const std::string& key);  // "Plugin.esm/decimal" -> FormID completo
std::string ReadGameLanguage();                  // sLanguage:General
std::string DataFolderUtf8();                    // <pasta do jogo>\Data

// --------------------------------------------------------------- jogo
class GameBridge final : public IGame {
public:
    GameSnapshot SampleGame() override;
    ActorSample SampleActor(uint32_t refHandle) override;
};

// --------------------------------------------------------------- HUD: campo vanilla
class VanillaSubtitleField final : public IHudSubtitle {
public:
    bool Read(HudState& out) override;
    bool Show(const std::string& text, const std::string& speaker) override;
    bool Restore(const HudState& saved) override;
    std::string LastError() const override { return lastError_; }

private:
    std::string lastError_;
};

// Chamada verificada ao IsTalking do ator (slot 0x270). false se não verificado.
bool ActorIsTalking(Actor* actor, bool& known);
// Diálogo vanilla dirigindo o ator: IsTalking, bit 3 de Actor+0x440 ou DialogueMenu.
bool ActorInVanillaDialogue(Actor* actor);

}  // namespace ah::f4se
