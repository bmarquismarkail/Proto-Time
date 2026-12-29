cmake_minimum_required(VERSION 3.10)

project(timeEmulator)

option(BMMQ_ENABLE_TSAN "Enable ThreadSanitizer for race detection builds" OFF)
option(BMMQ_PROFILE_VDP_RENDER "Enable profiling-oriented compile flags for GameGearVDP::renderFramePixels attribution" OFF)
option(PROTO_TIME_BUILD_SDL_FRONTEND "Build the optional SDL frontend module" ON)
option(PROTO_TIME_BUILD_SDL_AUDIO "Build the optional SDL audio-output module" ON)
option(PROTO_TIME_BUILD_GLFW_FRONTEND "Build the optional GLFW frontend module" ON)
option(PROTO_TIME_BUILD_ALSA_MIDI "Build live ALSA sequencer MIDI output" ON)

if (PROTO_TIME_BUILD_SDL_FRONTEND OR PROTO_TIME_BUILD_SDL_AUDIO)
    find_package(SDL2 QUIET)
endif()
if (PROTO_TIME_BUILD_GLFW_FRONTEND)
    find_package(glfw3 3.3 QUIET)
endif()
if (PROTO_TIME_BUILD_GLFW_FRONTEND AND (TARGET glfw OR TARGET glfw3::glfw))
    set(OpenGL_GL_PREFERENCE LEGACY)
    find_package(OpenGL QUIET)
