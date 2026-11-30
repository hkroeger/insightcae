project(isResultTool)


add_executable(isResultTool
    isresulttool.cpp
    resultviewwindow.cpp resultviewwindow.h resultviewwindow.ui
    resultviewwindow.qrc
)
find_package(Qt6 CONFIG REQUIRED COMPONENTS Charts)
target_enable_qt(isResultTool)
target_link_libraries(isResultTool
    toolkit_gui
    Qt6::Widgets Qt6::Charts
    )
target_link_libraries(isResultTool toolkit)
target_include_directories(isResultTool
  PUBLIC ${CMAKE_CURRENT_BINARY_DIR}
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
)
install(TARGETS isResultTool RUNTIME DESTINATION bin)
