# AudioHead

Plugin F4SE de áudio para **Fallout 4 1.10.163 (Old Gen)**. Outros mods usam
pelo script Papyrus `AudioHead` para tocar falas e sons próprios com legenda,
lip sync e o olhar do jogador.

Inspirado no [**Audio Util**](https://www.nexusmods.com/skyrimspecialedition/mods/186249) do Skyrim e no
[**Smooth Headtracking**](https://www.nexusmods.com/fallout4/mods/107784) do Fallout 4 (veja [Créditos](#créditos)).

> Versão de teste (1.1.1).

## Recursos

- Toca WAV e FUZ direto da pasta `Data`, sem precisar de Sound Descriptor
- Legenda na HUD vanilla
- Lip sync visível no rosto do ator, a partir do `.lip`
- Vozes por slot/categoria com sorteio, grupos de volume e ducking
- Reações a saudações (Hello) de NPCs
- Olhar do jogador em 3ª pessoa: cabeça, pescoço e tronco seguem o alvo ou a câmera, até quase por cima do ombro
- Configuração em TOML, recarregável em jogo

## Requisitos

- Fallout 4 **1.10.163**
- [F4SE](https://f4se.silverlock.org/) **0.6.23**

## Instalação

Instale o ZIP pelo MO2 (ou Vortex). Não tem ESP.

```
F4SE\Plugins\AudioHead.dll
F4SE\Plugins\AudioHead\AudioHead.toml
F4SE\Plugins\AudioHead\HelloCatalog.toml
Scripts\AudioHead.pex
```

Log em `Documents\My Games\Fallout4\F4SE\AudioHead.log`.

## Uso

```papyrus
; fala do jogador com legenda e lip sync
int h = AudioHead.PlayFileWithLipSync("Sound\\Voice\\MeuMod\\Player\\ola.fuz", Game.GetPlayer(), 1.0, "voice", "player")

; o jogador olha para um NPC enquanto fala
AudioHead.TrackPlayerHead(h, akNPC)
```

Referência completa da API: [`docs/API.md`](docs/API.md).

## Créditos

- **crajj**, criador do [Audio Util](https://www.nexusmods.com/skyrimspecialedition/mods/186249) para Skyrim, que mostrou como um framework de falas próprias em WAV/FUZ pode facilitar a vida de quem faz mods de voz.
- **Kechu1**, criador do [Smooth Headtracking](https://www.nexusmods.com/fallout4/mods/107784) para Fallout 4, a referência de como o olhar do jogador seguindo a câmera deve parecer natural.
- **ianpatt e equipe do F4SE**, pelo Fallout 4 Script Extender.

Obrigado ao crajj e ao Kechu1 por criarem e compartilharem esses mods. Este projeto não usa código nem arquivos deles; foi só a inspiração.
