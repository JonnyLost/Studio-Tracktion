# Reviewed FluidSynth v2.4.4, commit 8a76c4f8c1cfa1476bbb3106dbfae5a6fc047fff.
# Build as a shared library and bundle its complete runtime closure on macOS.
find_package(FluidSynth 2.4.4 EXACT CONFIG REQUIRED)
get_target_property(studio_fluid_type FluidSynth::libfluidsynth TYPE)
if(NOT studio_fluid_type STREQUAL "SHARED_LIBRARY")
    message(FATAL_ERROR "Studio requires a replaceable shared FluidSynth library")
endif()
add_library(StudioSoundFontEngine STATIC ${CMAKE_CURRENT_LIST_DIR}/../SoundFontEngine.cpp)
target_include_directories(StudioSoundFontEngine PUBLIC ${CMAKE_CURRENT_LIST_DIR}/..)
target_compile_features(StudioSoundFontEngine PUBLIC cxx_std_20)
target_link_libraries(StudioSoundFontEngine PUBLIC FluidSynth::libfluidsynth)
