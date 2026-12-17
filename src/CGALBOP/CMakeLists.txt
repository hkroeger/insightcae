project(CGALBOP)

set (CMAKE_CXX_STANDARD 17) # CGAL 6 requires C++17

find_package(CGAL)

add_library(CGALBOP SHARED
    cgalbop.cpp
    cgalbop.h
    )
target_link_libraries(CGALBOP PUBLIC insightVtk PRIVATE CGAL::CGAL) # CGAL is not exposed
target_compile_options(CGALBOP PRIVATE "-frounding-math")

target_include_directories(CGALBOP
 PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}> $<INSTALL_INTERFACE:include/insightcae>
)

if (INSIGHT_DEVELOPMENT_FILES)
 # required by the export of insightcad (links CGALBOP)
 install(
    TARGETS CGALBOP EXPORT CGALBOP_targets
    LIBRARY DESTINATION lib
    COMPONENT ${INSIGHT_INSTALL_COMPONENT}
    )
 export(EXPORT CGALBOP_targets
  FILE "${INSIGHT_CMAKE_CONFIG_DIR_BIN}/InsightCAECGALBOPTarget.cmake"
  NAMESPACE insight::
 )
 install(EXPORT CGALBOP_targets
  FILE InsightCAECGALBOPTarget.cmake
  NAMESPACE insight::
  DESTINATION ${INSIGHT_ConfigPackageLocation}
 )
else()
 install(TARGETS CGALBOP LIBRARY DESTINATION lib COMPONENT ${INSIGHT_INSTALL_COMPONENT})
endif()
