# Dependências (versões fixadas)

| dependência | versão | licença | uso |
|---|---|---|---|
| F4SE (ianpatt/f4se) | tag `v0.6.23` (commit `ea143b59b14346d941f5efe42d97769cac83fa38`) | sem arquivo de licença no repositório; código publicado pelos autores para plugins | SDK local indicado em `AUDIOHEAD_F4SE_DIR`; as fontes necessárias são compiladas junto com a DLL. Não vai no repositório nem no pacote. |
| xse common (ianpatt/common) | commit `66149ee3e5cc783884658bc9500e944d3a61bfbe` (2021-03-21, último antes do F4SE 0.6.23) | zlib-like (© Ian Patterson) | exigido pelo F4SE. |
| xbyak | a que vem no F4SE v0.6.23 | BSD-3-Clause | dependência interna do F4SE. |
| toml++ (marzer/tomlplusplus) | `v3.4.0`, cópia em `third_party/tomlplusplus` | MIT | leitura de TOML. |
| XAudio2 2.9 | `XAudio2_9.dll` do Windows 10+ (carregada de System32 em tempo de execução) | componente do Windows | reprodução PCM/xWMA. |
| Python 3 | biblioteca padrão | PSF | scripts em `tools/`. |

Ferramentas de build: Visual Studio 2022 (MSVC x64), CMake ≥ 3.24, Git.

Endereços de jogo: os publicados pelo F4SE 0.6.23 e RVAs do Fallout4.exe
1.10.163 levantados no projeto, sempre conferidos por bytes na imagem carregada
antes de habilitar cada recurso (`src/core/fo4og.cpp`). O `HelloCatalog.toml`
lista INFOs de saudação do jogo (FormIDs), mantidas pelo projeto.
