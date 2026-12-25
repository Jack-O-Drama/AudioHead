# API Papyrus — `AudioHead` (FO4 OG)

34 funções, assinaturas em `papyrus/AudioHead.psc`. Todas são
`global native`. Os recursos opcionais (lip sync, Hello, olhar) só ligam se as
assinaturas de bytes do runtime 1.10.163 conferirem; quando desligados, as
funções continuam existindo e devolvem os valores "indisponível" abaixo. O motivo
fica em `Documents\My Games\Fallout4\F4SE\AudioHead.log`.

## Reprodução — handle > 0, ou 0 em falha

| função | o que faz |
|---|---|
| `PlayFile(path, akFollow, volume = 1.0, asGroup = "", channel = "")` | toca um `.wav`/`.fuz` relativo a Data. Sem animação. |
| `PlayFileWithLipSync(...)` | idem, pedindo animação facial em `akFollow`. |
| `PlayFolder(folder, ...)` / `PlayFolderWithLipSync(...)` | sorteia um WAV/FUZ direto na pasta (sem recursão), sem reposição, sem repetir o último ao reiniciar a rodada. |
| `PlayVoiceFromSlot(slot, category, akFollow, ..., blockLipSync = false)` | pasta = `[slots] slot` + `\category` (subpasta direta). Anima, salvo `blockLipSync`. |
| `PlayVoice(akActor, category, ...)` | `PlayVoiceFromSlot(GetSlotForActor(akActor), category, akActor, ...)`. |
| `PlaySFX(sfxName, akFollow, volume = 1.0, asGroup = "sfx", channel = "")` | `PlayVoiceFromSlot("SFX0", sfxName, ...)`, sem animação. |

Falha (0): caminho absoluto/`..`/inválido, extensão diferente de .wav/.fuz,
arquivo ausente, truncado ou fora do formato, volume NaN, slot/categoria
inexistente, ator inválido, XAudio2 indisponível.

* `akFollow = None`: som sem ator. Com ator: atenuação até o jogador (cheio até
  128 unidades, zero em 2048); a voz termina se a referência ou o 3D sumirem ou a
  célula interior ficar inacessível.
* `channel` não vazio: encerra a voz anterior do mesmo canal (depois de a nova ser criada).
* Ganho = volume × `[groups]` × `SetGroupVolume` × `DuckGroup` × atenuação.
* Legenda: `fala.toml` ao lado do áudio (`pt = "..."`, `en = "..."`), resolvida no
  início: idioma completo → base → `en`.

### Lip sync (com animação pedida e ator)

| fonte | animação |
|---|---|
| FUZ/WAV com LIP v1 (denso ou comprimido, formato 13) | conversão pelas **tabelas do próprio jogo** conforme o PoseSet do rosto (43 canais de fala + 8 primeiros modificadores) |
| FUZ/WAV com TOM3 | pesos 0–52 diretos; 53 neutro |
| WAV PCM sem curva utilizável | JawOpen (morph 2) por envelope RMS suavizado — **aproximação** |
| FUZ xWMA sem curva utilizável | só áudio |

Sincronia pelo cursor de amostras do XAudio2. Só adquire um morph quando a
contribuição passa de 0,015 e o valor atual está em [0, 0,02]; cede o morph se
outro escritor o alterar; devolve a base ao terminar, parar, trocar de canal,
pausar, entrar em diálogo vanilla, trocar/descarregar o rosto ou recarregar.

## Handles

| função | retorno |
|---|---|
| `IsHandlePlaying(h)` | true enquanto a voz existe (inclusive pausada pelo jogo) |
| `StopHandle(h)` | true se parou; false para 0, negativo, inexistente ou já terminado |
| `GetHandleDuration(h)` | segundos (0.0 se desconhecido); vale também depois do fim (últimos 256) |
| `GetHandlePath(h)` / `GetHandleCaption(h)` | texto ou "" |
| `SetHandleVolume(h, v)` | — |

## Grupos, canais, geral

`SetGroupVolume(g, v)`, `DuckGroup(g, factor = 0.0)`, `UnduckGroup(g)`,
`StopGroup(g)`, `StopChannel(c)`, `StopAllAudio()`, `FileExists(path)` (só
arquivos sob Data), `IsGamePaused()`, `ReloadConfig()` (false = config inválida,
a anterior continua), `GetSlotForActor(akActor)` ("" sem slot),
`SetCaptionsEnabled(b)` / `AreCaptionsEnabled()` (campo do HUD; a legenda via
`GetHandleCaption` continua).

