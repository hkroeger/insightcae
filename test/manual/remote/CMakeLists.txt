if (wt_FOUND)

  macro(remote_test NAME)
    add_executable(${NAME} ${NAME}.cpp)
    target_link_libraries(${NAME} toolkit toolkit_remote)
    target_link_libraries(${NAME} toolkit)

    add_test(manual_remote_${NAME} ${NAME})
  endmacro()

  remote_test(remoteserver_allocation)
  remote_test(remoteserverpool_request)
  remote_test(poolallocation_reconnection)
  remote_test(remoteserver_commandexecution)
  remote_test(rsync_execution)
  target_link_libraries(remoteserver_commandexecution dummies)
endif()
