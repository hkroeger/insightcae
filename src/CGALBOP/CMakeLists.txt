project(CGALBOP)

set (CMAKE_CXX_STANDARD 14) # need a separate project because of this :-(

find_package(CGAL)

add_library(CGALBOP SHARED
    cgalbop.cpp
    cgalbop.h
    )
target_link_libraries(CGALBOP insightVtk CGAL::CGAL)
target_compile_options(CGALBOP PRIVATE "-frounding-math")

target_include_directories(CGALBOP
 PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}> $<INSTALL_INTERFACE:include/insightcae>
)

install(TARGETS CGALBOP LIBRARY DESTINATION lib COMPONENT ${INSIGHT_INSTALL_COMPONENT})
