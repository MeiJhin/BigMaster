# Tests unitaires : gain unitaire, latence déclarée = réelle, bypass, NaN, sauvegarde d'état.
add_executable(BigMasterTests TestsMain.cpp)
target_link_libraries(BigMasterTests PRIVATE BigMaster)
target_compile_definitions(BigMasterTests PRIVATE JUCE_STANDALONE_APPLICATION=1)
