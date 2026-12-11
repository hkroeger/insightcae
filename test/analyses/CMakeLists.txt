# Analysis feature manifests, see doc/docs/api/insightcae-api.md, section "Testing"
#
# Every module registers its manifest directory with
#   insight_register_analysis_manifests(<module> <dir> [REQUIRES_MODULES ...])
# (top-level CMakeLists.txt). This directory is configured after src/,
# so the registrations of all configured add-ons are known here.

add_executable(isAnalysisFeatureManifest
    isanalysisfeaturemanifest.cpp
    featuremanifest.cpp featuremanifest.h
    coveringarray.cpp coveringarray.h
)
target_include_directories(isAnalysisFeatureManifest
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${PROJECT_SOURCE_DIR}/test/unit/openfoam/caseelements
)
target_link_libraries(isAnalysisFeatureManifest toolkit openfoamtestcase)
set_target_properties(isAnalysisFeatureManifest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)


add_executable(test_coveringarray test_coveringarray.cpp coveringarray.cpp)
target_include_directories(test_coveringarray PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME analysis_coveringarray COMMAND test_coveringarray)


get_property(_registrations GLOBAL PROPERTY INSIGHT_ANALYSIS_MANIFEST_DIRS)

set(_dirargs)
set(_coremodules)
foreach(_reg ${_registrations})
    string(REPLACE "|" ";" _f "${_reg}")
    list(GET _f 0 _module)
    list(GET _f 1 _dir)
    list(GET _f 2 _addon)
    list(APPEND _dirargs --dir "${_module}=${_dir}")
    if (_addon STREQUAL "core" AND NOT _module STREQUAL "toolkit")
        list(APPEND _coremodules ${_module})
    endif()
endforeach()
list(REMOVE_DUPLICATES _coremodules)
string(REPLACE ";" " " _coremodules_str "${_coremodules}")

set(_tool $<TARGET_FILE:isAnalysisFeatureManifest>)


# all modules configured in this build (module files of add-ons, which were
# switched off later, may still be in the build tree: don't load them)
get_property(_configuredmodules GLOBAL PROPERTY INSIGHT_CONFIGURED_MODULES)
list(REMOVE_DUPLICATES _configuredmodules)
string(REPLACE ";" " " _configuredmodules_str "${_configuredmodules}")

# gate: every analysis of every module of this build tree has a manifest
# (or is listed in NOT_YET_COVERED), manifests are complete and the
# .configs files are up to date
add_test(NAME analysis_feature_manifests
    COMMAND ${_tool} ${_dirargs} check --tree-root ${CMAKE_BINARY_DIR}
)
set_tests_properties(analysis_feature_manifests PROPERTIES
    LABELS "analysis-manifest"
    ENVIRONMENT "INSIGHT_FILTERMODULES=${_configuredmodules_str}")

# the same with only the core modules loaded: core manifests must not
# depend on add-ons
add_test(NAME analysis_feature_manifests_core
    COMMAND ${_tool} ${_dirargs} check --tree-root ${CMAKE_BINARY_DIR}
)
set_tests_properties(analysis_feature_manifests_core PROPERTIES
    LABELS "analysis-manifest"
    ENVIRONMENT "INSIGHT_FILTERMODULES=${_coremodules_str}")


# Additional mpirun arguments for the configuration tests. Without
# "--bind-to none", OpenMPI binds the processes of all concurrently running
# tests (ctest -j) to the same cores.
set(INSIGHT_TEST_MPIRUN_ARGS "--bind-to none" CACHE STRING
    "additional mpirun arguments in the analysis configuration tests")

# Full runs (solver, evaluation, report) take much longer than the case
# setup tests and are therefore opt-in:
#  - smoke runs (Layer 3): kinds "smoke" and "eval" of the .configs files
#  - reference runs (Layer 4): kind "reference", validated configurations
#    whose results are compared with the expectations of the manifest
option(INSIGHT_TEST_ANALYSIS_SMOKE
    "create the smoke tests of the analyses (full runs on coarse cases)" OFF)
