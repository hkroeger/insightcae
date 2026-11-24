

add_library(openfoamtestcase openfoamtestcase.cpp)
target_link_libraries(openfoamtestcase toolkit)



add_subdirectory(blockmesh_templates)
add_subdirectory(common_solver_setups)


# check, that all registered case elements are covered by a test
add_test(
    NAME unit_openfoam_caseelements_coverage
    COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/check_coverage.sh ${PROJECT_SOURCE_DIR}
)
