project(vtk2key)


add_executable(vtk2key
    vtk2key.cpp
)
target_link_libraries(vtk2key toolkit)
target_setup_gettext(vtk2key vtk2key)

install(TARGETS vtk2key RUNTIME DESTINATION bin)
