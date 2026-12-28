# Native fonts, vector branding and sound module samples.
set(KSH_FACTORY_SAMPLES)
foreach(kit IN ITEMS A B C D)
    list(APPEND KSH_FACTORY_SAMPLES "${CMAKE_CURRENT_SOURCE_DIR}/4 Kits for Beta/${kit}.aif")
    foreach(slot RANGE 1 7)
        list(APPEND KSH_FACTORY_SAMPLES "${CMAKE_CURRENT_SOURCE_DIR}/4 Kits for Beta/${kit}_${slot}.aif")
    endforeach()
endforeach()
juce_add_binary_data(Assets SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/branding/KshWordmark.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/GantariRegular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/GantariSemibold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/GantariExtrabold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/OFL.txt"
    ${KSH_FACTORY_SAMPLES}
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/1776.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Crisp.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Dubstep.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Gritty.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Honk.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Last of the Mohicans.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/New Chirp.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Ratatat.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Roadrunner.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Shouter.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Sidewinder.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Simple Man.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Straightahead.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 01.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 02.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 03.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 04.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 05.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 06.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 07.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 08.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 09.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/synth 10.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Synth Maybe.kshmelodic"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/Melodic/Synth One.kshmelodic")
set_target_properties(Assets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