option(INSIGHT_TEST_ANALYSIS_REFERENCE
    "create the reference tests of the analyses (long validation runs)" OFF)
set(INSIGHT_TEST_ANALYSIS_SMOKE_TIMEOUT 3600 CACHE STRING
    "timeout [s] of a smoke test of an analysis")
set(INSIGHT_TEST_ANALYSIS_REFERENCE_TIMEOUT 86400 CACHE STRING
    "timeout [s] of a reference test of an analysis")

# OpenFOAM versions, for which the tests of OpenFOAM analyses are created
set(INSIGHT_TEST_ANALYSIS_OF_VERSIONS "" CACHE STRING
    "OpenFOAM versions for which the analysis tests are created: list of IDs, empty: default version only (currently ${INSIGHT_DEFAULT_OFE_ID}), ALL: all built versions")
version_list_OF()
if ("${INSIGHT_TEST_ANALYSIS_OF_VERSIONS}" STREQUAL "")
    set(_testOFVersions ${INSIGHT_DEFAULT_OFE_ID})
elseif ("${INSIGHT_TEST_ANALYSIS_OF_VERSIONS}" STREQUAL "ALL")
    set(_testOFVersions ${OF_VERSIONS})
else()
    get_property(_definedOFVersions GLOBAL PROPERTY INSIGHT_OF_DEFINED_VERSIONS)
    set(_testOFVersions)
    foreach(_ofvers ${INSIGHT_TEST_ANALYSIS_OF_VERSIONS})
        if (NOT _ofvers IN_LIST _definedOFVersions)
            message(FATAL_ERROR "INSIGHT_TEST_ANALYSIS_OF_VERSIONS: unknown OpenFOAM version ${_ofvers}")
        elseif (NOT ${_ofvers}_FOUND)
            message(WARNING "INSIGHT_TEST_ANALYSIS_OF_VERSIONS: OpenFOAM version ${_ofvers} is not built, no analysis tests are created for it")
        else()
            list(APPEND _testOFVersions ${_ofvers})
        endif()
    endforeach()
endif()
set(_builtTestOFVersions)
foreach(_ofvers ${_testOFVersions})
    if (${_ofvers}_FOUND)
        list(APPEND _builtTestOFVersions ${_ofvers})
    endif()
endforeach()
if (_builtTestOFVersions)
    message(STATUS "Analysis tests: OpenFOAM versions ${_builtTestOFVersions}")
else()
    message(STATUS "Analysis tests: no OpenFOAM version, tests of OpenFOAM analyses are not created")
endif()

