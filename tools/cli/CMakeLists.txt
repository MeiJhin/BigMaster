# bigmaster-cli : fait passer un WAV dans la chaîne complète et affiche niveaux / crêtes.
add_executable(bigmaster-cli CliMain.cpp)
target_link_libraries(bigmaster-cli PRIVATE BigMaster)
target_compile_definitions(bigmaster-cli PRIVATE JUCE_STANDALONE_APPLICATION=1)
