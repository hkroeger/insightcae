project(genericmodules)



add_library(genericmodules SHARED
    filetemplate.cpp filetemplate.h
    convergenceanalysis.cpp convergenceanalysis.h
    numericalwindtunnel.cpp numericalwindtunnel.h numericalwindtunnel_eval.cpp
    internalpressureloss.cpp internalpressureloss.h
    internalpressureloss_supplementedinputdata.cpp
    numericalwindtunnel_supplementedinputdata.cpp
    internalpressurelossbase_eval.cpp
    internalpressurelossbase.h internalpressurelossbase.cpp
    internalpressurelosscharacteristics.h internalpressurelosscharacteristics.cpp

    # parameter set visualizers (no Qt, also used by the web frontend)
    numericalwindtunnel_visualizer.cpp numericalwindtunnel_visualizer.h internalpressureloss_visualizer.cpp
)
target_add_PDL(genericmodules)
target_link_libraries(genericmodules toolkit toolkit_cad)
target_include_directories(genericmodules
  PUBLIC ${CMAKE_CURRENT_BINARY_DIR} 
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
  )
# WIN32: the DLL is a RUNTIME artifact (bin), the import library an ARCHIVE (lib)
install(TARGETS genericmodules
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
    RUNTIME DESTINATION bin)

add_shared_file(genericmodules modules.d genericmodules.module)
add_shared_file(genericmodules generic
    nuwitu_domainsize_Lahead.svg
)



add_library(genericmodulesgui SHARED
    numericalwindtunnel_gui.cpp
    internalpressureloss_gui.cpp
    genericmodules.qrc
)
target_enable_qt(genericmodulesgui)
target_link_libraries(genericmodulesgui genericmodules toolkit_gui)

install(TARGETS genericmodulesgui LIBRARY DESTINATION lib COMPONENT ${INSIGHT_INSTALL_COMPONENT})


add_pybindings(GenericModules "genericmodules.i" genericmodules)

target_sources(GenericModules_python
  PRIVATE
    numericalwindtunnel_visualizer.h
)


# feature manifests of the analyses, see test/analyses/README.md
insight_register_analysis_manifests(genericmodules test/features)
