project(istmod)


set(istmod_SOURCES istmod.cpp)

add_executable(istmod ${istmod_SOURCES})
target_link_libraries(istmod toolkit)
install(TARGETS istmod RUNTIME DESTINATION bin)
#install(FILES ${toolkit_HEADERS} DESTINATION include)
