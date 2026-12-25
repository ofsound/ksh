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
    ${KSH_FACTORY_SAMPLES})
set_target_properties(Assets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
