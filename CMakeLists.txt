cmake_minimum_required(VERSION 3.24)

project(AudioHeadFO4 VERSION 1.1.1 LANGUAGES CXX)

# ------------------------------------------------------------------ opções
option(AUDIOHEAD_BUILD_TESTS "Testes locais do núcleo" ON)
if(WIN32)
	option(AUDIOHEAD_BUILD_PLUGIN "DLL F4SE (Windows x64, MSVC)" ON)
else()
	option(AUDIOHEAD_BUILD_PLUGIN "DLL F4SE (Windows x64, MSVC)" OFF)
endif()

# Dependências fixadas (ver DEPENDENCIES.md). Podem apontar para cópias locais.
set(AUDIOHEAD_F4SE_GIT  "https://github.com/ianpatt/f4se"   CACHE STRING "")
set(AUDIOHEAD_F4SE_TAG  "v0.6.23"                           CACHE STRING "tag do F4SE (runtime 1.10.163)")
set(AUDIOHEAD_COMMON_GIT "https://github.com/ianpatt/common" CACHE STRING "")
set(AUDIOHEAD_COMMON_TAG "66149ee3e5cc783884658bc9500e944d3a61bfbe" CACHE STRING "commit do xse common (2021-03-21)")
set(AUDIOHEAD_F4SE_DIR   "" CACHE PATH "cópia local do F4SE v0.6.23 (vazio = baixar)")
set(AUDIOHEAD_COMMON_DIR "" CACHE PATH "cópia local do xse common (vazio = baixar)")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
	# Mesmo CRT estático que o F4SE usa.
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ------------------------------------------------------------------ núcleo portátil
add_library(audiohead_core STATIC
	src/core/common.cpp
	src/core/audio_formats.cpp
	src/core/lip.cpp
	src/core/paths.cpp
	src/core/config.cpp
	src/core/folder_picker.cpp
	src/core/arbiters.cpp
	src/core/head_rig.cpp
	src/core/engine.cpp
	src/core/fo4og.cpp
	src/core/sha256.cpp
)
target_include_directories(audiohead_core PUBLIC src third_party/tomlplusplus)
if(MSVC)
	target_compile_options(audiohead_core PRIVATE /W4 /utf-8 /permissive- /EHsc)
	target_compile_definitions(audiohead_core PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
	target_compile_options(audiohead_core PRIVATE -Wall -Wextra)
endif()

# ------------------------------------------------------------------ testes
if(AUDIOHEAD_BUILD_TESTS)
	enable_testing()
	add_executable(audiohead_tests tests/test_main.cpp)
	target_include_directories(audiohead_tests PRIVATE tests)
	target_link_libraries(audiohead_tests PRIVATE audiohead_core)
	target_compile_definitions(audiohead_tests PRIVATE SAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/samples/Data"
		CONFIG_DIR="${CMAKE_CURRENT_SOURCE_DIR}/config")
	if(MSVC)
		target_compile_options(audiohead_tests PRIVATE /utf-8 /EHsc)
		target_compile_definitions(audiohead_tests PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
	endif()
	add_test(NAME core COMMAND audiohead_tests)
endif()

# ------------------------------------------------------------------ plugin F4SE
if(AUDIOHEAD_BUILD_PLUGIN)
	if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
		message(FATAL_ERROR "A DLL precisa de MSVC x64: a ABI C++ das classes do F4SE/jogo é a do MSVC.")
	endif()

    set(SDK "${AUDIOHEAD_F4SE_DIR}/..")
    set(F4SE "${AUDIOHEAD_F4SE_DIR}/f4se")
    set(COMMON "${SDK}/common/common")

	add_library(AudioHead SHARED
		src/win/xaudio2_backend.cpp
		src/f4se/log_win.cpp
		src/f4se/game_bridge.cpp
		src/f4se/runtime_image.cpp
		src/f4se/face_gen.cpp
		src/f4se/hooks.cpp
		src/f4se/papyrus_api.cpp
		src/f4se/plugin_main.cpp
		src/f4se/version.rc
	)
    target_sources(AudioHead PRIVATE
      ${F4SE}/GameAPI.cpp ${F4SE}/GameUtilities.cpp ${F4SE}/GameTypes.cpp
      ${F4SE}/GameHandle.cpp ${F4SE}/GameSettings.cpp ${F4SE}/GameCamera.cpp
      ${F4SE}/GameData.cpp ${F4SE}/GameMenus.cpp ${F4SE}/GameExtraData.cpp
      ${F4SE}/PapyrusArgs.cpp ${F4SE}/PapyrusValue.cpp ${F4SE}/PapyrusInterfaces.cpp
      ${F4SE}/PapyrusVM.cpp ${F4SE}/PapyrusEvents.cpp
      ${F4SE}/ScaleformValue.cpp ${F4SE}/ScaleformMovie.cpp
      ${AUDIOHEAD_F4SE_DIR}/f4se_common/Relocation.cpp ${AUDIOHEAD_F4SE_DIR}/f4se_common/BranchTrampoline.cpp ${AUDIOHEAD_F4SE_DIR}/f4se_common/SafeWrite.cpp
      ${COMMON}/IDebugLog.cpp ${COMMON}/IErrors.cpp ${COMMON}/IFileStream.cpp ${COMMON}/IDataStream.cpp
      ${F4SE}/GameReferences.cpp ${F4SE}/NiObjects.cpp ${F4SE}/GameEvents.cpp ${F4SE}/ScaleformAPI.cpp ${F4SE}/ScaleformCallbacks.cpp)
    target_include_directories(AudioHead PRIVATE src ${AUDIOHEAD_F4SE_DIR} ${SDK}/common)
    target_link_libraries(AudioHead PRIVATE audiohead_core ole32 shell32)
    target_compile_definitions(AudioHead PRIVATE NOMINMAX RUNTIME RUNTIME_VERSION=0x010A0A30)
    target_compile_options(AudioHead PRIVATE /FI${CMAKE_CURRENT_SOURCE_DIR}/sdk_include.h /bigobj)

	target_compile_definitions(AudioHead PRIVATE
		_WIN32_WINNT=0x0A00
		_CRT_SECURE_NO_WARNINGS
		AUDIOHEAD_VERSION_STRING="${PROJECT_VERSION}"
		AUDIOHEAD_VERSION_PACKED=${PROJECT_VERSION_MAJOR}${PROJECT_VERSION_MINOR}${PROJECT_VERSION_PATCH}
	)
	target_compile_options(AudioHead PRIVATE /W3 /utf-8 /EHsc)
	set_target_properties(AudioHead PROPERTIES OUTPUT_NAME "AudioHead")
	target_link_options(AudioHead PRIVATE /DEBUG:FULL /OPT:REF /OPT:ICF)
endif()
add_executable(lip_pack_check lip-pack-check.cpp)
target_link_libraries(lip_pack_check PRIVATE audiohead_core)
