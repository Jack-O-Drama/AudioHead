# LIP do Fallout 4 OG: layouts usados pelo parser

Não há documentação pública verificável do `.lip` do Fallout 4. Os layouts
abaixo foram levantados das **amostras de diagnóstico do projeto** (pasta
`build\mo2-captions-diagnostics\Sound\FX\AudioHead`, lidas só para leitura) e
são os únicos que o parser aceita. Qualquer variação (versão, formato, contagem
de canais, tamanho) é rejeitada com mensagem no log, e o áudio toca sem
animação.

Todos os inteiros são little-endian. Taxa de quadros: **30 quadros/s**
(240 quadros para os 8,0 s das amostras; não há campo de fps no arquivo).

## Prefixo comum (12 bytes)

| campo | v1 denso | v1 comprimido (13) | TOM3 |
|---|---|---|---|
| `u32` / `char[4]` | `1` | `1` | `"TOM3"` |
| `u32` tamanho | total − 12 | tamanho **expandido** da grade + 16 (54748 = 54732 + 16 na amostra) | total − 12 |
| `u32` formato | `12` | `13` | `12` |

## LIP v1 denso (formato 12)

```
u8  tipo        = 2
u32 quadros
u32 reservado   = 0
u32 canaisFala  = 43
float[quadros][60]   ; ordem quadro-maior: 43 canais de fala + 17 modificadores
```

## LIP v1 comprimido (formato 13)

A grade de quadros, igual em conteúdo à do formato denso, comprimida por
corridas de bytes zero:

```
fluxo:  byte != 0x00      -> byte literal
        0x00, u16 N       -> N bytes 0x00
grade expandida (tamanho declarado − 16 bytes):
u32 quadros
u32 quadro inicial        ; deslocamento aplicado ao cursor (0 nas amostras)
u32 canaisFala = 43
float[quadros][60]        ; ou [quadros][43] numa grade só de fala
```

Correção: a versão 1.0/1.1 deste parser lia o fluxo como "índice plano +
valores" e tomava os 483 bytes zero iniciais (3 do cabeçalho + 480 de dados)
como índice de float. Os valores eram os mesmos, mas ficavam deslocados 363
posições (6 quadros e 3 canais). A leitura correta, pela grade expandida, foi
identificada nos testes do projeto e confere com a amostra: 228 quadros,
dados nos quadros 2..227 e os modificadores 0 e 1 idênticos.

## TOM3

```
"TOM3", u32 tamanho (total − 12), u32 12,
u32 quadros, u32 reservado = 0, u32 pesos = 53,
float[quadros][53]    ; já na ordem facial
```

## Conversão para o buffer facial de 54 pesos

* **TOM3:** contribuições 0..52 copiadas para os morphs 0..52; o 53 (extra) fica neutro.
* **LIP v1:** saída zerada; para cada canal de fala *c* (0..42) soma
  `peso[c] × fala[pose][c][m]` em cada morph *m*, e para os **8 primeiros**
  modificadores soma `peso[43+c] × modificador[pose][c][m]`. As tabelas são as do
  próprio jogo (RVA 0x58D5640, stride 43×54 entre poses; RVA 0x58D9ED0, stride
  17×54), copiadas no carregamento de dados depois de conferir que as instruções
  `lea` do conversor apontam exatamente para elas. `pose` = PoseSet do rosto
  (u32 em FaceGen+0x2DC); fora de 0..1 a conversão é recusada. Pesos e entradas
  não finitos são ignorados; o resultado é limitado a [0, 1]. **Não há mapa
  identidade**: sem a tabela, o LIP v1 não anima (o PCM cai na amplitude).
* **Amplitude:** envelope RMS suavizado e interpolado aplicado a JawOpen (morph 2).
* Interpolação linear entre quadros, pelo cursor `SamplesPlayed` do XAudio2
  dividido pela taxa da voz; o quadro inicial do formato 13 é descontado do cursor.

## O que cada amostra confirma (teste `lip_user_diagnostic_samples`)

| amostra | confirma |
|---|---|
| `CurveDiagnostic/Speech.lip` + `Speech.wav` | o formato 13: a expansão das corridas de zero dá exatamente 54732 bytes (12 de cabeçalho + 228 × 60 floats) e consome o arquivo inteiro; 228 quadros, início 0, dados nos quadros 2..227 (7,6 s de 8,0 s de áudio); canais com dados: fala 0, 5, 11, 12, 15 e modificadores 0, 1 (43, 44 — **idênticos quadro a quadro**, como um piscar dos dois olhos) e 8, 9, 10 (51, 52, 53). O WAV é PCM 16 bits mono 22050 Hz, 8,0 s. |
| `FuzDiagnostic/Speech.fuz` | FUZ v1 (`FUZE`, versão 1, tamanho do LIP) com o **mesmo LIP** da `CurveDiagnostic` embutido, byte a byte; áudio RIFF/XWMA WMA2 (tag 0x161) mono 44,1 kHz, blockAlign 2230, 23 pacotes, `dpds` com 23 entradas estritamente crescentes; duração 8,034 s pelo último `dpds`. |
| `ModifierDiagnostic/Speech.fuz` | o v1 denso: 13 bytes de cabeçalho + 240 × 60 floats fecham o tamanho exato; ordem **quadro-maior** (a curva aparece em duas colunas fixas, 45 e 46); só modificadores 2 e 3 têm dados (nenhum canal de fala), então o caminho "modificadores dentro dos 8 primeiros" é exercitado. |
| `Tom3Diagnostic/Speech.fuz` | TOM3: 24 bytes de cabeçalho + 240 × 53 floats; só o peso 2 tem dados; a curva é **a mesma** do modificador da amostra anterior (pico 0,3997 no quadro 17), o que liga os dois formatos à mesma linha do tempo de 30 fps. |
| `CaptionDiagnostic/Speech.toml` | legenda lateral com **BOM UTF-8** e chaves no nível raiz (`en`, `pt`); acentos preservados; o parser aceita o BOM. |
| `Diagnostic/Tone.wav` | PCM 16 bits mono 22050 Hz, 12,0 s (aceito pelo parser de WAV). |

As amostras não são empacotadas: o teste as lê quando o caminho é passado
(`audiohead_tests <pasta>` ou `set AH_USER_SAMPLES=...` no `build.bat`).

## Amostras próprias

`tools/make_test_assets.py` gera LIP v1 denso, v1 formato 13 (com um compressor
que segue o layout acima) e TOM3, além de FUZ com PCM. O teste
`lip_own_samples_roundtrip` confirma que o formato 13 gerado, depois de
expandido, é idêntico valor a valor à tabela densa de origem.
