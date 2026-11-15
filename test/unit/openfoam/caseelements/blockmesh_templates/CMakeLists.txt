
add_library(openfoamblockmesh_template_testcase openfoamblockmesh_template_testcase.cpp)
target_link_libraries(openfoamblockmesh_template_testcase openfoamtestcase)

macro(test_blockMeshTemplate classname)
    add_executable(testexe_${classname} test_${classname}.cpp)
    target_link_libraries(testexe_${classname} openfoamblockmesh_template_testcase)
    createAllOpenFOAMTests(unit_openfoam_blockmeshtemplates_${classname} testexe_${classname} "")
endmacro()


# blockMeshDict_Cylinder and blockMeshDict_Box are used by all test fixtures
# in ../common_solver_setups, see unit_openfoam_base_*
test_blockMeshTemplate(blockMeshDict_Sphere)