# one test per configuration (and OpenFOAM version)
foreach(_reg ${_registrations})
    string(REPLACE "|" ";" _f "${_reg}")
    list(GET _f 0 _module)
    list(GET _f 1 _dir)
    list(GET _f 2 _addon)
    list(GET _f 3 _req)
    string(REPLACE "," " " _req "${_req}")

    file(GLOB _manifests "${_dir}/*.features")
    foreach(_manifest ${_manifests})
        # NAME_WLE: fragments are named <Analysis>.<addon>.features
        get_filename_component(_stem ${_manifest} NAME_WLE)
        set(_configs "${_dir}/${_stem}.configs")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_manifest})
        if (NOT EXISTS ${_configs})
            continue()
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_configs})

        file(STRINGS ${_configs} _lines REGEX "^(openfoam|modules|config) ")
        set(_openfoam OFF)
        set(_ids)
        set(_cfgmodules ${_module})
        foreach(_l ${_lines})
            if (_l MATCHES "^openfoam yes")
                set(_openfoam ON)
            elseif (_l MATCHES "^modules (.*)$")
                # modules, which have to be loaded (fragments: also the
                # module of the extended analysis)
                set(_cfgmodules ${CMAKE_MATCH_1})
            elseif (_l MATCHES "^config ([^ ]+) ([^ ]+)")
                set(_id ${CMAKE_MATCH_1})
                set(_kind_${_id} ${CMAKE_MATCH_2})
                if ( (_kind_${_id} MATCHES "^(smoke|eval)$" AND NOT INSIGHT_TEST_ANALYSIS_SMOKE)
                     OR (_kind_${_id} STREQUAL "reference" AND NOT INSIGHT_TEST_ANALYSIS_REFERENCE) )
                    continue()
                endif()
                list(APPEND _ids ${_id})
                # reserve the processors of parallel configurations
                set(_np_${_id} 1)
                if (_l MATCHES " run/np=([0-9]+)")
                    set(_np_${_id} ${CMAKE_MATCH_1})
                endif()
            endif()
        endforeach()

        set(_commonlabels "module-${_module}")
        if (NOT _addon STREQUAL "core")
            list(APPEND _commonlabels "addon-${_addon}")
        endif()
        set(_env "INSIGHT_FILTERMODULES=${_cfgmodules} ${_req}")

        # eval configurations evaluate the case of the first smoke run
        set(_haveEval OFF)
        foreach(_id ${_ids})
            if (_kind_${_id} STREQUAL "eval")
                set(_haveEval ON)
            endif()
        endforeach()

        set(_variants "-")
        if (_openfoam)
            set(_variants ${_builtTestOFVersions})
        endif()

        foreach(_ofvers ${_variants})
            if (_openfoam)
                set(_suffix "_${_ofvers}")
                set(_ofeargs --ofe ${_ofvers})
                set(_ofenv ";INSIGHT_ADDITIONAL_MPIRUN_ARGS=${INSIGHT_TEST_MPIRUN_ARGS}")
            else()
                set(_suffix "")
                set(_ofeargs)
                set(_ofenv)
            endif()
            set(_fixture "analysis_${_stem}${_suffix}_case")
            set(_casedir "${CMAKE_CURRENT_BINARY_DIR}/analysis_${_stem}_smk01${_suffix}")

            foreach(_id ${_ids})
                set(_kind ${_kind_${_id}})
                set(_name analysis_${_stem}_${_id}${_suffix})
                set(_extra)
                if (_kind STREQUAL "eval")
                    set(_extra --case-from ${_casedir})
                endif()
                add_test(NAME ${_name}
                    COMMAND ${_tool} ${_dirargs} run ${_manifest} ${_id} ${_ofeargs}
                        --workdir ${CMAKE_CURRENT_BINARY_DIR}/${_name} ${_extra})

                if (_kind MATCHES "^(smoke|eval)$")
                    set(_labels "analysis-smoke")
                    set(_timeout ${INSIGHT_TEST_ANALYSIS_SMOKE_TIMEOUT})
                elseif (_kind STREQUAL "reference")
                    set(_labels "analysis-reference")
                    set(_timeout ${INSIGHT_TEST_ANALYSIS_REFERENCE_TIMEOUT})
                else()
                    set(_labels "analysis-config")
                    set(_timeout 1500)
                endif()
                list(APPEND _labels ${_commonlabels})
                if (_openfoam)
                    list(APPEND _labels openfoam)
                endif()

                set_tests_properties(${_name} PROPERTIES
                    LABELS "${_labels}"
                    SKIP_RETURN_CODE 77
                    TIMEOUT ${_timeout}
                    PROCESSORS ${_np_${_id}}
                    ENVIRONMENT "${_env}${_ofenv}")

                if (_haveEval AND _id STREQUAL "smk01")
                    set_tests_properties(${_name} PROPERTIES FIXTURES_SETUP ${_fixture})
                elseif (_kind STREQUAL "eval")
                    set_tests_properties(${_name} PROPERTIES FIXTURES_REQUIRED ${_fixture})
                endif()
            endforeach()
        endforeach()
    endforeach()
endforeach()
