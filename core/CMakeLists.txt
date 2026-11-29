# Portable DSP core: no JUCE, no OS dependencies.
set(MI ${CMAKE_CURRENT_LIST_DIR}/../third_party/mi)

add_library(mmfx_core STATIC
  chain.cpp
  modules/drive.cpp
  modules/filter.cpp
  modules/warps_module.cpp
  modules/rings_module.cpp
  modules/beads_module.cpp
  # Mutable Instruments sources (MIT)
  ${MI}/beads/dsp/processor.cc
  ${MI}/beads/dsp/mu_law.cc
  ${MI}/beads/dsp/delay_clock.cc
  ${MI}/beads/dsp/delay_controller.cc
  ${MI}/beads/dsp/trigger_generator.cc
  ${MI}/beads/resources.cc
  ${MI}/rings/dsp/fm_voice.cc
  ${MI}/rings/dsp/part.cc
  ${MI}/rings/dsp/resonator.cc
  ${MI}/rings/dsp/string.cc
  ${MI}/rings/dsp/string_synth_part.cc
  ${MI}/rings/resources.cc
  ${MI}/warps/dsp/filter_bank.cc
  ${MI}/warps/dsp/modulator.cc
  ${MI}/warps/dsp/oscillator.cc
  ${MI}/warps/dsp/vocoder.cc
  ${MI}/warps/resources.cc
  ${MI}/stmlib/dsp/units.cc
  ${MI}/stmlib/dsp/atan.cc
  ${MI}/stmlib/utils/random.cc
)

target_include_directories(mmfx_core PUBLIC ${CMAKE_CURRENT_LIST_DIR} ${MI})
# TEST = "not running on the STM32": selects the portable code paths.
target_compile_definitions(mmfx_core PUBLIC TEST _USE_MATH_DEFINES)
target_compile_features(mmfx_core PUBLIC cxx_std_17)
set_target_properties(mmfx_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if (MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "The Mutable Instruments code uses variable-length arrays. "
                      "On Windows build with ClangCL: cmake -T ClangCL ...")
endif()

if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(mmfx_core PRIVATE -Wno-unused-parameter -Wno-unused-variable
    -Wno-vla-cxx-extension -Wno-unknown-warning-option -Wno-vla-extension)
endif()
