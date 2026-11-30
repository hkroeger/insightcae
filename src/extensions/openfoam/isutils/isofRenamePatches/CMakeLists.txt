project(isofRenamePatches)

set(isofRenamePatches_SOURCES main.cpp)

add_executable(isofRenamePatches ${isofRenamePatches_SOURCES})
target_link_libraries(isofRenamePatches toolkit)
install(TARGETS isofRenamePatches RUNTIME DESTINATION bin)
