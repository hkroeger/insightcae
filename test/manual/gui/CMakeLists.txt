add_subdirectory(analysispreview3d)
add_subdirectory(graphprogressdisplayer)
add_subdirectory(views)
add_subdirectory(convergencebyvariance)


find_package(Qt6 CONFIG REQUIRED COMPONENTS Test)
find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets)

add_executable(test_gui_constrainedsketcher constrainedsketcher.cpp)
target_link_libraries(test_gui_constrainedsketcher
 insightcad toolkit_gui
 Qt6::Test
 )
target_link_libraries(test_gui_constrainedsketcher toolkit)

add_executable(cadviewertest cadviewerwindow.h cadviewerwindow.cpp)

target_link_libraries(cadviewertest
      Qt6::Widgets
      toolkit_gui
      )
target_link_libraries(cadviewertest toolkit)



add_executable(fileselectiondialog fileselectiondialog.cpp)

target_link_libraries(fileselectiondialog
      Qt6::Widgets
      toolkit_gui
      )
target_link_libraries(fileselectiondialog toolkit)
