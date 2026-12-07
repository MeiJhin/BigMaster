# Génère une image PNG de l'interface (maquette) à partir du vrai code de dessin.
add_executable(BigMasterMockup MockupMain.cpp)
target_link_libraries(BigMasterMockup PRIVATE BigMaster)
target_compile_definitions(BigMasterMockup PRIVATE JUCE_STANDALONE_APPLICATION=1)
