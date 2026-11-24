if (PYTHONLIBS_FOUND)

    add_executable(test_refdata test_refdata.cpp)
    target_link_libraries(test_refdata refdata)
    target_link_libraries(test_refdata toolkit)
    add_test(NAME unit_test_refdata COMMAND test_refdata)

endif()