endif()
find_package(ZLIB REQUIRED)
find_package(nlohmann_json 3.2 REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(TIME_COMPLETION_EVIDENCE "" CACHE FILEPATH "Reviewed two-core acceptance evidence (missing evidence keeps admission closed)")
set(TIME_COMPLETION_ARGS --summary --root ${CMAKE_CURRENT_SOURCE_DIR}
    --header ${CMAKE_CURRENT_BINARY_DIR}/generated/TimeFeatureAdmission.hpp)
if(TIME_COMPLETION_EVIDENCE)
    list(APPEND TIME_COMPLETION_ARGS --evidence ${TIME_COMPLETION_EVIDENCE})
endif()
execute_process(COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_feature_completion.py
    ${TIME_COMPLETION_ARGS} RESULT_VARIABLE TIME_COMPLETION_RESULT OUTPUT_QUIET)
if(NOT TIME_COMPLETION_RESULT EQUAL 0)
    message(FATAL_ERROR "Invalid T.I.M.E. completion contract/evidence; run tools/check_feature_completion.py for diagnostics")
endif()
include_directories(${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_target(time-check-feature-completion
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_feature_completion.py
        ${TIME_COMPLETION_ARGS}
    VERBATIM)
if (PROTO_TIME_BUILD_ALSA_MIDI)
    find_package(ALSA QUIET)
endif()

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release MinSizeRel RelWithDebInfo)
endif()

set (CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS ON)
set (CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include_directories(. templ memory cores)
add_compile_options(-Wall -Wextra )

add_library(time-simd-pixel-ops STATIC
    machine/plugins/video/SimdPixelOps.cpp
)
set_target_properties(time-simd-pixel-ops PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(time-simd-pixel-ops-scalar STATIC
    machine/plugins/video/SimdPixelOps.cpp
)
target_compile_definitions(time-simd-pixel-ops-scalar PRIVATE BMMQ_SIMD_FORCE_SCALAR=1)
set_target_properties(time-simd-pixel-ops-scalar PROPERTIES POSITION_INDEPENDENT_CODE ON)
if (BMMQ_ENABLE_TSAN)
    if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        add_compile_options(-fsanitize=thread -fno-omit-frame-pointer -g)
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=thread")
        set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -fsanitize=thread")
        set(CMAKE_MODULE_LINKER_FLAGS "${CMAKE_MODULE_LINKER_FLAGS} -fsanitize=thread")
        add_compile_definitions(BMMQ_TSAN_ENABLED=1)
    else()
        message(FATAL_ERROR "BMMQ_ENABLE_TSAN=ON requires Clang or GCC")
    endif()
endif()
add_library(time-machine-runtime-common STATIC
    inst_cycle/IrExecutionService.cpp
    inst_cycle/executor/ExecutorPolicyRegistry.cpp
    machine/MachineLifecycleCoordinator.cpp
    machine/TimingService.cpp
    machine/VisualCaptureWriter.cpp
    machine/VisualOverrideService.cpp
    machine/VisualPackManifest.cpp
    machine/PngDecode.cpp
    machine/ImageDecoder.cpp
    machine/DebugSnapshotService.cpp
    machine/plugins/debug/DebugService.cpp
    machine/SaveState.cpp
    machine/modding/ModHost.cpp
    machine/modding/PokeredSymbols.cpp
    machine/modding/ModDirectoryLoader.cpp
    machine/modding/PokemonSpeciesRegistry.cpp
)
set_target_properties(time-machine-runtime-common PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_dependencies(time-machine-runtime-common time-check-feature-completion)
target_link_libraries(time-machine-runtime-common PUBLIC ZLIB::ZLIB time-simd-pixel-ops)
target_link_libraries(time-machine-runtime-common PRIVATE nlohmann_json::nlohmann_json OpenSSL::Crypto)
add_library(time-space-core-contract STATIC cores/nes/Decode.cpp space/CoreModel.cpp space/Operands.cpp)
target_link_libraries(time-space-core-contract PUBLIC OpenSSL::Crypto)
add_library(time-native-mod-loader STATIC machine/modding/NativeMod.cpp)
target_link_libraries(time-native-mod-loader PUBLIC time-machine-runtime-common ${CMAKE_DL_LIBS} PRIVATE OpenSSL::Crypto)

add_library(time-gameboy-interpreter-core
	cores/gameboy/decode/gb_decoder.cpp
	cores/gameboy/decode/gb_interpreter.cpp
    cores/gameboy/gameboy.cpp
    cores/gameboy/GameBoyIrExecution.cpp
    cores/gameboy/GameBoyNativeExecution.cpp
    cores/gameboy/GameBoyMachine.cpp
    cores/gameboy/GameBoyMemoryMap.cpp
    cores/gameboy/GameBoyPPU.cpp
    cores/gameboy/GameBoyAPU.cpp
    cores/gameboy/GameBoyInput.cpp
    cores/gameboy/GameBoyMapper.cpp
    cores/gameboy/dma_controller.cpp
    cores/gameboy/vram_manager.cpp
)
target_link_libraries(time-gameboy-interpreter-core PUBLIC time-native-mod-loader time-space-core-contract)

# Sega Game Gear core (WIP)
add_library(time-gamegear-core STATIC
    cores/gamegear/GameGearMachine.cpp
    cores/gamegear/GameGearIrExecution.cpp
    cores/gamegear/Z80Interpreter.cpp
    cores/gamegear/GameGearVDP.cpp
    cores/gamegear/GameGearPSG.cpp
    cores/gamegear/GameGearInput.cpp
    cores/gamegear/GameGearCartridge.cpp
    cores/gamegear/GameGearMapperFactory.cpp
    cores/gamegear/GameGearMemoryMap.cpp
)
set_target_properties(time-gamegear-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(time-gamegear-core PUBLIC time-machine-runtime-common time-native-mod-loader time-space-core-contract)
if (BMMQ_PROFILE_VDP_RENDER)
    target_compile_definitions(time-gamegear-core PRIVATE BMMQ_PROFILE_VDP_RENDER=1)
    if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        set_source_files_properties(
            cores/gamegear/GameGearVDP.cpp
            PROPERTIES
                COMPILE_OPTIONS "-fno-omit-frame-pointer;-g;-fno-inline-functions"
        )
        message(STATUS "BMMQ_PROFILE_VDP_RENDER=ON: applying profiling flags to cores/gamegear/GameGearVDP.cpp")
    else()
        message(WARNING "BMMQ_PROFILE_VDP_RENDER=ON requested, but compiler is not Clang/GNU; no per-file profiling flags applied")
    endif()
endif()

set_target_properties(time-gameboy-interpreter-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(time-gameboy-interpreter-core PUBLIC time-machine-runtime-common)
add_library(time-dynamic-plugin-loader
    machine/plugins/DynamicPluginModule.cpp
)
target_link_libraries(time-dynamic-plugin-loader PUBLIC time-machine-runtime-common ${CMAKE_DL_LIBS})
add_library(time-frontend-loader
    machine/plugins/FrontendPluginLoader.cpp
)
target_link_libraries(time-frontend-loader PUBLIC time-dynamic-plugin-loader)
add_library(time-audio-output-loader
    machine/plugins/AudioOutputPluginLoader.cpp
)
target_link_libraries(time-audio-output-loader PUBLIC time-dynamic-plugin-loader)
add_library(time-audio-transport-plugin
    machine/plugins/audio/AudioTransportPlugin.cpp)
target_link_libraries(time-audio-transport-plugin PUBLIC time-machine-runtime-common)
add_library(time-psg-midi-plugin
    machine/plugins/audio/PsgMidiPlugin.cpp)
target_link_libraries(time-psg-midi-plugin PUBLIC time-machine-runtime-common)
add_library(time-emulator-config STATIC
    emulator/EmulatorConfig.cpp
)
add_library(time-nes-core STATIC
    cores/nes/Apu.cpp
    cores/nes/Cartridge.cpp
    cores/nes/mappers/Original.cpp
    cores/nes/mappers/Discrete.cpp
    cores/nes/mappers/Latch.cpp
    cores/nes/mappers/Advanced.cpp
    cores/nes/mappers/Mmc5.cpp
    cores/nes/mappers/Namco.cpp
    cores/nes/mappers/Konami.cpp
    cores/nes/Cpu.cpp
    cores/nes/Ir.cpp
    cores/nes/Space.cpp
    cores/nes/Ppu.cpp
    cores/nes/Visual.cpp
    cores/nes/NesMachine.cpp
)
set_target_properties(time-nes-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(time-nes-core PUBLIC time-machine-runtime-common time-native-mod-loader time-space-core-contract)
add_library(time-machine-factory STATIC
    emulator/MachineFactory.cpp
    emulator/DynamicMachineProvider.cpp
    emulator/ForeignMachine.cpp
)
target_link_libraries(time-machine-factory
    PUBLIC
        ${CMAKE_DL_LIBS}
        time-machine-runtime-common
        time-gameboy-interpreter-core
        time-gamegear-core
        time-nes-core
)
target_link_libraries(time-emulator-config PUBLIC time-machine-factory time-dynamic-plugin-loader)
add_library(time-emulator-host STATIC
    emulator/EmulatorHost.cpp
)
target_link_libraries(time-emulator-host
    PUBLIC
        time-machine-factory
        time-emulator-config
)
add_library(time-dummy-audio-output STATIC
    machine/plugins/audio_output/DummyAudioOutput.cpp
)
add_library(time-file-audio-output STATIC
    machine/plugins/audio_output/FileAudioOutput.cpp
)
add_library(time-headless-video-adapter STATIC
    machine/plugins/video/adapters/HeadlessFrameDumper.cpp
)
set_target_properties(time-dummy-audio-output PROPERTIES POSITION_INDEPENDENT_CODE ON)
set_target_properties(time-file-audio-output PROPERTIES POSITION_INDEPENDENT_CODE ON)
set_target_properties(time-headless-video-adapter PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_executable(timeEmulator emulator.cpp)
target_link_libraries(timeEmulator PRIVATE time-emulator-host time-frontend-loader
    time-audio-output-loader time-audio-transport-plugin time-psg-midi-plugin
    time-dummy-audio-output time-file-audio-output)
if (PROTO_TIME_BUILD_ALSA_MIDI AND ALSA_FOUND)
    add_library(time-alsa-midi-sink STATIC
        machine/plugins/audio/AlsaMidiSink.cpp)
    target_include_directories(time-alsa-midi-sink PRIVATE ${ALSA_INCLUDE_DIRS})
    target_link_libraries(time-alsa-midi-sink PUBLIC time-psg-midi-plugin ${ALSA_LIBRARIES})
    target_link_libraries(timeEmulator PRIVATE time-alsa-midi-sink)
    target_compile_definitions(timeEmulator PRIVATE BMMQ_HAS_ALSA_MIDI=1)
endif()

if (PROTO_TIME_BUILD_SDL_FRONTEND)
    add_library(time-sdl-frontend-plugin SHARED
        machine/plugins/sdl_frontend/SdlFrontendModule.cpp)
    set(BMMQ_SDL_FRONTEND_COMPILED_WITH_SDL_VALUE 0)
    if (TARGET SDL2::SDL2)
        target_link_libraries(time-sdl-frontend-plugin PRIVATE SDL2::SDL2)
        set(BMMQ_SDL_FRONTEND_COMPILED_WITH_SDL_VALUE 1)
    elseif (SDL2_FOUND)
        target_include_directories(time-sdl-frontend-plugin PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(time-sdl-frontend-plugin PRIVATE ${SDL2_LIBRARIES})
        set(BMMQ_SDL_FRONTEND_COMPILED_WITH_SDL_VALUE 1)
    endif()
    target_compile_definitions(time-sdl-frontend-plugin PRIVATE
        BMMQ_SDL_FRONTEND_COMPILED_WITH_SDL=${BMMQ_SDL_FRONTEND_COMPILED_WITH_SDL_VALUE})
endif()

if (PROTO_TIME_BUILD_SDL_AUDIO)
    add_library(time-sdl-audio-output-plugin SHARED
        machine/plugins/sdl_audio_output/SdlAudioOutputModule.cpp)
    set(BMMQ_SDL_AUDIO_COMPILED_WITH_SDL_VALUE 0)
    if (TARGET SDL2::SDL2)
        target_link_libraries(time-sdl-audio-output-plugin PRIVATE SDL2::SDL2)
        set(BMMQ_SDL_AUDIO_COMPILED_WITH_SDL_VALUE 1)
    elseif (SDL2_FOUND)
        target_include_directories(time-sdl-audio-output-plugin PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(time-sdl-audio-output-plugin PRIVATE ${SDL2_LIBRARIES})
        set(BMMQ_SDL_AUDIO_COMPILED_WITH_SDL_VALUE 1)
    endif()
    target_compile_definitions(time-sdl-audio-output-plugin PRIVATE
        BMMQ_SDL_AUDIO_COMPILED_WITH_SDL=${BMMQ_SDL_AUDIO_COMPILED_WITH_SDL_VALUE})
endif()

if (PROTO_TIME_BUILD_GLFW_FRONTEND)
    add_library(time-glfw-frontend-plugin SHARED
        machine/plugins/glfw_frontend/GlfwFrontendModule.cpp)
endif()
set(BMMQ_GLFW_FRONTEND_COMPILED_WITH_GLFW_VALUE 0)
if (TARGET time-glfw-frontend-plugin AND (TARGET glfw OR TARGET glfw3::glfw) AND TARGET OpenGL::GL)
    if (TARGET glfw)
        target_link_libraries(time-glfw-frontend-plugin PRIVATE glfw)
    else()
        target_link_libraries(time-glfw-frontend-plugin PRIVATE glfw3::glfw)
    endif()
    target_link_libraries(time-glfw-frontend-plugin PRIVATE OpenGL::GL)
    set(BMMQ_GLFW_FRONTEND_COMPILED_WITH_GLFW_VALUE 1)
endif()
if (TARGET time-glfw-frontend-plugin)
    target_compile_definitions(time-glfw-frontend-plugin PRIVATE
        BMMQ_GLFW_FRONTEND_COMPILED_WITH_GLFW=${BMMQ_GLFW_FRONTEND_COMPILED_WITH_GLFW_VALUE})
endif()

enable_testing()
add_test(NAME smoke-gameboy-corpus-tool
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/test_gameboy_corpus.py)
add_executable(time-smoke-gamegear-core tests/smoke_gamegear_core.cpp)
target_link_libraries(time-smoke-gamegear-core time-gamegear-core)
add_test(NAME smoke-gamegear-core COMMAND time-smoke-gamegear-core)
add_executable(time-smoke-gamegear-ir-adapter tests/smoke_gamegear_ir_adapter.cpp)
target_link_libraries(time-smoke-gamegear-ir-adapter time-gamegear-core)
add_test(NAME smoke-gamegear-ir-adapter COMMAND time-smoke-gamegear-ir-adapter)
add_executable(time-smoke-gamegear-portable-ir tests/smoke_gamegear_portable_ir.cpp)
target_link_libraries(time-smoke-gamegear-portable-ir time-gamegear-core)
add_test(NAME smoke-gamegear-portable-ir COMMAND time-smoke-gamegear-portable-ir)
add_executable(time-smoke-gamegear-ir-continuation tests/smoke_gamegear_ir_continuation.cpp)
target_link_libraries(time-smoke-gamegear-ir-continuation time-gamegear-core)
add_test(NAME smoke-gamegear-ir-continuation COMMAND time-smoke-gamegear-ir-continuation)
add_executable(time-smoke-gamegear-cartridge
    tests/smoke_gamegear_cartridge.cpp
    cores/gamegear/GameGearCartridge.cpp
)
add_test(NAME smoke-gamegear-cartridge COMMAND time-smoke-gamegear-cartridge)
add_executable(time-smoke-gamegear-banking tests/smoke_gamegear_banking.cpp)
target_link_libraries(time-smoke-gamegear-banking time-gamegear-core)
add_test(NAME smoke-gamegear-banking COMMAND time-smoke-gamegear-banking)
add_executable(time-smoke-gamegear-machine-banking tests/smoke_gamegear_machine_banking.cpp)
target_link_libraries(time-smoke-gamegear-machine-banking time-gamegear-core)
add_test(NAME smoke-gamegear-machine-banking COMMAND time-smoke-gamegear-machine-banking)

add_executable(time-smoke-gamegear-vblank-irq tests/smoke_gamegear_vblank_irq.cpp)
target_link_libraries(time-smoke-gamegear-vblank-irq time-gamegear-core)
add_test(NAME smoke-gamegear-vblank-irq COMMAND time-smoke-gamegear-vblank-irq)

add_executable(time-probe-gamegear-wait-loop EXCLUDE_FROM_ALL tests/probe_gamegear_wait_loop.cpp)
target_link_libraries(time-probe-gamegear-wait-loop time-gamegear-core)

add_executable(time-smoke-ei-reti tests/smoke_ei_reti.cpp)
target_link_libraries(time-smoke-ei-reti time-gamegear-core)
add_test(NAME smoke-ei-reti COMMAND time-smoke-ei-reti)

add_executable(time-smoke-gamegear-z80-baseline tests/smoke_gamegear_z80_baseline.cpp)
target_link_libraries(time-smoke-gamegear-z80-baseline time-gamegear-core)
add_test(NAME smoke-gamegear-z80-baseline COMMAND time-smoke-gamegear-z80-baseline)

add_executable(time-smoke-gamegear-z80-extended tests/smoke_gamegear_z80_extended.cpp)
target_link_libraries(time-smoke-gamegear-z80-extended time-gamegear-core)
add_test(NAME smoke-gamegear-z80-extended COMMAND time-smoke-gamegear-z80-extended)

add_executable(time-smoke-gamegear-z80-halt tests/smoke_gamegear_z80_halt.cpp)
target_link_libraries(time-smoke-gamegear-z80-halt time-gamegear-core)
add_test(NAME smoke-gamegear-z80-halt COMMAND time-smoke-gamegear-z80-halt)

add_executable(time-smoke-gamegear-z80-interrupts tests/smoke_gamegear_z80_interrupts.cpp)
target_link_libraries(time-smoke-gamegear-z80-interrupts time-gamegear-core)
add_test(NAME smoke-gamegear-z80-interrupts COMMAND time-smoke-gamegear-z80-interrupts)

# Focused FD-indexed behavior tests
add_executable(time-smoke-gamegear-z80-fd-indexed tests/smoke_gamegear_z80_fd_indexed.cpp)
target_link_libraries(time-smoke-gamegear-z80-fd-indexed time-gamegear-core)
add_test(NAME smoke-gamegear-z80-fd-indexed COMMAND time-smoke-gamegear-z80-fd-indexed)

add_executable(time-smoke-gamegear-system-ports tests/smoke_gamegear_system_ports.cpp)
target_link_libraries(time-smoke-gamegear-system-ports time-gamegear-core)
add_test(NAME smoke-gamegear-system-ports COMMAND time-smoke-gamegear-system-ports)

add_executable(time-smoke-gamegear-audio tests/smoke_gamegear_audio.cpp)
target_link_libraries(time-smoke-gamegear-audio time-gamegear-core)
add_test(NAME smoke-gamegear-audio COMMAND time-smoke-gamegear-audio)

add_executable(time-smoke-gamegear-mapper-subsystem tests/smoke_gamegear_mapper_subsystem.cpp)
target_link_libraries(time-smoke-gamegear-mapper-subsystem time-gamegear-core)
add_test(NAME smoke-gamegear-mapper-subsystem COMMAND time-smoke-gamegear-mapper-subsystem)

add_executable(time-smoke-gamegear-3155235-reset tests/smoke_gamegear_3155235_reset.cpp)
target_link_libraries(time-smoke-gamegear-3155235-reset time-gamegear-core)
add_test(NAME smoke-gamegear-3155235-reset COMMAND time-smoke-gamegear-3155235-reset)

add_executable(time-smoke-gamegear-mapper-table tests/smoke_gamegear_mapper_table.cpp)
target_link_libraries(time-smoke-gamegear-mapper-table time-gamegear-core)
add_test(NAME smoke-gamegear-mapper-table COMMAND time-smoke-gamegear-mapper-table)

add_executable(time-smoke-gamegear-bios tests/smoke_gamegear_bios.cpp)
target_link_libraries(time-smoke-gamegear-bios time-gamegear-core)
add_test(NAME smoke-gamegear-bios COMMAND time-smoke-gamegear-bios)

add_executable(time-smoke-gamegear-vdp-subsystem tests/smoke_gamegear_vdp_subsystem.cpp)
target_link_libraries(time-smoke-gamegear-vdp-subsystem time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-subsystem COMMAND time-smoke-gamegear-vdp-subsystem)

add_executable(time-smoke-gamegear-vdp-fidelity tests/smoke_gamegear_vdp_fidelity.cpp)
target_link_libraries(time-smoke-gamegear-vdp-fidelity time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-fidelity COMMAND time-smoke-gamegear-vdp-fidelity)

add_executable(time-smoke-gamegear-vdp-hoist tests/smoke_gamegear_vdp_hoist.cpp)
target_link_libraries(time-smoke-gamegear-vdp-hoist time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-hoist COMMAND time-smoke-gamegear-vdp-hoist)

add_executable(time-smoke-gamegear-vdp-tile-flags tests/smoke_gamegear_vdp_tile_flags.cpp)
target_link_libraries(time-smoke-gamegear-vdp-tile-flags time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-tile-flags COMMAND time-smoke-gamegear-vdp-tile-flags)

add_executable(time-smoke-gamegear-vdp-pattern-row tests/smoke_gamegear_vdp_pattern_row.cpp)
target_link_libraries(time-smoke-gamegear-vdp-pattern-row time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-pattern-row COMMAND time-smoke-gamegear-vdp-pattern-row)

add_executable(time-smoke-gamegear-vdp-simple-tile-run tests/smoke_gamegear_vdp_simple_tile_run.cpp)
target_link_libraries(time-smoke-gamegear-vdp-simple-tile-run time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-simple-tile-run COMMAND time-smoke-gamegear-vdp-simple-tile-run)

add_executable(time-perf-gamegear-vdp-bench tests/perf_gamegear_vdp_bench.cpp)
target_link_libraries(time-perf-gamegear-vdp-bench time-gamegear-core)
add_test(NAME perf_gamegear_vdp_bench COMMAND time-perf-gamegear-vdp-bench)
set_tests_properties(perf_gamegear_vdp_bench PROPERTIES TIMEOUT 120)

add_executable(time-perf-concurrency-success-gates tests/perf_concurrency_success_gates.cpp)
target_link_libraries(time-perf-concurrency-success-gates time-gameboy-interpreter-core)
add_test(NAME perf_concurrency_success_gates COMMAND time-perf-concurrency-success-gates)
set_tests_properties(perf_concurrency_success_gates PROPERTIES
    LABELS "performance;concurrency"
    TIMEOUT 120
)

add_executable(time-perf-headless-scheduling-video tests/perf_headless_scheduling_video.cpp)
target_link_libraries(time-perf-headless-scheduling-video time-gameboy-interpreter-core)
add_test(NAME perf_headless_scheduling_video COMMAND time-perf-headless-scheduling-video)
set_tests_properties(perf_headless_scheduling_video PROPERTIES
    LABELS "performance;concurrency"
    TIMEOUT 10
)

foreach(core IN ITEMS nes gamegear)
    add_executable(time-perf-${core}-scheduling-video tests/perf_${core}_scheduling_video.cpp)
    target_link_libraries(time-perf-${core}-scheduling-video PRIVATE time-${core}-core)
    add_test(NAME perf_${core}_scheduling_video COMMAND time-perf-${core}-scheduling-video)
    set_tests_properties(perf_${core}_scheduling_video PROPERTIES LABELS "performance;concurrency" TIMEOUT 10)
endforeach()

add_executable(time-smoke-realtime-video-mailbox tests/smoke_realtime_video_mailbox.cpp)
target_link_libraries(time-smoke-realtime-video-mailbox time-machine-runtime-common)
add_test(NAME smoke-realtime-video-mailbox COMMAND time-smoke-realtime-video-mailbox)

add_executable(time-smoke-gamegear-vdp-cram tests/smoke_gamegear_vdp_cram.cpp)
target_link_libraries(time-smoke-gamegear-vdp-cram time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-cram COMMAND time-smoke-gamegear-vdp-cram)

add_executable(time-smoke-gamegear-vdp-sprites tests/smoke_gamegear_vdp_sprites.cpp)
target_link_libraries(time-smoke-gamegear-vdp-sprites time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-sprites COMMAND time-smoke-gamegear-vdp-sprites)

add_executable(time-smoke-gamegear-vdp-priority tests/smoke_gamegear_vdp_priority.cpp)
target_link_libraries(time-smoke-gamegear-vdp-priority time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-priority COMMAND time-smoke-gamegear-vdp-priority)

add_executable(time-smoke-gamegear-vdp-line-irq tests/smoke_gamegear_vdp_line_irq.cpp)
target_link_libraries(time-smoke-gamegear-vdp-line-irq time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-line-irq COMMAND time-smoke-gamegear-vdp-line-irq)

add_executable(time-smoke-gamegear-vdp-cache tests/smoke_gamegear_vdp_cache.cpp)
target_link_libraries(time-smoke-gamegear-vdp-cache time-gamegear-core)
add_test(NAME smoke-gamegear-vdp-cache COMMAND time-smoke-gamegear-vdp-cache)

add_executable(time-smoke-gamegear-psg-subsystem tests/smoke_gamegear_psg_subsystem.cpp)
target_link_libraries(time-smoke-gamegear-psg-subsystem time-gamegear-core)
add_test(NAME smoke-gamegear-psg-subsystem COMMAND time-smoke-gamegear-psg-subsystem)
add_executable(time-smoke-psg-midi-plugin tests/smoke_psg_midi_plugin.cpp)
target_link_libraries(time-smoke-psg-midi-plugin
    time-gameboy-interpreter-core time-gamegear-core time-psg-midi-plugin)
add_test(NAME smoke-psg-midi-plugin COMMAND time-smoke-psg-midi-plugin)

add_executable(time-smoke-gamegear-save-persistence tests/smoke_gamegear_save_persistence.cpp)
target_link_libraries(time-smoke-gamegear-save-persistence time-gamegear-core)
add_test(NAME smoke-gamegear-save-persistence COMMAND time-smoke-gamegear-save-persistence)
add_executable(time-smoke-gamegear-save-state tests/smoke_gamegear_save_state.cpp)
target_link_libraries(time-smoke-gamegear-save-state time-gamegear-core)
add_test(NAME smoke-gamegear-save-state COMMAND time-smoke-gamegear-save-state)

add_executable(time-smoke-gamegear-rom-baseline tests/smoke_gamegear_rom_baseline.cpp)
target_link_libraries(time-smoke-gamegear-rom-baseline time-gamegear-core)
add_test(NAME smoke-gamegear-rom-baseline COMMAND time-smoke-gamegear-rom-baseline)
add_executable(time-smoke-gamegear-z80-index-bytes tests/smoke_gamegear_z80_index_bytes.cpp)
target_link_libraries(time-smoke-gamegear-z80-index-bytes PRIVATE time-gamegear-core)
add_test(NAME smoke-gamegear-z80-index-bytes COMMAND time-smoke-gamegear-z80-index-bytes)
add_test(NAME smoke-gamegear-baseline-harness COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_gamegear_baseline.py)

add_executable(time-smoke-snapshot tests/smoke_snapshot.cpp)
add_test(NAME smoke-snapshot COMMAND time-smoke-snapshot)
add_executable(time-smoke-register-snapshot tests/smoke_register_snapshot.cpp)
add_test(NAME smoke-register-snapshot COMMAND time-smoke-register-snapshot)
add_executable(time-smoke-register-descriptors tests/smoke_register_descriptors.cpp)
add_test(NAME smoke-register-descriptors COMMAND time-smoke-register-descriptors)
add_executable(time-smoke-instruction-cycle tests/smoke_instruction_cycle.cpp)
target_link_libraries(time-smoke-instruction-cycle time-gameboy-interpreter-core)
add_test(NAME smoke-instruction-cycle COMMAND time-smoke-instruction-cycle)
add_executable(time-smoke-executor tests/smoke_executor.cpp)
target_link_libraries(time-smoke-executor time-gameboy-interpreter-core)
add_test(NAME smoke-executor COMMAND time-smoke-executor)
add_executable(time-smoke-plugin-executor tests/smoke_plugin_executor.cpp)
target_link_libraries(time-smoke-plugin-executor time-gameboy-interpreter-core)
add_test(NAME smoke-plugin-executor COMMAND time-smoke-plugin-executor)
add_executable(time-smoke-plugin-abi tests/smoke_plugin_abi.cpp)
target_link_libraries(time-smoke-plugin-abi time-gameboy-interpreter-core)
add_test(NAME smoke-plugin-abi COMMAND time-smoke-plugin-abi)
add_library(time-test-c-executor-plugin MODULE tests/fixtures/test_executor_plugin.c)
set_target_properties(time-test-c-executor-plugin PROPERTIES PREFIX "")
add_library(time-test-missing-plugin-entrypoint MODULE
    tests/fixtures/test_missing_plugin_entrypoint.c)
set_target_properties(time-test-missing-plugin-entrypoint PROPERTIES PREFIX "")
add_library(time-test-malformed-executor-plugin MODULE
    tests/fixtures/test_malformed_executor_plugin.c)
set_target_properties(time-test-malformed-executor-plugin PROPERTIES PREFIX "")
add_executable(time-smoke-dynamic-plugin-module tests/smoke_dynamic_plugin_module.cpp)
target_link_libraries(time-smoke-dynamic-plugin-module
    time-gameboy-interpreter-core time-gamegear-core time-dynamic-plugin-loader)
add_test(NAME smoke-dynamic-plugin-module
    COMMAND time-smoke-dynamic-plugin-module
        $<TARGET_FILE:time-test-c-executor-plugin>
        $<TARGET_FILE:time-test-missing-plugin-entrypoint>
        $<TARGET_FILE:time-test-malformed-executor-plugin>)
add_library(time-test-nes-ir-plugin MODULE tests/fixtures/test_ir_plugin.c)
target_include_directories(time-test-nes-ir-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(time-test-nes-ir-plugin PRIVATE TEST_IR_NES=1)
set_target_properties(time-test-nes-ir-plugin PROPERTIES PREFIX "")
add_library(time-test-c-ir-plugin MODULE tests/fixtures/test_ir_plugin.c)
target_include_directories(time-test-c-ir-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(time-test-c-ir-plugin PROPERTIES PREFIX "")
add_library(time-test-throwing-ir-plugin MODULE tests/fixtures/test_throwing_ir_plugin.cpp)
target_include_directories(time-test-throwing-ir-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(time-test-throwing-ir-plugin PROPERTIES PREFIX "")
add_library(time-test-malformed-ir-plugin MODULE
    tests/fixtures/test_malformed_ir_plugin.c)
target_include_directories(time-test-malformed-ir-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(time-test-malformed-ir-plugin PROPERTIES PREFIX "")
add_library(time-test-incompatible-ir-plugin MODULE tests/fixtures/test_ir_plugin.c)
target_include_directories(time-test-incompatible-ir-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(time-test-incompatible-ir-plugin PRIVATE TEST_IR_ABI_VERSION=2u)
set_target_properties(time-test-incompatible-ir-plugin PROPERTIES PREFIX "")
add_library(time-test-ir-adapter-only-plugin MODULE tests/fixtures/test_ir_plugin.c)
target_include_directories(time-test-ir-adapter-only-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(time-test-ir-adapter-only-plugin PRIVATE TEST_IR_ADAPTER_ONLY=1)
set_target_properties(time-test-ir-adapter-only-plugin PROPERTIES PREFIX "")
add_library(time-test-ir-backend-only-plugin MODULE tests/fixtures/test_ir_plugin.c)
target_include_directories(time-test-ir-backend-only-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(time-test-ir-backend-only-plugin PRIVATE TEST_IR_BACKEND_ONLY=1)
set_target_properties(time-test-ir-backend-only-plugin PROPERTIES PREFIX "")
add_library(time-test-ir-missing-guard-plugin MODULE tests/fixtures/test_ir_plugin.c)
target_include_directories(time-test-ir-missing-guard-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(time-test-ir-missing-guard-plugin
    PRIVATE TEST_IR_OMIT_HELPER_GUARD=1)
set_target_properties(time-test-ir-missing-guard-plugin PROPERTIES PREFIX "")
add_library(time-test-ir-wrong-arch-abi-plugin MODULE tests/fixtures/test_ir_wrong_arch_abi_plugin.c)
target_include_directories(time-test-ir-wrong-arch-abi-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(time-test-ir-wrong-arch-abi-plugin
    PRIVATE TEST_IR_WRONG_ARCHITECTURE=0x5A8000FFu)
set_target_properties(time-test-ir-wrong-arch-abi-plugin PROPERTIES PREFIX "")
if(UNIX)
    add_executable(time-smoke-emulator-ir-cli tests/smoke_emulator_ir_cli.cpp)
    target_link_libraries(time-smoke-emulator-ir-cli time-machine-runtime-common)
    add_test(NAME smoke-emulator-ir-cli COMMAND time-smoke-emulator-ir-cli
        $<TARGET_FILE:timeEmulator>
        $<TARGET_FILE:time-test-c-ir-plugin>
        $<TARGET_FILE:time-test-malformed-ir-plugin>
        $<TARGET_FILE:time-test-incompatible-ir-plugin>
        $<TARGET_FILE:time-test-ir-wrong-arch-abi-plugin>
        $<TARGET_FILE:time-test-nes-ir-plugin>)
endif()
add_executable(time-smoke-dynamic-ir-module tests/smoke_dynamic_ir_module.cpp)
target_link_libraries(time-smoke-dynamic-ir-module
    time-dynamic-plugin-loader time-machine-runtime-common time-gamegear-core)
add_dependencies(time-smoke-dynamic-ir-module
    time-test-c-ir-plugin time-test-malformed-ir-plugin
    time-test-incompatible-ir-plugin time-test-ir-adapter-only-plugin
    time-test-ir-backend-only-plugin time-test-ir-missing-guard-plugin
    time-test-throwing-ir-plugin)
add_test(NAME smoke-dynamic-ir-module
    COMMAND time-smoke-dynamic-ir-module
        $<TARGET_FILE:time-test-c-ir-plugin>
        $<TARGET_FILE:time-test-malformed-ir-plugin>
        $<TARGET_FILE:time-test-incompatible-ir-plugin>
        $<TARGET_FILE:time-test-ir-adapter-only-plugin>
        $<TARGET_FILE:time-test-ir-backend-only-plugin>
        $<TARGET_FILE:time-test-ir-missing-guard-plugin>
        $<TARGET_FILE:time-test-throwing-ir-plugin>)
add_library(time-test-c-frontend-plugin MODULE tests/fixtures/test_frontend_plugin.c)
target_include_directories(time-test-c-frontend-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(time-test-c-frontend-plugin PROPERTIES PREFIX "")
add_executable(time-smoke-dynamic-frontend-module tests/smoke_dynamic_frontend_module.cpp)
target_link_libraries(time-smoke-dynamic-frontend-module
    time-gameboy-interpreter-core time-dynamic-plugin-loader)
add_test(NAME smoke-dynamic-frontend-module
    COMMAND time-smoke-dynamic-frontend-module $<TARGET_FILE:time-test-c-frontend-plugin>)
add_library(time-test-c-audio-output-plugin MODULE tests/fixtures/test_audio_output_plugin.c)
target_include_directories(time-test-c-audio-output-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(time-test-c-audio-output-plugin PROPERTIES PREFIX "")
add_library(time-test-c-audio-processor-plugin MODULE tests/fixtures/test_audio_processor_plugin.c)
target_include_directories(time-test-c-audio-processor-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(time-test-c-audio-processor-plugin PROPERTIES PREFIX "")
add_executable(time-smoke-dynamic-audio-processor tests/smoke_dynamic_audio_processor.cpp)
target_link_libraries(time-smoke-dynamic-audio-processor time-dynamic-plugin-loader time-machine-runtime-common)
add_test(NAME smoke-dynamic-audio-processor
    COMMAND time-smoke-dynamic-audio-processor $<TARGET_FILE:time-test-c-audio-processor-plugin>)
add_library(time-test-malformed-audio-output-plugin MODULE
    tests/fixtures/test_malformed_audio_output_plugin.c)
target_include_directories(time-test-malformed-audio-output-plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(time-test-malformed-audio-output-plugin PROPERTIES PREFIX "")
add_executable(time-smoke-dynamic-audio-output-module
    tests/smoke_dynamic_audio_output_module.cpp)
target_link_libraries(time-smoke-dynamic-audio-output-module
    time-gameboy-interpreter-core time-audio-output-loader)
add_test(NAME smoke-dynamic-audio-output-module
    COMMAND time-smoke-dynamic-audio-output-module
        $<TARGET_FILE:time-test-c-audio-output-plugin>
        $<TARGET_FILE:time-test-malformed-audio-output-plugin>)
if (TARGET time-glfw-frontend-plugin)
    add_executable(time-smoke-glfw-frontend-plugin tests/smoke_glfw_frontend_plugin.cpp)
    target_link_libraries(time-smoke-glfw-frontend-plugin time-frontend-loader)
    add_test(NAME smoke-glfw-frontend-plugin
        COMMAND time-smoke-glfw-frontend-plugin $<TARGET_FILE:time-glfw-frontend-plugin>)
endif()
add_executable(time-smoke-plugin-io tests/smoke_plugin_io.cpp)
target_link_libraries(time-smoke-plugin-io time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-plugin-io COMMAND time-smoke-plugin-io)
if (TARGET time-sdl-frontend-plugin)
    add_executable(time-smoke-sdl-frontend-plugin-api tests/smoke_sdl_frontend_plugin_api.cpp)
    target_link_libraries(time-smoke-sdl-frontend-plugin-api time-frontend-loader)
    add_test(NAME smoke-sdl-frontend-plugin-api COMMAND time-smoke-sdl-frontend-plugin-api)
    add_executable(time-smoke-sdl-frontend-plugin tests/smoke_sdl_frontend_plugin.cpp)
    target_link_libraries(time-smoke-sdl-frontend-plugin time-gameboy-interpreter-core time-frontend-loader time-simd-pixel-ops)
    add_test(NAME smoke-sdl-frontend-plugin COMMAND time-smoke-sdl-frontend-plugin)
    add_executable(time-smoke-sdl-frontend-gamegear tests/smoke_sdl_frontend_gamegear.cpp)
    target_link_libraries(time-smoke-sdl-frontend-gamegear time-gamegear-core time-frontend-loader)
    add_test(NAME smoke-sdl-frontend-gamegear COMMAND time-smoke-sdl-frontend-gamegear)
endif()
add_executable(time-smoke-audio-resampler tests/smoke_audio_resampler.cpp)
target_link_libraries(time-smoke-audio-resampler time-gameboy-interpreter-core)
add_test(NAME smoke-audio-resampler COMMAND time-smoke-audio-resampler)
add_executable(time-smoke-audio-engine tests/smoke_audio_engine.cpp)
target_link_libraries(time-smoke-audio-engine time-gameboy-interpreter-core)
add_test(NAME smoke-audio-engine COMMAND time-smoke-audio-engine)
add_executable(time-smoke-audio-kpi-status tests/smoke_audio_kpi_status.cpp)
add_test(NAME smoke-audio-kpi-status COMMAND time-smoke-audio-kpi-status)
add_executable(time-smoke-input-engine tests/smoke_input_engine.cpp)
add_test(NAME smoke-input-engine COMMAND time-smoke-input-engine)
add_executable(time-smoke-input-service tests/smoke_input_service.cpp)
add_test(NAME smoke-input-service COMMAND time-smoke-input-service)
if (TARGET time-sdl-frontend-plugin)
    add_executable(time-smoke-input-transport tests/smoke_input_transport.cpp)
    target_link_libraries(time-smoke-input-transport time-gameboy-interpreter-core time-frontend-loader)
    add_test(NAME smoke-input-transport COMMAND time-smoke-input-transport)
endif()
add_executable(time-smoke-input-fallback tests/smoke_input_fallback.cpp)
add_test(NAME smoke-input-fallback COMMAND time-smoke-input-fallback)
add_executable(time-smoke-emulator-config tests/smoke_emulator_config.cpp)
target_link_libraries(time-smoke-emulator-config time-emulator-config)
add_test(NAME smoke-emulator-config COMMAND time-smoke-emulator-config)
add_executable(time-smoke-diagnostics-json tests/smoke_diagnostics_json.cpp)
target_link_libraries(time-smoke-diagnostics-json time-machine-runtime-common)
add_test(NAME smoke-diagnostics-json COMMAND time-smoke-diagnostics-json)
add_test(NAME smoke-audio-occupancy-cli COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_audio_occupancy_cli.py $<TARGET_FILE:timeEmulator>)
set_tests_properties(smoke-audio-occupancy-cli PROPERTIES TIMEOUT 30)
add_executable(time-probe-nes tests/probe_nes_conformance.cpp)
target_link_libraries(time-probe-nes PRIVATE time-nes-core)

foreach(component IN ITEMS cpu cartridge ppu apu ir machine banking advanced mmc5 konami variants)
    add_executable(time-smoke-nes-${component} tests/smoke_nes_${component}.cpp)
    target_link_libraries(time-smoke-nes-${component} PRIVATE time-machine-factory)
    add_test(NAME smoke-nes-${component} COMMAND time-smoke-nes-${component})
endforeach()

add_executable(time-smoke-nes-mapper-machine tests/smoke_nes_mapper_machine.cpp)
target_link_libraries(time-smoke-nes-mapper-machine PRIVATE time-machine-factory)
add_test(NAME smoke-nes-mapper-machine COMMAND time-smoke-nes-mapper-machine)

add_executable(time-smoke-framework-parity tests/smoke_framework_parity.cpp)
target_link_libraries(time-smoke-framework-parity PRIVATE time-machine-factory)
add_test(NAME smoke-framework-parity COMMAND time-smoke-framework-parity)

add_executable(time-smoke-machine-factory tests/smoke_machine_factory.cpp)
target_link_libraries(time-smoke-machine-factory time-machine-factory)
add_test(NAME smoke-machine-factory COMMAND time-smoke-machine-factory)
add_executable(time-smoke-emulator-host tests/smoke_emulator_host.cpp)
target_link_libraries(time-smoke-emulator-host time-emulator-host)
add_test(NAME smoke-emulator-host COMMAND time-smoke-emulator-host)
add_executable(time-smoke-video-engine tests/smoke_video_engine.cpp)
target_link_libraries(time-smoke-video-engine time-gameboy-interpreter-core)
add_test(NAME smoke-video-engine COMMAND time-smoke-video-engine)
add_executable(time-smoke-video-engine-mailbox tests/smoke_video_engine_mailbox.cpp)
target_link_libraries(time-smoke-video-engine-mailbox time-gameboy-interpreter-core)
add_test(NAME smoke-video-engine-mailbox COMMAND time-smoke-video-engine-mailbox)
add_executable(time-smoke-video-service tests/smoke_video_service.cpp)
target_link_libraries(time-smoke-video-service time-gameboy-interpreter-core)
add_test(NAME smoke-video-service COMMAND time-smoke-video-service)
add_executable(time-smoke-video-transport tests/smoke_video_transport.cpp)
target_link_libraries(time-smoke-video-transport time-gameboy-interpreter-core time-headless-video-adapter)
add_test(NAME smoke-video-transport COMMAND time-smoke-video-transport)
add_executable(time-smoke-video-fallback tests/smoke_video_fallback.cpp)
target_link_libraries(time-smoke-video-fallback time-gameboy-interpreter-core)
add_test(NAME smoke-video-fallback COMMAND time-smoke-video-fallback)
add_executable(time-smoke-visual-override tests/smoke_visual_override.cpp)
target_link_libraries(time-smoke-visual-override time-gameboy-interpreter-core)
add_test(NAME smoke-visual-override COMMAND time-smoke-visual-override)
add_executable(time-smoke-visual-override-async-polling tests/smoke_visual_override_async_polling.cpp)
target_link_libraries(time-smoke-visual-override-async-polling time-gameboy-interpreter-core)
add_test(NAME smoke-visual-override-async-polling COMMAND time-smoke-visual-override-async-polling)
add_executable(time-smoke-visual-manifest-tests tests/visual_manifest_tests.cpp)
target_link_libraries(time-smoke-visual-manifest-tests time-gameboy-interpreter-core)
add_test(NAME visual_manifest_tests COMMAND time-smoke-visual-manifest-tests)
add_executable(time-smoke-visual-capture-tests tests/visual_capture_tests.cpp)
target_link_libraries(time-smoke-visual-capture-tests time-gameboy-interpreter-core)
add_test(NAME visual_capture_tests COMMAND time-smoke-visual-capture-tests)
add_executable(time-smoke-texture-pack-docs tests/smoke_texture_pack_docs.cpp)
target_link_libraries(time-smoke-texture-pack-docs time-gameboy-interpreter-core)
target_compile_definitions(time-smoke-texture-pack-docs PRIVATE PROTO_TIME_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME smoke_texture_pack_docs COMMAND time-smoke-texture-pack-docs)
add_executable(time-smoke-audio-service tests/smoke_audio_service.cpp)
target_link_libraries(time-smoke-audio-service time-gameboy-interpreter-core)
add_test(NAME smoke-audio-service COMMAND time-smoke-audio-service)
add_executable(time-smoke-audio-transport-batch-epoch tests/smoke_audio_transport_batch_epoch.cpp)
target_link_libraries(time-smoke-audio-transport-batch-epoch time-gameboy-interpreter-core time-audio-transport-plugin)
add_test(NAME smoke-audio-transport-batch-epoch COMMAND time-smoke-audio-transport-batch-epoch)
add_executable(time-smoke-audio-transport-lifecycle tests/smoke_audio_transport_lifecycle.cpp)
target_link_libraries(time-smoke-audio-transport-lifecycle PRIVATE Threads::Threads)
add_test(NAME smoke-audio-transport-lifecycle COMMAND time-smoke-audio-transport-lifecycle)
set_tests_properties(smoke-audio-transport-lifecycle PROPERTIES TIMEOUT 30)
add_executable(time-smoke-audio-startup-burst tests/smoke_audio_startup_burst.cpp)
target_link_libraries(time-smoke-audio-startup-burst PRIVATE Threads::Threads)
add_test(NAME smoke-audio-startup-burst COMMAND time-smoke-audio-startup-burst)
add_executable(time-smoke-lifecycle-epoch-barrier tests/smoke_lifecycle_epoch_barrier.cpp)
target_link_libraries(time-smoke-lifecycle-epoch-barrier time-gameboy-interpreter-core)
add_test(NAME smoke-lifecycle-epoch-barrier COMMAND time-smoke-lifecycle-epoch-barrier)
add_executable(time-smoke-lifecycle-coordinator tests/smoke_lifecycle_coordinator.cpp)
target_link_libraries(time-smoke-lifecycle-coordinator time-gameboy-interpreter-core)
add_test(NAME smoke-lifecycle-coordinator COMMAND time-smoke-lifecycle-coordinator)
add_executable(time-smoke-lifecycle-contract tests/smoke_lifecycle_contract.cpp)
target_link_libraries(time-smoke-lifecycle-contract time-gameboy-interpreter-core)
add_test(NAME smoke-lifecycle-contract COMMAND time-smoke-lifecycle-contract)
add_executable(time-smoke-audio-pipeline tests/smoke_audio_pipeline.cpp)
target_link_libraries(time-smoke-audio-pipeline time-gameboy-interpreter-core)
add_test(NAME smoke-audio-pipeline COMMAND time-smoke-audio-pipeline)
if (TARGET time-sdl-audio-output-plugin)
    add_executable(time-smoke-sdl-audio-output-module tests/smoke_sdl_audio_output_backend.cpp)
    target_link_libraries(time-smoke-sdl-audio-output-module
        time-gameboy-interpreter-core time-audio-output-loader)
    add_test(NAME smoke-sdl-audio-output-module COMMAND time-smoke-sdl-audio-output-module
        $<TARGET_FILE:time-sdl-audio-output-plugin>)
endif()
add_executable(time-smoke-dummy-audio-output tests/smoke_dummy_audio_output.cpp)
target_link_libraries(time-smoke-dummy-audio-output time-gameboy-interpreter-core time-dummy-audio-output)
add_test(NAME smoke-dummy-audio-output COMMAND time-smoke-dummy-audio-output)
add_executable(time-smoke-file-audio-output tests/smoke_file_audio_output.cpp)
target_link_libraries(time-smoke-file-audio-output time-gameboy-interpreter-core time-file-audio-output)
add_test(NAME smoke-file-audio-output COMMAND time-smoke-file-audio-output)
add_executable(time-smoke-apu-audio tests/smoke_apu_audio.cpp)
target_link_libraries(time-smoke-apu-audio time-gameboy-interpreter-core)
add_test(NAME smoke-apu-audio COMMAND time-smoke-apu-audio)
add_executable(time-smoke-machine-boot tests/smoke_machine_boot.cpp)
target_link_libraries(time-smoke-machine-boot time-gameboy-interpreter-core)
add_test(NAME smoke-machine-boot COMMAND time-smoke-machine-boot)
add_executable(time-smoke-gameboy-cartridge-save tests/smoke_gameboy_cartridge_save.cpp)
target_link_libraries(time-smoke-gameboy-cartridge-save time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-cartridge-save COMMAND time-smoke-gameboy-cartridge-save)
add_executable(time-smoke-gameboy-save-state tests/smoke_gameboy_save_state.cpp)
target_link_libraries(time-smoke-gameboy-save-state time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-save-state COMMAND time-smoke-gameboy-save-state)
add_executable(time-smoke-gameboy-save-state-staged tests/smoke_gameboy_save_state_staged.cpp)
target_link_libraries(time-smoke-gameboy-save-state-staged time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-save-state-staged COMMAND time-smoke-gameboy-save-state-staged)
add_executable(time-smoke-gameboy-mapper tests/smoke_gameboy_mapper.cpp)
target_link_libraries(time-smoke-gameboy-mapper time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-mapper COMMAND time-smoke-gameboy-mapper)
add_executable(time-smoke-gameboy-ppu tests/smoke_gameboy_ppu.cpp)
target_link_libraries(time-smoke-gameboy-ppu time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-ppu COMMAND time-smoke-gameboy-ppu)
add_executable(time-smoke-background-task-service tests/smoke_background_task_service.cpp)
target_link_libraries(time-smoke-background-task-service time-machine-runtime-common)
add_test(NAME smoke-background-task-service COMMAND time-smoke-background-task-service)

# Background thread pool smoke test (directly exercises the pool).
add_executable(time-smoke-background-thread-pool tests/smoke_background_thread_pool.cpp)
target_link_libraries(time-smoke-background-thread-pool time-machine-runtime-common)
add_test(NAME smoke-background-thread-pool COMMAND time-smoke-background-thread-pool)
add_executable(time-smoke-image-decode-pipeline tests/smoke_image_decode_pipeline.cpp)
target_link_libraries(time-smoke-image-decode-pipeline time-gameboy-interpreter-core)
add_test(NAME smoke-image-decode-pipeline COMMAND time-smoke-image-decode-pipeline)
add_executable(time-smoke-visual-override-decode-integration tests/smoke_visual_override_decode_integration.cpp)
target_link_libraries(time-smoke-visual-override-decode-integration time-gameboy-interpreter-core)
add_test(NAME smoke-visual-override-decode-integration COMMAND time-smoke-visual-override-decode-integration)

# HD texture replacement smoke test
add_executable(time-smoke-hd-texture-replacement tests/smoke_hd_texture_replacement.cpp)
target_link_libraries(time-smoke-hd-texture-replacement time-gameboy-interpreter-core time-emulator-host time-emulator-config)
add_test(NAME smoke-hd-texture-replacement COMMAND time-smoke-hd-texture-replacement)
add_executable(time-smoke-debug-snapshot-service tests/smoke_debug_snapshot_service.cpp)
target_link_libraries(time-smoke-debug-snapshot-service time-machine-runtime-common)
add_test(NAME smoke-debug-snapshot-service COMMAND time-smoke-debug-snapshot-service)
if (TARGET time-sdl-frontend-plugin)
    add_executable(time-smoke-debug-snapshot-sdl-plugin tests/smoke_debug_snapshot_sdl_plugin.cpp)
    target_link_libraries(time-smoke-debug-snapshot-sdl-plugin time-gamegear-core time-frontend-loader)
    add_test(NAME smoke-debug-snapshot-sdl-plugin COMMAND time-smoke-debug-snapshot-sdl-plugin)
endif()

if (UNIX AND NOT APPLE)
    set(time_dependency_reader_args)
    if(CMAKE_CROSSCOMPILING)
        list(APPEND time_dependency_reader_args "-DREADELF=${CMAKE_READELF}")
    endif()
    add_test(NAME smoke-time-emulator-no-sdl-dependency
        COMMAND ${CMAKE_COMMAND}
            -DEXECUTABLE=$<TARGET_FILE:timeEmulator>
            ${time_dependency_reader_args}
            -P ${CMAKE_SOURCE_DIR}/tests/check_no_sdl_dependency.cmake)
endif()

install(TARGETS timeEmulator RUNTIME DESTINATION bin)
if (TARGET time-sdl-frontend-plugin)
    install(TARGETS time-sdl-frontend-plugin LIBRARY DESTINATION bin)
endif()
if (TARGET time-sdl-audio-output-plugin)
    install(TARGETS time-sdl-audio-output-plugin LIBRARY DESTINATION bin)
endif()
if (TARGET time-glfw-frontend-plugin)
    install(TARGETS time-glfw-frontend-plugin LIBRARY DESTINATION bin)
endif()
add_executable(time-smoke-memory-map tests/smoke_memory_map.cpp)
target_link_libraries(time-smoke-memory-map time-gameboy-interpreter-core)
add_test(NAME smoke-memory-map COMMAND time-smoke-memory-map)
add_executable(time-smoke-runtime-context tests/smoke_runtime_context.cpp)
target_link_libraries(time-smoke-runtime-context time-gameboy-interpreter-core)
add_test(NAME smoke-runtime-context COMMAND time-smoke-runtime-context)
add_executable(time-smoke-opcode-table tests/smoke_opcode_table.cpp)
target_link_libraries(time-smoke-opcode-table time-gameboy-interpreter-core)
add_test(NAME smoke-opcode-table COMMAND time-smoke-opcode-table)
add_executable(time-smoke-interpreter-math-i8 tests/smoke_interpreter_math_i8.cpp)
target_link_libraries(time-smoke-interpreter-math-i8 time-gameboy-interpreter-core)
add_test(NAME smoke-interpreter-math-i8 COMMAND time-smoke-interpreter-math-i8)
add_executable(time-smoke-trace-executor tests/smoke_trace_executor.cpp)
target_link_libraries(time-smoke-trace-executor time-gameboy-interpreter-core)
add_test(NAME smoke-trace-executor COMMAND time-smoke-trace-executor)

add_executable(time-smoke-simd-pixel-ops tests/smoke_simd_pixel_ops.cpp)
target_link_libraries(time-smoke-simd-pixel-ops time-simd-pixel-ops)
add_test(NAME smoke-simd-pixel-ops COMMAND time-smoke-simd-pixel-ops)
add_executable(time-smoke-simd-pixel-ops-scalar tests/smoke_simd_pixel_ops.cpp)
target_compile_definitions(time-smoke-simd-pixel-ops-scalar PRIVATE BMMQ_EXPECT_SCALAR=1)
target_link_libraries(time-smoke-simd-pixel-ops-scalar time-simd-pixel-ops-scalar)
add_test(NAME smoke-simd-pixel-ops-scalar COMMAND time-smoke-simd-pixel-ops-scalar)

add_executable(time-perf-simd-pixel-ops tests/perf_simd_pixel_ops.cpp)
target_link_libraries(time-perf-simd-pixel-ops time-simd-pixel-ops)
add_test(NAME perf-simd-pixel-ops COMMAND time-perf-simd-pixel-ops)
set_tests_properties(perf-simd-pixel-ops PROPERTIES LABELS performance)

# Timing engine smoke test
add_executable(time-smoke-timing-engine tests/smoke_timing_engine.cpp)
target_link_libraries(time-smoke-timing-engine time-gameboy-interpreter-core)
add_test(NAME smoke-timing-engine COMMAND time-smoke-timing-engine)

add_executable(time-smoke-timing-service tests/smoke_timing_service.cpp)
target_link_libraries(time-smoke-timing-service time-gameboy-interpreter-core)
add_test(NAME smoke-timing-service COMMAND time-smoke-timing-service)

# Slim packets smoke test
add_executable(time-smoke-slim-packets tests/smoke_slim_packets.cpp)
add_executable(time-smoke-block-cache tests/smoke_block_cache.cpp)
target_link_libraries(time-smoke-block-cache time-gameboy-interpreter-core)
target_link_libraries(time-smoke-slim-packets time-gameboy-interpreter-core)
add_test(NAME smoke-slim-packets COMMAND time-smoke-slim-packets)
add_test(NAME smoke-block-cache COMMAND time-smoke-block-cache)

add_executable(time-smoke-execution-slice tests/smoke_execution_slice.cpp)
target_link_libraries(time-smoke-execution-slice time-gameboy-interpreter-core)
add_test(NAME smoke-execution-slice COMMAND time-smoke-execution-slice)

add_executable(time-smoke-intermediate-representation tests/smoke_intermediate_representation.cpp)
add_test(NAME smoke-intermediate-representation COMMAND time-smoke-intermediate-representation)

add_executable(time-smoke-gameboy-portable-ir tests/smoke_gameboy_portable_ir.cpp)
target_link_libraries(time-smoke-gameboy-portable-ir time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-portable-ir COMMAND time-smoke-gameboy-portable-ir)

add_executable(time-smoke-gameboy-ir-opcode-differential
    tests/smoke_gameboy_ir_opcode_differential.cpp)
target_link_libraries(time-smoke-gameboy-ir-opcode-differential
    time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-ir-opcode-differential
    COMMAND time-smoke-gameboy-ir-opcode-differential)
add_executable(time-smoke-gamegear-ir-opcode-differential
    tests/smoke_gamegear_ir_opcode_differential.cpp)
target_link_libraries(time-smoke-gamegear-ir-opcode-differential
    time-gamegear-core)
add_test(NAME smoke-gamegear-ir-opcode-differential
    COMMAND time-smoke-gamegear-ir-opcode-differential)

add_executable(time-smoke-gameboy-ir-boundary-corpus
    tests/smoke_gameboy_ir_boundary_corpus.cpp)
target_link_libraries(time-smoke-gameboy-ir-boundary-corpus
    time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-ir-boundary-corpus
    COMMAND time-smoke-gameboy-ir-boundary-corpus)

add_executable(time-smoke-gameboy-ir-block-backend
    tests/smoke_gameboy_ir_block_backend.cpp)
target_link_libraries(time-smoke-gameboy-ir-block-backend
    time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-ir-block-backend
    COMMAND time-smoke-gameboy-ir-block-backend)

add_executable(time-smoke-ir-execution-service tests/smoke_ir_execution_service.cpp)
target_link_libraries(time-smoke-ir-execution-service time-machine-runtime-common)
add_test(NAME smoke-ir-execution-service COMMAND time-smoke-ir-execution-service)

add_executable(time-smoke-gameboy-ir-adapter tests/smoke_gameboy_ir_adapter.cpp)
target_link_libraries(time-smoke-gameboy-ir-adapter time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-ir-adapter COMMAND time-smoke-gameboy-ir-adapter)

add_executable(time-smoke-gameboy-native-ir
    tests/smoke_gameboy_native_ir.cpp)
target_link_libraries(time-smoke-gameboy-native-ir
    time-gameboy-interpreter-core)
add_test(NAME smoke-gameboy-native-ir COMMAND time-smoke-gameboy-native-ir)

add_executable(time-perf-gameboy-block-cache tests/perf_gameboy_block_cache.cpp)
target_link_libraries(time-perf-gameboy-block-cache time-gameboy-interpreter-core)
add_test(NAME perf-gameboy-block-cache COMMAND time-perf-gameboy-block-cache)
set_tests_properties(perf-gameboy-block-cache PROPERTIES
    LABELS "performance;concurrency"
    TIMEOUT 120
)
add_executable(time-perf-gamegear-ir-dispatch
    tests/perf_gamegear_ir_dispatch.cpp)
target_link_libraries(time-perf-gamegear-ir-dispatch time-gamegear-core)
add_test(NAME perf-gamegear-ir-dispatch COMMAND time-perf-gamegear-ir-dispatch)
set_tests_properties(perf-gamegear-ir-dispatch PROPERTIES
    LABELS "performance;concurrency"
    TIMEOUT 120
)

# Save-state smoke tests for Game Boy memory map, APU, and input.
add_executable(time-smoke-memory-map-state tests/smoke_memory_map_state.cpp)
target_link_libraries(time-smoke-memory-map-state time-gameboy-interpreter-core)
add_test(NAME smoke-memory-map-state COMMAND time-smoke-memory-map-state)
add_executable(time-smoke-apu-state-roundtrip tests/smoke_apu_state_roundtrip.cpp)
target_link_libraries(time-smoke-apu-state-roundtrip time-gameboy-interpreter-core)
add_test(NAME smoke-apu-state-roundtrip COMMAND time-smoke-apu-state-roundtrip)
add_executable(time-smoke-input-state-roundtrip tests/smoke_input_state_roundtrip.cpp)
target_link_libraries(time-smoke-input-state-roundtrip time-gameboy-interpreter-core)
add_test(NAME smoke-input-state-roundtrip COMMAND time-smoke-input-state-roundtrip)

add_executable(time-smoke-host-region-checkpoint tests/smoke_host_region_checkpoint.cpp)
target_link_libraries(time-smoke-host-region-checkpoint time-space-analysis)
add_test(NAME smoke-host-region-checkpoint COMMAND time-smoke-host-region-checkpoint)

add_executable(time-smoke-modding tests/smoke_modding.cpp)
target_link_libraries(time-smoke-modding time-machine-runtime-common)
add_test(NAME smoke-modding COMMAND time-smoke-modding)
add_executable(time-smoke-mod-directory tests/smoke_mod_directory.cpp)
target_link_libraries(time-smoke-mod-directory time-machine-runtime-common)
add_test(NAME smoke-mod-directory COMMAND time-smoke-mod-directory)
add_executable(time-smoke-gamegear-mod-directory tests/smoke_gamegear_mod_directory.cpp)
target_link_libraries(time-smoke-gamegear-mod-directory time-machine-runtime-common)
add_test(NAME smoke-gamegear-mod-directory COMMAND time-smoke-gamegear-mod-directory)
add_library(time-test-native-mod MODULE tests/fixtures/test_native_mod.c)
add_executable(time-smoke-nes-mod tests/smoke_nes_mod.cpp)
target_link_libraries(time-smoke-nes-mod PRIVATE time-nes-core nlohmann_json::nlohmann_json)
add_dependencies(time-smoke-nes-mod time-test-native-mod)
add_test(NAME smoke-nes-mod COMMAND time-smoke-nes-mod $<TARGET_FILE:time-test-native-mod>)
add_executable(time-smoke-gamegear-native-trampoline tests/smoke_gamegear_native_trampoline.cpp)
target_link_libraries(time-smoke-gamegear-native-trampoline time-gamegear-core time-native-mod-loader)
add_dependencies(time-smoke-gamegear-native-trampoline time-test-native-mod)
add_test(NAME smoke-gamegear-native-trampoline COMMAND time-smoke-gamegear-native-trampoline
    $<TARGET_FILE:time-test-native-mod>)
add_library(time-test-transaction-native-mod MODULE tests/fixtures/test_native_mod.c)
target_compile_definitions(time-test-transaction-native-mod PRIVATE MOD_TEST_TRANSACTION_FAILURE=1 MOD_TEST_OBSERVER=1)
add_executable(time-smoke-native-mod-checkpoint tests/smoke_native_mod_checkpoint.cpp)
target_link_libraries(time-smoke-native-mod-checkpoint time-space-analysis)
add_dependencies(time-smoke-native-mod-checkpoint time-test-transaction-native-mod)
add_test(NAME smoke-native-mod-checkpoint COMMAND time-smoke-native-mod-checkpoint
    $<TARGET_FILE:time-test-transaction-native-mod>)
add_library(time-test-bad-native-mod MODULE tests/fixtures/test_native_mod.c)
target_compile_definitions(time-test-bad-native-mod PRIVATE MOD_TEST_ABI=999)
add_library(time-test-short-native-mod MODULE tests/fixtures/test_native_mod.c)
target_compile_definitions(time-test-short-native-mod PRIVATE MOD_TEST_SIZE=8)
add_library(time-test-null-native-mod MODULE tests/fixtures/test_native_mod.c)
target_compile_definitions(time-test-null-native-mod PRIVATE MOD_TEST_MISSING_CALLBACK=1)
add_library(time-test-failed-native-mod MODULE tests/fixtures/test_native_mod.c)
target_compile_definitions(time-test-failed-native-mod PRIVATE MOD_TEST_CREATE_FAIL=1)
add_executable(time-smoke-native-mod tests/smoke_native_mod.cpp)
target_link_libraries(time-smoke-native-mod time-native-mod-loader)
add_dependencies(time-smoke-native-mod time-test-native-mod time-test-bad-native-mod time-test-missing-plugin-entrypoint
    time-test-short-native-mod time-test-null-native-mod time-test-failed-native-mod)
add_test(NAME smoke-native-mod COMMAND time-smoke-native-mod
    $<TARGET_FILE:time-test-native-mod> $<TARGET_FILE:time-test-bad-native-mod>
    $<TARGET_FILE:time-test-missing-plugin-entrypoint> $<TARGET_FILE:time-test-short-native-mod>
    $<TARGET_FILE:time-test-null-native-mod> $<TARGET_FILE:time-test-failed-native-mod>)
add_executable(time-smoke-gameboy-native-trampoline tests/smoke_gameboy_native_trampoline.cpp)
target_link_libraries(time-smoke-gameboy-native-trampoline time-gameboy-interpreter-core)
add_dependencies(time-smoke-gameboy-native-trampoline time-test-native-mod)
add_test(NAME smoke-gameboy-native-trampoline COMMAND time-smoke-gameboy-native-trampoline
    $<TARGET_FILE:time-test-native-mod>)
add_executable(time-smoke-pokemon-species-registry tests/smoke_pokemon_species_registry.cpp)
target_link_libraries(time-smoke-pokemon-species-registry time-machine-runtime-common)
add_test(NAME smoke-pokemon-species-registry COMMAND time-smoke-pokemon-species-registry)

add_library(time-pokered-species-mod MODULE mods/pokered_species/species.c)
target_include_directories(time-pokered-species-mod PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_executable(time-smoke-pokered-species-module tests/smoke_pokered_species_module.cpp)
target_link_libraries(time-smoke-pokered-species-module time-native-mod-loader)
add_dependencies(time-smoke-pokered-species-module time-pokered-species-mod)
add_test(NAME smoke-pokered-species-module COMMAND time-smoke-pokered-species-module
    $<TARGET_FILE:time-pokered-species-mod>)
add_executable(time-smoke-pokered-species-patch tests/smoke_pokered_species_patch.cpp)
target_link_libraries(time-smoke-pokered-species-patch time-gameboy-interpreter-core)
# Optional copyrighted reference inputs are supplied locally, never downloaded or bundled.
set(TIME_POKERED_TEST_ROM "" CACHE FILEPATH "Local reference Red ROM for species patch integration test")
set(TIME_POKERED_TEST_MOD "${CMAKE_BINARY_DIR}/pokered-species-demo" CACHE PATH
    "New directory for the generated pokered title-species mod package")
if(TIME_POKERED_TEST_ROM AND Python3_Interpreter_FOUND)
    add_custom_command(
        OUTPUT "${TIME_POKERED_TEST_MOD}/manifest.json"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_pokered_species_mod.py"
            --rom "${TIME_POKERED_TEST_ROM}"
            --module "$<TARGET_FILE:time-pokered-species-mod>"
            --output "${TIME_POKERED_TEST_MOD}"
        DEPENDS time-pokered-species-mod
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_pokered_species_mod.py"
        VERBATIM)
    add_custom_target(time-pokered-species-package
        DEPENDS "${TIME_POKERED_TEST_MOD}/manifest.json")
    add_dependencies(time-smoke-pokered-species-patch time-pokered-species-package)
    add_test(NAME smoke-pokered-species-patch COMMAND time-smoke-pokered-species-patch
        "${TIME_POKERED_TEST_ROM}" "${TIME_POKERED_TEST_MOD}")
elseif(TIME_POKERED_TEST_ROM)
    message(WARNING "TIME_POKERED_TEST_ROM is set but Python 3 was not found; real-ROM package test is disabled")
endif()

add_executable(time-smoke-dma-tests tests/dma_tests.cpp)
target_link_libraries(time-smoke-dma-tests time-gameboy-interpreter-core)
add_test(NAME dma-completion-notification COMMAND time-smoke-dma-tests)

add_executable(time-smoke-vram-tests tests/vram_tests.cpp)
target_link_libraries(time-smoke-vram-tests time-gameboy-interpreter-core)
add_test(NAME auto-bank-switch-on-sprite-access COMMAND time-smoke-vram-tests)

# The test suite uses C assertions extensively. Keep those checks active in
# release-style configurations, including every performance gate.
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    get_property(BMMQ_ALL_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(bmmq_target IN LISTS BMMQ_ALL_TARGETS)
        if (bmmq_target MATCHES "^time-(smoke|perf)-")
            target_compile_options(${bmmq_target} PRIVATE -UNDEBUG)
        endif()
    endforeach()
endif()

add_library(time-test-native-observer MODULE tests/fixtures/test_native_mod.c)
target_include_directories(time-test-native-observer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(time-test-native-observer PRIVATE MOD_TEST_OBSERVER=1)
add_executable(time-smoke-native-observer tests/smoke_native_observer.cpp)
target_link_libraries(time-smoke-native-observer time-native-mod-loader time-gameboy-interpreter-core)
add_dependencies(time-smoke-native-observer time-test-native-observer time-test-native-mod)
add_test(NAME smoke-native-observer COMMAND time-smoke-native-observer $<TARGET_FILE:time-test-native-observer> $<TARGET_FILE:time-test-native-mod>)

target_compile_options(time-smoke-native-observer PRIVATE -UNDEBUG)

option(TIME_RIVER_XMB_TELEMETRY "Build optional River XMB native observation module" OFF)
if(TIME_RIVER_XMB_TELEMETRY AND UNIX)
    find_package(Threads REQUIRED)
    add_library(time-river-xmb-telemetry MODULE mods/river_xmb/Plugin.cpp)
    target_include_directories(time-river-xmb-telemetry PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(time-river-xmb-telemetry PRIVATE nlohmann_json::nlohmann_json OpenSSL::Crypto Threads::Threads)
    add_executable(time-smoke-river-xmb-telemetry tests/smoke_river_xmb_telemetry.cpp)
    target_link_libraries(time-smoke-river-xmb-telemetry PRIVATE time-native-mod-loader nlohmann_json::nlohmann_json OpenSSL::Crypto Threads::Threads)
    target_compile_options(time-smoke-river-xmb-telemetry PRIVATE -UNDEBUG)
    add_dependencies(time-smoke-river-xmb-telemetry time-river-xmb-telemetry)
    add_test(NAME smoke-river-xmb-telemetry COMMAND time-smoke-river-xmb-telemetry $<TARGET_FILE:time-river-xmb-telemetry>)
endif()

# S.P.A.C.E. is an internal analysis component; no plugin ABI changes.
add_test(NAME smoke-nes-cli COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_nes_cli.py $<TARGET_FILE:timeEmulator>)
add_test(NAME smoke-feature-completion COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_feature_completion.py)
find_package(Threads REQUIRED)
add_library(time-space-analysis STATIC space/Porting.cpp space/Execution.cpp space/Analysis.cpp space/CoreAdapter.cpp space/Project.cpp space/Session.cpp space/Exploration.cpp space/Meaning.cpp space/Viewer.cpp)
target_link_libraries(time-space-analysis PUBLIC time-nes-core time-gameboy-interpreter-core time-gamegear-core nlohmann_json::nlohmann_json OpenSSL::Crypto Threads::Threads)
add_executable(time-space space/main.cpp)
target_link_libraries(time-space PRIVATE time-space-analysis)
target_link_libraries(timeEmulator PRIVATE time-space-analysis)
add_executable(time-smoke-nes-space tests/smoke_nes_space.cpp)
target_link_libraries(time-smoke-nes-space PRIVATE time-space-analysis)
target_compile_options(time-smoke-nes-space PRIVATE -UNDEBUG)
add_test(NAME smoke-nes-space COMMAND time-smoke-nes-space)
add_executable(time-smoke-space tests/smoke_space.cpp)
target_link_libraries(time-smoke-space PRIVATE time-space-analysis)
add_test(NAME smoke-space COMMAND time-smoke-space)
if(Python3_Interpreter_FOUND)
    add_test(NAME smoke-space-cli COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_space_cli.py $<TARGET_FILE:time-space> $<TARGET_FILE:timeEmulator>)
endif()
add_executable(time-smoke-space-execution tests/smoke_space_execution.cpp)
target_link_libraries(time-smoke-space-execution PRIVATE time-space-analysis)
add_test(NAME smoke-space-execution COMMAND time-smoke-space-execution)
add_executable(time-smoke-space-gamegear tests/smoke_space_gamegear.cpp)
target_link_libraries(time-smoke-space-gamegear PRIVATE time-space-analysis)
add_test(NAME smoke-space-gamegear COMMAND time-smoke-space-gamegear)
add_executable(time-smoke-space-cartridge-ram tests/smoke_space_cartridge_ram.cpp)
target_link_libraries(time-smoke-space-cartridge-ram PRIVATE time-space-analysis)
add_test(NAME smoke-space-cartridge-ram COMMAND time-smoke-space-cartridge-ram)
add_executable(time-smoke-space-exploration tests/smoke_space_exploration.cpp)
target_link_libraries(time-smoke-space-exploration PRIVATE time-space-analysis)
add_test(NAME smoke-space-exploration COMMAND time-smoke-space-exploration)
add_executable(time-smoke-space-meaning tests/smoke_space_meaning.cpp)
target_link_libraries(time-smoke-space-meaning PRIVATE time-space-analysis)
add_test(NAME smoke-space-meaning COMMAND time-smoke-space-meaning)

add_executable(time-smoke-space-analysis tests/smoke_space_analysis.cpp)
target_link_libraries(time-smoke-space-analysis PRIVATE time-space-analysis)
add_test(NAME smoke-space-analysis COMMAND time-smoke-space-analysis)

if(Python3_Interpreter_FOUND)
    add_test(NAME smoke-space-analysis-cli COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_space_analysis_cli.py $<TARGET_FILE:time-space>)
endif()

# Stage-5 fixture tooling; reference libretro harnesses remain separate processes.
if(Python3_Interpreter_FOUND)
    add_test(NAME smoke-libretro-discovery COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_libretro_discovery.py)
endif()
add_executable(time-space-port-capture tests/space_port_capture.cpp)
target_link_libraries(time-space-port-capture PRIVATE time-space-analysis)
add_executable(time-space-port-state tests/space_port_state.cpp)
target_link_libraries(time-space-port-state PRIVATE time-space-analysis time-gamegear-core)
if(Python3_Interpreter_FOUND)
    add_test(NAME smoke-space-port COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_space_port.py $<TARGET_FILE:time-space>)
    set_tests_properties(smoke-space-port PROPERTIES SKIP_RETURN_CODE 77)
endif()
if(Python3_Interpreter_FOUND)
    add_test(NAME smoke-space-port-proof COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_space_port_proof.py $<TARGET_FILE:time-space>
        $<TARGET_FILE:time-space-port-capture> $<TARGET_FILE:time-space-port-state>)
    set_tests_properties(smoke-space-port-proof PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
    add_test(NAME smoke-space-port-nes COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_space_port_nes.py $<TARGET_FILE:time-space>)
    set_tests_properties(smoke-space-port-nes PROPERTIES TIMEOUT 90)
    add_test(NAME smoke-space-port-reverse-proof COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_space_port_proof.py $<TARGET_FILE:time-space>
        $<TARGET_FILE:time-space-port-capture> $<TARGET_FILE:time-space-port-state> gamegear)
    set_tests_properties(smoke-space-port-reverse-proof PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
endif()

# Dedicated machine-lane debugger with an owned DAP transport boundary.
add_library(time-debug-dap STATIC machine/plugins/debug/adapters/DapAdapter.cpp)
target_link_libraries(time-debug-dap PUBLIC time-space-analysis)
add_executable(time-debugger machine/plugins/debug/main.cpp)
target_link_libraries(time-debugger PRIVATE time-debug-dap time-nes-core Threads::Threads)
add_executable(time-smoke-debug-service tests/smoke_debug_service.cpp)
target_link_libraries(time-smoke-debug-service PRIVATE time-nes-core time-gameboy-interpreter-core time-gamegear-core Threads::Threads)
add_test(NAME smoke-debug-service COMMAND time-smoke-debug-service)
add_executable(time-smoke-debug-transport tests/smoke_debug_transport.cpp)
target_link_libraries(time-smoke-debug-transport PRIVATE time-debug-dap)
add_test(NAME smoke-debug-transport COMMAND time-smoke-debug-transport)
if(Python3_Interpreter_FOUND)
    add_test(NAME smoke-debug-dap-cli COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_debug_dap_cli.py $<TARGET_FILE:time-debugger>)
    set_tests_properties(smoke-debug-dap-cli PROPERTIES TIMEOUT 60)
endif()

include(tools/cmake/Scripting.cmake)

# Native host event collection is separate from machine-boundary input sampling.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(time-linux-controller STATIC machine/plugins/input/adapters/LinuxController.cpp)
    target_include_directories(time-linux-controller PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(time-linux-controller PUBLIC Threads::Threads)
    target_link_libraries(timeEmulator PRIVATE time-linux-controller)
    target_compile_definitions(timeEmulator PRIVATE TIME_HAS_LINUX_CONTROLLER=1)
    add_executable(time-smoke-linux-controller tests/smoke_linux_controller.cpp)
    target_link_libraries(time-smoke-linux-controller PRIVATE time-linux-controller time-gameboy-interpreter-core time-gamegear-core time-nes-core)
    add_test(NAME smoke-linux-controller COMMAND time-smoke-linux-controller)
    set_tests_properties(smoke-linux-controller PROPERTIES TIMEOUT 60)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(time-frame-lockstep STATIC machine/plugins/input/netplay/LockstepEngine.cpp
        machine/plugins/input/netplay/LockstepService.cpp machine/plugins/input/netplay/RemoteTransport.cpp)
    target_link_libraries(time-frame-lockstep PUBLIC time-space-analysis Threads::Threads)
    add_custom_target(time-netplay-source-binding
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_feature_completion.py
            --source-header ${CMAKE_CURRENT_BINARY_DIR}/generated/time_netplay_source.hpp --summary
        BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/generated/time_netplay_source.hpp
        VERBATIM)
    add_executable(time-netplay machine/plugins/input/netplay/main.cpp)
    target_link_libraries(time-netplay PRIVATE time-frame-lockstep)
    add_dependencies(time-netplay time-netplay-source-binding)
    add_executable(time-smoke-netplay tests/smoke_netplay.cpp)
    target_link_libraries(time-smoke-netplay PRIVATE time-frame-lockstep)
    add_test(NAME smoke-netplay COMMAND time-smoke-netplay)
    add_executable(time-smoke-netplay-transport tests/smoke_netplay_transport.cpp)
    target_link_libraries(time-smoke-netplay-transport PRIVATE time-frame-lockstep)
    add_test(NAME smoke-netplay-transport COMMAND time-smoke-netplay-transport)
    add_test(NAME smoke-netplay-cli COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_netplay_cli.py $<TARGET_FILE:time-netplay>)
    set_tests_properties(smoke-netplay smoke-netplay-transport PROPERTIES TIMEOUT 60)
    set_tests_properties(smoke-netplay-cli PROPERTIES TIMEOUT 300)
endif()

include(tools/cmake/Browser.cmake)
include(tools/cmake/VisualAuthoring.cmake)
include(tools/cmake/MachineProviders.cmake)

# Opt-in research corpus; the smoke check validates accounting and backend parity.
add_executable(time-measure-acceleration-corpus tests/measure_acceleration_corpus.cpp)
target_link_libraries(time-measure-acceleration-corpus PRIVATE time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-acceleration-corpus COMMAND time-measure-acceleration-corpus --smoke)

# Whole-block emission pilot. Compilation uses the selected host compiler and
# runs outside execution; no production policy or external IR ABI is changed.
add_library(time-research-whole-block-emitter STATIC inst_cycle/research/WholeBlockEmitter.cpp)
target_include_directories(time-research-whole-block-emitter PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_executable(time-emit-research-blocks tools/emit_research_blocks.cpp)
target_link_libraries(time-emit-research-blocks PRIVATE time-research-whole-block-emitter time-gameboy-interpreter-core time-gamegear-core)
set(TIME_RESEARCH_BLOCK_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/research-whole-blocks.cpp)
add_custom_command(OUTPUT ${TIME_RESEARCH_BLOCK_SOURCE}
    COMMAND time-emit-research-blocks ${TIME_RESEARCH_BLOCK_SOURCE}
    DEPENDS time-emit-research-blocks
    VERBATIM)
add_library(time-research-whole-blocks STATIC ${TIME_RESEARCH_BLOCK_SOURCE})
target_include_directories(time-research-whole-blocks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_executable(time-smoke-research-whole-block tests/smoke_research_whole_block.cpp)
target_link_libraries(time-smoke-research-whole-block PRIVATE time-research-whole-blocks time-research-whole-block-emitter time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-research-whole-block COMMAND time-smoke-research-whole-block)
set_tests_properties(smoke-research-whole-block PROPERTIES TIMEOUT 60)

target_sources(time-machine-runtime-common PRIVATE inst_cycle/research/MachineBlock.cpp)
add_executable(time-smoke-research-machine-block tests/smoke_research_machine_block.cpp)
target_link_libraries(time-smoke-research-machine-block PRIVATE time-research-whole-blocks time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-research-machine-block COMMAND time-smoke-research-machine-block)
set_tests_properties(smoke-research-machine-block PROPERTIES TIMEOUT 120)
add_executable(time-smoke-research-machine-boundaries tests/smoke_research_machine_boundaries.cpp)
target_link_libraries(time-smoke-research-machine-boundaries PRIVATE time-research-whole-blocks time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-research-machine-boundaries COMMAND time-smoke-research-machine-boundaries)
set_tests_properties(smoke-research-machine-boundaries PROPERTIES TIMEOUT 120)

add_executable(time-measure-whole-block-corpus tests/measure_whole_block_corpus.cpp)
target_link_libraries(time-measure-whole-block-corpus PRIVATE time-research-whole-blocks time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-whole-block-corpus COMMAND time-measure-whole-block-corpus --smoke)
set_tests_properties(smoke-whole-block-corpus PROPERTIES TIMEOUT 120)
add_test(NAME smoke-acceleration-report-tool
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/test_measure_acceleration.py)
add_test(NAME smoke-x86-acceleration-acceptance-tool
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/test_x86_acceleration_acceptance.py)

# Repository-owned standalone game corpus. ROMs and emitted blocks are generated
# together with the host WLA toolchain, also for QEMU cross builds. Missing tools
# remain a failing/not-run check; they never publish passing ROM evidence.
find_program(TIME_WLA_GB wla-gb)
find_program(TIME_WLA_Z80 wla-z80)
find_program(TIME_WLALINK wlalink)
if(TIME_WLA_GB AND TIME_WLA_Z80 AND TIME_WLALINK)
    set(TIME_ROM_CORPUS_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/acceleration-roms)
    set(TIME_ROM_CORPUS_MANIFEST ${TIME_ROM_CORPUS_DIRECTORY}/rom-corpus.json)
    set(TIME_ROM_CORPUS_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/research-rom-blocks.cpp)
    set(TIME_ROM_CORPUS_INPUTS tools/build_acceleration_roms.py tests/fixtures/acceleration/rom-corpus.json)
    foreach(fixture port-game port-reverse-game)
        foreach(input build.py ledger.py assets.py state.inc game.gb.asm game.gg.asm gameplay.gb.inc gameplay.gg.inc scenarios.json)
            list(APPEND TIME_ROM_CORPUS_INPUTS tests/fixtures/space/${fixture}/${input})
        endforeach()
    endforeach()
    add_custom_command(OUTPUT ${TIME_ROM_CORPUS_MANIFEST}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_acceleration_roms.py ${TIME_ROM_CORPUS_DIRECTORY}
        DEPENDS ${TIME_ROM_CORPUS_INPUTS}
        VERBATIM)
    add_executable(time-emit-research-rom-blocks tools/emit_research_rom_blocks.cpp)
    target_link_libraries(time-emit-research-rom-blocks PRIVATE time-research-whole-block-emitter time-gameboy-interpreter-core time-gamegear-core)
    add_custom_command(OUTPUT ${TIME_ROM_CORPUS_SOURCE}
        COMMAND time-emit-research-rom-blocks ${TIME_ROM_CORPUS_MANIFEST} ${TIME_ROM_CORPUS_SOURCE}
        DEPENDS time-emit-research-rom-blocks ${TIME_ROM_CORPUS_MANIFEST}
        VERBATIM)
    add_library(time-research-rom-blocks STATIC ${TIME_ROM_CORPUS_SOURCE})
    target_include_directories(time-research-rom-blocks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    add_executable(time-measure-whole-block-roms tests/measure_whole_block_roms.cpp)
    target_link_libraries(time-measure-whole-block-roms PRIVATE time-research-rom-blocks time-gameboy-interpreter-core time-gamegear-core)
    set(TIME_EXPANDED_ROM_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/acceleration-expanded-roms)
    set(TIME_EXPANDED_ROM_MANIFEST ${TIME_EXPANDED_ROM_DIRECTORY}/rom-corpus.json)
    set(TIME_EXPANDED_ROM_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/research-expanded-rom-blocks.cpp)
    add_custom_command(OUTPUT ${TIME_EXPANDED_ROM_MANIFEST}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_acceleration_roms.py ${TIME_EXPANDED_ROM_DIRECTORY} --expanded
        DEPENDS ${TIME_ROM_CORPUS_INPUTS} VERBATIM)
    add_custom_command(OUTPUT ${TIME_EXPANDED_ROM_SOURCE}
        COMMAND time-emit-research-rom-blocks ${TIME_EXPANDED_ROM_MANIFEST} ${TIME_EXPANDED_ROM_SOURCE} --expanded
        DEPENDS time-emit-research-rom-blocks ${TIME_EXPANDED_ROM_MANIFEST} VERBATIM)
    add_library(time-research-expanded-rom-blocks STATIC ${TIME_EXPANDED_ROM_SOURCE})
    target_include_directories(time-research-expanded-rom-blocks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    add_executable(time-measure-acceleration-experiments tests/measure_acceleration_experiments.cpp)
    target_link_libraries(time-measure-acceleration-experiments PRIVATE time-research-expanded-rom-blocks time-research-rom-blocks time-gameboy-interpreter-core time-gamegear-core)
    # Full factorial screening is intentionally explicit, not part of every CTest.
    # A small dedicated regression below exercises the same research helpers.
    add_test(NAME smoke-whole-block-roms COMMAND time-measure-whole-block-roms --smoke)
    set_tests_properties(smoke-whole-block-roms PROPERTIES TIMEOUT 600)
else()
    message(WARNING "Standalone ROM acceleration corpus not run: WLA-GB, WLA-Z80 and WLA-Link are required")
    add_test(NAME smoke-whole-block-roms COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_acceleration_roms.py --check-tools)
endif()

add_executable(time-measure-acceleration-synthetic-experiments tests/measure_acceleration_synthetic_experiments.cpp)
target_link_libraries(time-measure-acceleration-synthetic-experiments PRIVATE time-research-whole-blocks time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-acceleration-direct-synthetic COMMAND time-measure-acceleration-synthetic-experiments --smoke)
set_tests_properties(smoke-acceleration-direct-synthetic PROPERTIES TIMEOUT 120)

add_executable(time-emit-research-extended-blocks tools/emit_research_extended_blocks.cpp)
target_link_libraries(time-emit-research-extended-blocks PRIVATE time-research-whole-block-emitter time-gameboy-interpreter-core time-gamegear-core)
set(TIME_EXTENDED_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/research-extended-fixtures.cpp)
add_custom_command(OUTPUT ${TIME_EXTENDED_SOURCE}
    COMMAND time-emit-research-extended-blocks ${TIME_EXTENDED_SOURCE}
    DEPENDS time-emit-research-extended-blocks VERBATIM)
add_executable(time-smoke-acceleration-extended tests/smoke_acceleration_extended.cpp ${TIME_EXTENDED_SOURCE})
target_link_libraries(time-smoke-acceleration-extended PRIVATE time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-acceleration-extended COMMAND time-smoke-acceleration-extended)
set_tests_properties(smoke-acceleration-extended PROPERTIES TIMEOUT 120)
add_test(NAME smoke-acceleration-experiments-report COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_acceleration_experiments.py)

# Diagnostic objects override archive machine/factory objects in this executable.
# Clocks and phase counters are compiled only here, never into throughput cores.
if(TARGET time-research-expanded-rom-blocks)
    add_executable(time-diagnose-acceleration-experiments
        tests/measure_acceleration_experiments.cpp
        cores/gameboy/GameBoyMachine.cpp cores/gamegear/GameGearMachine.cpp
        inst_cycle/research/MachineBlock.cpp
        ${TIME_RESEARCH_BLOCK_SOURCE} ${TIME_ROM_CORPUS_SOURCE} ${TIME_EXPANDED_ROM_SOURCE})
    target_compile_definitions(time-diagnose-acceleration-experiments PRIVATE TIME_RESEARCH_PHASES=1)
    target_link_libraries(time-diagnose-acceleration-experiments PRIVATE time-gameboy-interpreter-core time-gamegear-core)
endif()
add_executable(time-smoke-research-remap tests/smoke_research_remap.cpp)
target_link_libraries(time-smoke-research-remap PRIVATE time-research-whole-blocks time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-research-remap COMMAND time-smoke-research-remap)
add_test(NAME smoke-acceleration-criteria-v2 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_acceleration_criteria_v2.py)

# Active-only phase attribution, isolated from normal throughput binaries.
add_executable(time-diagnose-acceleration-active
    tests/diagnose_acceleration_active.cpp
    cores/gameboy/GameBoyMachine.cpp cores/gamegear/GameGearMachine.cpp
    inst_cycle/research/MachineBlock.cpp ${TIME_RESEARCH_BLOCK_SOURCE})
target_compile_definitions(time-diagnose-acceleration-active PRIVATE TIME_RESEARCH_PHASES=1)
target_link_libraries(time-diagnose-acceleration-active PRIVATE time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-acceleration-active-diagnostics COMMAND time-diagnose-acceleration-active --smoke)
set_tests_properties(smoke-acceleration-active-diagnostics PROPERTIES TIMEOUT 120)

add_test(NAME smoke-active-phase-report COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_active_phase_diagnostics.py)

# Same source/flags/artifact layout, with the original guard metadata search.
add_executable(time-measure-acceleration-guard-reference
    tests/measure_acceleration_synthetic_experiments.cpp
    cores/gameboy/GameBoyMachine.cpp cores/gamegear/GameGearMachine.cpp
    inst_cycle/research/MachineBlock.cpp ${TIME_RESEARCH_BLOCK_SOURCE})
target_compile_definitions(time-measure-acceleration-guard-reference PRIVATE TIME_RESEARCH_REFERENCE_GUARDS=1)
target_link_libraries(time-measure-acceleration-guard-reference PRIVATE time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-acceleration-guard-reference COMMAND time-measure-acceleration-guard-reference --smoke)
set_tests_properties(smoke-acceleration-guard-reference PROPERTIES TIMEOUT 120)

# Independent mapped-view candidate, retaining reference metadata lookup.
add_executable(time-measure-acceleration-code-view
    tests/measure_acceleration_synthetic_experiments.cpp
    cores/gameboy/GameBoyMachine.cpp cores/gamegear/GameGearMachine.cpp
    inst_cycle/research/MachineBlock.cpp ${TIME_RESEARCH_BLOCK_SOURCE})
target_compile_definitions(time-measure-acceleration-code-view PRIVATE TIME_RESEARCH_REFERENCE_GUARDS=1 TIME_RESEARCH_CONTIGUOUS_CODE_VIEW=1)
target_link_libraries(time-measure-acceleration-code-view PRIVATE time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-acceleration-code-view COMMAND time-measure-acceleration-code-view --smoke)
set_tests_properties(smoke-acceleration-code-view PROPERTIES TIMEOUT 120)
add_executable(time-smoke-code-view tests/smoke_code_view.cpp ${TIME_RESEARCH_BLOCK_SOURCE})
target_link_libraries(time-smoke-code-view PRIVATE time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-code-view COMMAND time-smoke-code-view)

add_executable(time-smoke-code-view-boundaries
    tests/smoke_research_machine_boundaries.cpp
    cores/gameboy/GameBoyMachine.cpp cores/gamegear/GameGearMachine.cpp
    inst_cycle/research/MachineBlock.cpp ${TIME_RESEARCH_BLOCK_SOURCE})
target_compile_definitions(time-smoke-code-view-boundaries PRIVATE TIME_RESEARCH_REFERENCE_GUARDS=1 TIME_RESEARCH_CONTIGUOUS_CODE_VIEW=1)
target_link_libraries(time-smoke-code-view-boundaries PRIVATE time-gameboy-interpreter-core time-gamegear-core)
add_test(NAME smoke-code-view-boundaries COMMAND time-smoke-code-view-boundaries)

# Isolated equivalent-work invocation experiment. No default/core policy change.
# One override archive is shared by the measurement and boundary executables.
# Link it before the ordinary core archives so machine definitions stay isolated.
add_library(time-research-typed-invocation STATIC
    cores/gameboy/GameBoyMachine.cpp cores/gamegear/GameGearMachine.cpp
    inst_cycle/research/MachineBlock.cpp ${TIME_RESEARCH_BLOCK_SOURCE})
add_dependencies(time-research-typed-invocation time-research-whole-blocks)
target_include_directories(time-research-typed-invocation PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_definitions(time-research-typed-invocation PUBLIC TIME_RESEARCH_TYPED_INVOCATION=1)
set_property(TARGET time-research-typed-invocation PROPERTY INTERPROCEDURAL_OPTIMIZATION FALSE)
target_link_libraries(time-research-typed-invocation PUBLIC time-gameboy-interpreter-core time-gamegear-core)
add_executable(time-measure-invocation-specialization tests/measure_invocation_specialization.cpp tests/InvocationHookControl.cpp)
add_executable(time-smoke-invocation-boundaries tests/smoke_research_machine_boundaries.cpp)
add_executable(time-smoke-invocation-machine-block tests/smoke_research_machine_block.cpp)
foreach(invocation_target IN ITEMS time-measure-invocation-specialization time-smoke-invocation-boundaries time-smoke-invocation-machine-block)
    target_link_libraries(${invocation_target} PRIVATE time-research-typed-invocation)
    set_property(TARGET ${invocation_target} PROPERTY INTERPROCEDURAL_OPTIMIZATION FALSE)
endforeach()
add_test(NAME smoke-invocation-specialization COMMAND time-measure-invocation-specialization --smoke)
add_test(NAME smoke-invocation-boundaries COMMAND time-smoke-invocation-boundaries)
add_test(NAME smoke-invocation-machine-block COMMAND time-smoke-invocation-machine-block)
set_tests_properties(smoke-invocation-specialization smoke-invocation-boundaries smoke-invocation-machine-block PROPERTIES TIMEOUT 180)
add_test(NAME smoke-invocation-report COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_invocation_specialization.py)
add_executable(time-smoke-invocation-contract tests/smoke_invocation_contract.cpp)
target_include_directories(time-smoke-invocation-contract PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(time-smoke-invocation-contract PRIVATE time-research-typed-invocation)
add_test(NAME smoke-invocation-contract COMMAND time-smoke-invocation-contract)

# B: concrete-host Game Gear screen; A and ordinary backends remain controls.
add_test(NAME smoke-concrete-gamegear COMMAND time-measure-invocation-specialization --concrete-gamegear --smoke)
set_tests_properties(smoke-concrete-gamegear PROPERTIES TIMEOUT 180)
foreach(concrete_case IN ITEMS boundaries machine-block)
    add_executable(time-smoke-concrete-${concrete_case} tests/smoke_concrete_gamegear.cpp)
    target_link_libraries(time-smoke-concrete-${concrete_case} PRIVATE time-research-typed-invocation)
    set_property(TARGET time-smoke-concrete-${concrete_case} PROPERTY INTERPROCEDURAL_OPTIMIZATION FALSE)
    add_test(NAME smoke-concrete-${concrete_case} COMMAND time-smoke-concrete-${concrete_case})
    set_tests_properties(smoke-concrete-${concrete_case} PROPERTIES TIMEOUT 180)
endforeach()
target_compile_definitions(time-smoke-concrete-boundaries PRIVATE TIME_RESEARCH_CONCRETE_BOUNDARIES=1)

# D: isolated event-aware HALT pilot, shared by every eligible backend.
add_library(time-research-halt-advance STATIC cores/gamegear/GameGearMachine.cpp cores/gameboy/GameBoyMachine.cpp)
target_compile_definitions(time-research-halt-advance PUBLIC TIME_RESEARCH_HALTED_ADVANCE=1)
target_link_libraries(time-research-halt-advance PUBLIC time-gamegear-core time-gameboy-interpreter-core time-research-whole-blocks)
set_property(TARGET time-research-halt-advance PROPERTY INTERPROCEDURAL_OPTIMIZATION FALSE)
add_executable(time-smoke-halted-advance tests/smoke_halted_advance.cpp)
target_link_libraries(time-smoke-halted-advance PRIVATE time-research-halt-advance)
add_test(NAME smoke-halted-advance COMMAND time-smoke-halted-advance)
set_tests_properties(smoke-halted-advance PROPERTIES TIMEOUT 180)
add_executable(time-smoke-halted-advance-gameboy tests/smoke_halted_advance_gameboy.cpp)
target_link_libraries(time-smoke-halted-advance-gameboy PRIVATE time-research-halt-advance)
add_test(NAME smoke-halted-advance-gameboy COMMAND time-smoke-halted-advance-gameboy)
set_tests_properties(smoke-halted-advance-gameboy PROPERTIES TIMEOUT 180)

if(TARGET time-research-rom-blocks)
    add_executable(time-measure-halted-runtime tests/measure_halted_runtime.cpp)
    target_link_libraries(time-measure-halted-runtime PRIVATE time-research-halt-advance time-research-rom-blocks)
    add_test(NAME smoke-halted-runtime COMMAND time-measure-halted-runtime --smoke)
    set_tests_properties(smoke-halted-runtime PROPERTIES TIMEOUT 600)
endif()

add_executable(time-perf-halted-scheduling-video tests/perf_halted_scheduling_video.cpp)
target_link_libraries(time-perf-halted-scheduling-video PRIVATE time-research-halt-advance)
add_test(NAME perf_halted_scheduling_video COMMAND time-perf-halted-scheduling-video)
set_tests_properties(perf_halted_scheduling_video PROPERTIES TIMEOUT 120)

add_test(NAME smoke-halted-runtime-report COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_halted_runtime.py)

add_executable(time-smoke-halted-fifo tests/smoke_halted_fifo.cpp)
target_link_libraries(time-smoke-halted-fifo PRIVATE time-research-halt-advance)
add_test(NAME smoke-halted-fifo COMMAND time-smoke-halted-fifo)
set_tests_properties(smoke-halted-fifo PROPERTIES TIMEOUT 180)
