# Testes no jogo — AudioHead 1.1.1

Nada desta lista foi executado ainda: a coluna "esperado" é o comportamento
projetado. Preencha "observado" e devolva `AudioHead.log` e `Papyrus.0.log`.

## Preparação

1. Perfil de teste no MO2: F4SE 0.6.23, `AudioHead-1.1.1.zip` e, abaixo
   dele, `AudioHead-Testes-1.1.1.zip` (perfil de teste com `log level = debug`).
2. Instale também a pasta de diagnóstico do projeto em `Sound\FX\AudioHead\`
   (CurveDiagnostic, FuzDiagnostic, LipDiagnostic, ModifierDiagnostic,
   Tom3Diagnostic, CaptionDiagnostic).
3. `Fallout4Custom.ini`: `[Papyrus] bEnableLogging=1 bEnableTrace=1`.
4. `AudioHeadTest.pex` vem do CK (`set FO4_PATH=...` antes do `build.bat`).
5. Console: `cgf "AudioHeadTest.T01_Caption"` etc.; `cgf "AudioHeadTest.StopAll"`.
6. Teste no jogador (00000014) e na **referência** da Piper (00002F1F), não no NPC base.

## L — Carregamento (AudioHead.log)

| # | esperado | observado |
|---|---|---|
| L1 | `papyrus: 34 funções nativas registradas`, `xaudio2: motor 2.9 pronto` | |
| L2 | seis linhas `runtime: ... assinaturas conferem` (FaceGen, LIP v1 fala, modificadores, TOM3, Hello, headtracking) | |
| L3 | `SHA-256 do executável = imagem observada` | |
| L4 | após o carregamento de dados: `tabela de fala em 0x58D5640: 4644 floats ...`, `tabela de modificadores em 0x58D9ED0: 1836 floats ...`, `LIP v1 ativo (modificadores ativos), TOM3 ativo` | |
| L5 | `hello: captura em ShowSubtitle instalada`, `olhar: update do PlayerCharacter instalado` | |
| L6 | carregar pelo CK ou outro runtime: `plugin recusado: ...` | |

## F — Lip sync visível

Para cada linha, observe a boca e compare o tempo da curva com o áudio. No log
(debug) aparecem aquisição (`lip: ... solta (...)`, `pesos restaurados`) e o
caminho escolhido.

| # | comando | esperado | observado |
|---|---|---|---|
| F1 | `T15_Diagnostics` (Piper): 1º arquivo, WAV sem LIP | mandíbula acompanha a amplitude (aproximação) | |
| F2 | 2º, WAV + LIP v1 (CurveDiagnostic) | boca segue as curvas; tempo bate com o áudio | |
| F3 | 3º, FUZ LIP v1 (xWMA) | igual ao F2 | |
| F4 | 4º, FUZ TOM3 | movimento da mandíbula (peso 2) | |
| F5 | 5º, FUZ modificadores | **sobrancelhas** se movem (modificadores 2 e 3), sem boca | |
| F6 | `T16_PlayerLip` em 3ª pessoa | `IsLipSyncActive=True` durante a fala | |
| F7 | `T11_Interrupt` | para no meio: rosto volta ao neutro; `lip=False` | |
| F8 | `T10_Spatial` e a Piper corre para longe / sai da área | voz e rosto soltam quando o 3D sai; sem rosto travado ao voltar | |
| F9 | durante F2, abrir o Pip-Boy (pausa) | rosto devolvido na pausa; volta a animar ao retomar | |
| F10 | durante F2, carregar um save | rosto devolvido; nada fica preso após a carga | |
| F11 | durante F2, falar com a Piper (diálogo vanilla) | o diálogo do jogo assume a boca; nossa fala segue só em áudio | |

## A — Áudio, legenda e API

| # | comando | esperado | observado |
|---|---|---|---|
| A1 | `T01_Caption` | legenda "Área limpa. Ação concluída, coração tranquilo." no campo vanilla (jogo em pt), some ao fim | |
| A2 | `T06_Folder` | 4 arquivos `alt1..4` diferentes, nunca `Sub\` | |
| A3 | `T07_SlotAndSfx` | slot `player`, `linha1/2`, beep | |
| A4 | `T08_Channel` | `a ativo=False b ativo=True` | |
| A5 | `T09_Groups` | duck 0,2, volume 0,5, parada | |
| A6 | `T10_Spatial` | atenuação 128→2048; pausa congela; porta para interior sem a Piper encerra | |
| A7 | `T12_Paths` | `0 0 0`, `existe=True` | |
| A8 | `T14_Maps` | `stem=Starlight Drive-In`, `marker=Sanctuary` | |
| C1 | `T10_Spatial` + NPC falando por cima | a legenda do NPC assume; a nossa cede sem apagar e não volta a disputar | |
| C2 | DialogueMenu durante T10 | nossa legenda sai e volta ao fechar | |

## H — Hello e olhar (compatibilidade com o Living Player)

| # | passo | esperado | observado |
|---|---|---|---|
| H1 | `T17_HelloWatch` e passe perto de NPCs que cumprimentam (ex.: Diamond City) | para INFO do catálogo: **uma** notificação `reacao N de <ator> quest=...` por fala; nada para falas fora do catálogo | |
| H2 | mesma fala repetida em seguida | sem reação dupla | |
| H3 | `T13_HeadTrack` em 3ª pessoa | log `olhar: convenção de matrizes calibrada no jogo (linhas)`; o jogador vira cabeça, pescoço e um pouco do tronco para a Piper (até ~110°), inclinando para a altura do rosto dela; a cabeça chega antes do tronco; volta suave ao fim. Se virar para o lado oposto: `invert_yaw = true` | |
| H4 | durante H3: afastar > 1024 / entrar em diálogo / 1ª pessoa / pausa | solta e volta gradualmente | |
| H5 | `T18_AmbientOn` e deixe um NPC fora do catálogo falar perto | o jogador olha durante a fala, sem `TakeHelloResponse` | |
| H6 | consumidor guardando a arma (regra do Living Player) | o próprio consumidor liga/desliga o ambiente; o plugin só segue | |
| H7 | carregar save durante H3 | olhar solta imediatamente | |
| H9 | `follow_camera = true`, gire a câmera devagar em volta do jogador parado | segue a direção da câmera até quase por cima do ombro, sem degraus; de frente para o rosto olha para a câmera; atrás/de lado além de ~120° volta ao neutro; sem tremor parado | |
| H10 | sacar a arma durante H3/H9 | coluna e peito voltam ao lugar (mira não desvia); cabeça e pescoço seguem até ~50° em H3; em H9 solta (padrão) | |
| H11 | andar/correr com H9 | sem tranco ao virar o personagem; no log não aparece `nenhuma convenção ... conferiu` | |
| H12 | `follow_camera = true`, abrir o LooksMenu (espelho ou `slm player`) e girar a câmera | log `olhar: pausado enquanto LooksMenu estiver aberto`; a cabeça fica reta e não segue a câmera; ao fechar, `olhar: retomado` e volta a seguir | |
| H13 | ScreenArcherMenu aberto posando | cabeça parada na pose; nada de giro | |
| H8 | com Smooth HeadTracking ativo | sem tremor nem briga: a correção soma à pose dele; o log debug registra quando a pose foi alterada por outro escritor | |
