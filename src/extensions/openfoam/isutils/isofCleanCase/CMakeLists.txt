project(isofCleanCase)


add_executable(isofCleanCase isofcleancase.cpp)
target_enable_qt(isofCleanCase)
target_link_libraries(isofCleanCase Qt6::Widgets toolkit_gui)
target_link_libraries(isofCleanCase toolkit)
install(TARGETS isofCleanCase RUNTIME DESTINATION bin)