`IsLipSyncActive(akActor)`: true só quando o AudioHead possui de fato algum peso
facial do ator. Sempre false com o FaceGen desativado.

## Extensões (Living Player e outros consumidores)

| função | retorno |
|---|---|
| `LookupAudioStem(mapPath, aliasKey)` | nome base do arquivo ou "" |
| `NearbyDiscoveryMarker(mapPath, scope, x, y, z)` | chave do marcador inequívoco ou "" |
| `TakeHelloResponse()` | código 1–14 de um INFO do catálogo, consumido uma vez; 0 se nada pronto **ou captura desativada** |
| `GetHelloSpeaker()` | falante da última reação consumida; None se nenhuma |
| `GetHelloRequiredQuest()` | FormID da quest da última reação consumida, 0 se a entrada não tem quest, **-1 sem registro** |
| `TrackPlayerHead(h, alvo)` | true = pedido aceito; false se o olhar estiver desativado, `h` não tocar ou alvo None. `h = 0` libera (true) |
| `TrackHelloSpeaker(h)` | idem com o falante da reação consumida; false sem reação |
| `SetAmbientHeadTracking(b)` | começa desligado; ligado, o jogador olha para um falante vanilla detectado durante a fala, mesmo sem resposta |

Hello: a captura observa ShowSubtitle. Uma fala de INFO catalogado vira resposta
pronta após 125 ms sem nova fala; a pronta vale 2 s; o candidato, 15 s;
duplicatas não reagem duas vezes; INFO desconhecido nunca vira resposta. Falante
válido: ACHR com 3D, na célula do jogador, até 420 unidades, não o jogador.
Pausa, diálogo e recarga limpam os candidatos.

Olhar (AudioHead): em 3ª pessoa o giro é distribuído pela coluna (SPINE2),
peito, pescoço e cabeça, até ~110° no total (quase por cima do ombro), com
inclinação para cima/baixo também para alvos explícitos. Cada osso tem a sua
mola amortecida: a cabeça chega primeiro e o tronco acompanha com atraso
(`body_lag`); ao soltar, tudo volta gradualmente ao neutro (só a 1ª pessoa e a
recarga zeram na hora). Com arma em punho só pescoço e cabeça giram (até
`max_yaw_weapon`) para não desviar a mira. Para em pausa, DialogueMenu, perda de
alvo, nos menus de `pause_menus` (padrão: LooksMenu e ScreenArcherMenu, com a cabeça reta na hora), outra célula, fora de alcance ou recarga. Sem pedido de fala,
`follow_camera` segue a direção da câmera e olha para ela quando está de frente
para o rosto; essa regra respeita `follow_with_weapon_drawn` e
`follow_in_combat`. Não sobrescreve a pose de outros escritores (ex.: Smooth
HeadTracking): a correção é composta sobre a pose do quadro e cada osso só é
desfeito se ainda tiver a rotação aplicada.

## Exemplos

```papyrus
; fala do jogador com legenda e lip sync, num canal (a nova substitui a anterior)
int h = AudioHead.PlayFileWithLipSync("Sound\\Voice\\MeuMod\\Player\\ola.fuz", Game.GetPlayer(), 1.0, "voice", "player")
If h == 0
    Debug.Trace("MeuMod: fala não tocou (ver AudioHead.log)")
ElseIf !AudioHead.IsLipSyncActive(Game.GetPlayer())
    ; normal no início (adquire no tick seguinte) ou se o lip estiver desativado neste runtime
EndIf

; sorteio por slot/categoria, abaixando a música enquanto fala
AudioHead.DuckGroup("music", 0.3)
int v = AudioHead.PlayVoice(Game.GetPlayer(), "Combat")
Utility.Wait(AudioHead.GetHandleDuration(v))
AudioHead.UnduckGroup("music")

; reação a um Hello do catálogo (o consumidor escolhe o áudio)
int code = AudioHead.TakeHelloResponse()
If code > 0
    Actor npc = AudioHead.GetHelloSpeaker()
    int quest = AudioHead.GetHelloRequiredQuest()   ; 0 = sem condição, -1 = sem registro
    int r = AudioHead.PlayVoice(Game.GetPlayer(), "Hello" + code)
    AudioHead.TrackHelloSpeaker(r)                  ; false se o olhar estiver desativado
EndIf
```
