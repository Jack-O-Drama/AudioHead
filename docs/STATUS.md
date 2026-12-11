# Estado — AudioHead 1.1.0 — VERSÃO DE TESTE

Alvo: Windows x64, Fallout4.exe **1.10.163**, F4SE **0.6.23**, MO2.
Escopo: áudio, FUZ/WAV, seleção e slots, mapas, pausa, mixagem, legenda
vanilla, lip sync visível, Hello e olhar, em 34 funções Papyrus.

**Nada foi confirmado no jogo ainda.** Enquanto os testes de `TESTES_NO_JOGO.md`
não forem feitos com a DLL compilada pelo MSVC e o PEX pelo CK, os ZIPs são
versão de teste.

## 1. O que compilou

| parte | como | resultado |
|---|---|---|
| Núcleo portátil (`src/core`) | GCC 13.3, `-Wall -Wextra -Werror` | sem avisos |
| Núcleo + XAudio2 + testes | clang 22, alvo `x86_64-windows-gnu` (headers mingw-w64) | compila para Windows x64 (não executado) |
| Camada F4SE (`src/f4se`: entrada, Papyrus, ponte, HUD, **FaceGen**, **ganchos**) | checagem de tipos contra os headers reais do F4SE v0.6.23 + xse common `66149ee` + xbyak do F4SE | sem erros (mesmos três ajustes só da checagem: `STATIC_ASSERT`, template MSVC em `PapyrusArgs.h:483`, maiúsculas de `Windows.h`) |
| **`AudioHead.dll`** | — | **não gerada aqui** (sem MSVC/Windows SDK neste ambiente). `build.bat` gera no seu PC. |
| `AudioHead.pex` | gerador próprio (PEX 3.9 / jogo 2) | conferido só pelo leitor próprio; use o do CK (`set FO4_PATH`). |

## 2. O que passou localmente

**34 testes, 13 625 verificações, 0 falhas** com ASan+UBSan (com as amostras do
usuário); ThreadSanitizer limpo no teste de concorrência. Novos nesta versão:

* **Assinaturas FO4 OG**: imagem falsa com os bytes da evidência habilita as seis
  capacidades; os alvos RIP-relativos dos próprios bytes dão exatamente
  0x58D5640 (fala), 0x58D9ED0 (modificadores) e 0x1D74D0 (conversor); qualquer
  byte trocado (IsTalking, lea da tabela) ou RVA fora da imagem desativa só aquela
  capacidade com o motivo.
* **Conversão LIP**: soma por tabela `[pose][canal][morph]` com strides 43×54 e
  17×54, só os 8 primeiros modificadores, PoseSet fora de 0–1 rejeitado, entradas
  e pesos não finitos ignorados, limite em [0, 1], sem mapa identidade (sem
  tabela, nada de LIP v1); TOM3 direto com o 53 neutro. As amostras do usuário
  passam pela mesma rota (curva de modificadores 2/3 e TOM3 índice 2 = JawOpen).
* **Posse facial por morph** (rosto falso): só anima quando pedido; adquire
  acima de 0,015 com valor atual em [0, 0,02]; não toca em morph alheio (0,25);
  base devolvida ao parar; referência retida enquanto há pesos e solta depois;
  outro escritor → cede aquele morph e não readquire; troca da instância →
  restaura a antiga pela referência retida; PoseSet inválido → não escreve;
  diálogo vanilla → devolve e não disputa; pausa e recarga → devolvem;
  amplitude anima JawOpen; LIP v1 sem tabela não anima.
* **Hello**: 125 ms de silêncio, 2 s de validade, 15 s de candidato, duplicata,
  INFO desconhecido sem resposta (mas registra o falante), sinal dirigido falso
  aceito, pausa/diálogo limpam, registro da entrega para speaker/quest, -1 sem
  registro; pelo motor, falantes longe (> 420), em outra célula ou não-atores
  são descartados.
* **Olhar**: pedido aceito/recusado, perda de alvo encerra, diálogo, 1ª pessoa,
  handle 0, fim da fala, recarga; ambiente desligado por padrão e, ligado,
  segue a fala vanilla (por IsTalking verificado ou janela curta).
* **Rig do olhar** (`core/head_rig`): matrizes nas duas convenções (linhas
  W = L·P e colunas W = P·L) com rotação no eixo do mundo conferida em 200
  matrizes aleatórias; composição em cadeia de 4 ossos; mola sem ultrapassar o
  alvo e com velocidade máxima; distribuição e renormalização das parcelas;
  cabeça adiantada em relação ao tronco; zona morta suave; volta exata ao
  neutro; mira da câmera com histerese; chaves novas e nomes antigos da config.
  O yaw simples antigo (`StepHeadYaw`) continua testado.
* **Catálogo**: o `HelloCatalog.toml` fornecido (77 INFOs) é o que vai no ZIP e é
  analisado no teste.
