# Native fonts, fixed vector branding and the one-shot test kit.
juce_add_binary_data(Assets SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/branding/KshWordmark.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/GantariRegular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/GantariSemibold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/GantariExtrabold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/OFL.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/test-kit/Kick.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/test-kit/Snare.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/test-kit/Hat.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/test-kit/Clap.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/test-kit/Rim.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/test-kit/Tom.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/test-kit/Cymbal.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/test-kit/FX.wav")
set_target_properties(Assets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
