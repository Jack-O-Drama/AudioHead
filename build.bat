@echo off
rem AudioHead - build completo (Windows x64, MSVC x64 de qualquer Visual Studio, CMake 3.24+, Ninja, Python 3).
rem Obrigatorio: set AUDIOHEAD_F4SE_DIR=C:\...\f4se_0_06_23\src\f4se  (SDK local do F4SE 0.6.23)
rem Opcional: set FO4_PATH=C:\caminho\do\Fallout 4  -> compila os .psc com o PapyrusCompiler do CK.
setlocal EnableExtensions
cd /d "%~dp0"

where cmake >nul 2>&1 || (echo [ERRO] cmake nao encontrado no PATH & exit /b 1)
where python >nul 2>&1 || (echo [ERRO] python nao encontrado no PATH & exit /b 1)
if not defined AUDIOHEAD_F4SE_DIR (echo [ERRO] defina AUDIOHEAD_F4SE_DIR com a pasta src\f4se do SDK do F4SE 0.6.23 & exit /b 1)
if not exist "%AUDIOHEAD_F4SE_DIR%\f4se_common" (echo [ERRO] AUDIOHEAD_F4SE_DIR nao aponta para src\f4se do SDK & exit /b 1)

rem Ambiente do MSVC x64: usa o Visual Studio mais novo instalado (2022, 2026...).
where cl >nul 2>&1 && goto :msvc_ok
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (echo [ERRO] vswhere nao encontrado; instale o Visual Studio com C++ & exit /b 1)
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo [ERRO] nenhum Visual Studio com ferramentas C++ x64 & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
:msvc_ok
where ninja >nul 2>&1 || (echo [ERRO] ninja nao encontrado no PATH ^(vem com o Visual Studio em Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja^) & exit /b 1)

echo === [1/6] configurando
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DAUDIOHEAD_BUILD_PLUGIN=ON -DAUDIOHEAD_BUILD_TESTS=ON "-DAUDIOHEAD_F4SE_DIR=%AUDIOHEAD_F4SE_DIR%" || exit /b 1

echo === [2/6] compilando
cmake --build build || exit /b 1

echo === [3/6] testes do nucleo
rem Opcional: set AH_USER_SAMPLES=C:\...\Sound\FX\AudioHead (amostras de diagnostico) para o teste de LIP real
build\audiohead_tests.exe %AH_USER_SAMPLES% || exit /b 1

echo === [4/6] contrato Papyrus x registro C++
python tools\check_contract.py || exit /b 1

echo === [5/6] Papyrus
if not exist build\pex mkdir build\pex
set "PC="
if defined FO4_PATH if exist "%FO4_PATH%\Papyrus Compiler\PapyrusCompiler.exe" set "PC=%FO4_PATH%\Papyrus Compiler\PapyrusCompiler.exe"
if defined PC (
  echo usando o compilador do Creation Kit
  "%PC%" "papyrus\AudioHead.psc" -f="Institute_Papyrus_Flags.flg" -i="%FO4_PATH%\Data\Scripts\Source\Base;%FO4_PATH%\Data\Scripts\Source\User;papyrus" -o="build\pex" -op -release -final || exit /b 1
  "%PC%" "papyrus\AudioHeadTest.psc" -f="Institute_Papyrus_Flags.flg" -i="%FO4_PATH%\Data\Scripts\Source\Base;%FO4_PATH%\Data\Scripts\Source\User;papyrus" -o="build\pex" -op -release -final || echo [AVISO] AudioHeadTest.psc nao compilou; o pacote de testes vai sem o .pex
) else (
  echo FO4_PATH sem PapyrusCompiler: usando o gerador proprio de PEX ^(tools\pexgen.py^)
  python tools\pexgen.py papyrus\AudioHead.psc build\pex\AudioHead.pex || exit /b 1
)
python tools\pexread.py build\pex\AudioHead.pex papyrus\AudioHead.psc || exit /b 1

echo === [6/6] pacotes MO2
python tools\package.py --dll build\AudioHead.dll --pdb build\AudioHead.pdb --pex build\pex\AudioHead.pex --test-pex build\pex\AudioHeadTest.pex --out dist || exit /b 1

echo.
echo Pronto. Instale dist\AudioHead-1.1.0.zip no MO2; o pacote de testes so num perfil de teste.
endlocal