* SHA-256 (vetores FIPS) para o log do executável.

Continuam valendo todos os testes da versão anterior (formatos, truncamento,
caminhos, pasta, grupos, canais, pausa, ciclo de vida, legenda, mapas, contrato).

## 3. O que foi observado no jogo

**Nada nesta implementação.** O roteiro com Player (00000014) e a Piper
colocada (00002F1F) está em `docs/TESTES_NO_JOGO.md`.

## 4. Como cada recurso é habilitado no jogo

No `F4SEPlugin_Load` o plugin lê a imagem carregada e confere bytes por
capacidade (`AudioHead.log` lista cada uma como "assinaturas conferem" ou
"DESATIVADO — motivo"). O SHA-256 do executável é comparado com
`55F57947…9C36` só para o log: quem decide são os bytes.

| capacidade | bytes conferidos | o que liga |
|---|---|---|
| FaceGen | 0x526964, 0x6689ED, 0xE703E1, 0x4CC959 + vtable 0x2CE9C58 em cada instância | camada de 54 pesos sob o SimpleLock (+0x2B4), IsTalking, amplitude |
| LIP v1 fala | 0x1D73A8 (lea → 0x58D5640), 0x6860E5 (PoseSet +0x2DC) | tabela de fala copiada no GameDataReady |
| LIP v1 modificadores | 0x1D61AE (call → 0x1D74D0), 0x1D7501, 0x1D7528, 0x1D74F7 (lea → 0x58D9ED0) | tabela de modificadores |
| TOM3 | 0x1D56C1, 0x1D5CF4 | cópia direta 0–52 |
| Hello | prólogo `48 89 5C 24 18` em 0x012B2F70 | desvio de 5 bytes + caverna com a instrução relocada (conferida byte a byte) |
| Olhar | prólogo `F3 0F 11 4C 24 10 55 53` em 0xE9D530 e slot 0xCF da vtable 0x02D438E8 apontando para ele | troca do slot por um wrapper que chama o update vanilla e aplica o yaw depois |

Sem uma capacidade, o resto segue: áudio e legenda nunca dependem delas.

## 5. Pontos a confirmar no jogo (riscos conhecidos)

1. **Slot 0x36 do NiAVObject**: a pesquisa do runtime indica que recebe `NiUpdateData`; o F4SE
   0.6.23 chama esse slot de `UpdateTransforms()` sem argumento. O plugin chama
   o slot 0x36 passando um `NiUpdateData` zerado (inofensivo se o argumento for
   ignorado) e confere que o ponteiro está na imagem.
2. **Convenção das matrizes**: os testes no jogo indicaram que as linhas são os eixos
   (frente = linha 1). O plugin não confia nisso às cegas: no primeiro giro
   relevante confere se a cabeça girou exatamente o pedido no mundo; se não,
   desfaz e testa colunas; se nenhuma conferir, desliga o olhar com aviso no log.
   Os nomes dos ossos (`SPINE2`, `Chest`, `Neck`, `HEAD`) vêm do esqueleto
   humano; se faltar algum, as parcelas são redistribuídas e o log avisa uma
   vez. Se a cabeça virar para o lado oposto, use `invert_yaw = true`.
3. **Assinaturas dos ganchos**: ShowSubtitle com 5 argumentos (gerenciador,
   falante, texto opaco, INFO, dirigido) e update do jogador como
   `(this, float dt)` + 2 argumentos inteiros repassados. Valores de retorno são
   repassados.
4. **Smooth HeadTracking**: o plugin não detecta quando ele está ativo; compõe o
   yaw sobre a pose do quadro e não restaura uma pose que outro alterou (teste H8).
5. **Thread**: ShowSubtitle e o update do jogador são presumidos na thread
   principal; o plugin só enfileira (Hello) e usa trava própria (olhar).
6. Legenda vanilla e a prioridade com NPC por cima continuam a confirmar (C1).

## 6. Decisões de interpretação

* `IsHandlePlaying` é true durante a pausa do jogo; vozes com ator começam no
  tick seguinte já atenuadas; distância até a posição do jogador.
* Lip: "mais de uma voz para o mesmo ator" → a de início mais recente.
* Hello: o silêncio de 125 ms conta a partir de qualquer fala vanilla observada.
  Duplicata = mesmo falante e INFO dentro de 15 s. `GetHelloRequiredQuest`
  devolve 0 quando a reação não tem quest.
* Olhar ambiente: se IsTalking estiver verificado, enquanto o falante fala (até
  15 s); senão, 4 s após a última fala observada.
* `TrackPlayerHead` devolve false quando o olhar está desativado no runtime.
* Natives com `NoWait`; nas threads do Papyrus só se cria/consulta handle e lê
  FormID; posição, 3D, célula, menus, HUD, face e olhar ficam na tarefa de UI ou
  nos ganchos da thread do jogo.
