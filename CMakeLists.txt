cmake_minimum_required(VERSION 3.18)

# honor upper-case <PACKAGENAME>_ROOT variables like BOOST_ROOT in find_package
if(POLICY CMP0144)
  cmake_policy(SET CMP0144 NEW)
endif()

# use BoostConfig.cmake from the boost installation (FindBoost was removed)
if(POLICY CMP0167)
  cmake_policy(SET CMP0167 NEW)
endif()

# DEPFILE paths of custom commands (e.g. SWIG dependency files) are
# interpreted relative to the binary dir of the command (Ninja)
if(POLICY CMP0116)
  cmake_policy(SET CMP0116 NEW)
endif()

project(InsightCAE)

enable_language (C)
enable_language (CXX)
enable_language (Fortran OPTIONAL)

find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
  message(STATUS "enabling ccache launcher")
  set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
  set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
endif()

# Limit the number of parallel compile jobs (Ninja only), so that a build
# with the maximum number of jobs (ninja default: #cores+2) does not exhaust
# the memory. Some translation units (boost::spirit grammars, analyses with
# large PDL parameter sets) need 3-4 GB of compiler memory in Debug builds.
# Link jobs and custom commands are not affected.
if (CMAKE_GENERATOR MATCHES "Ninja" AND NOT DEFINED CMAKE_JOB_POOL_COMPILE)
  set(INSIGHT_MAX_COMPILE_JOBS "auto" CACHE STRING
      "Maximum number of parallel compile jobs with Ninja. auto: total memory / INSIGHT_COMPILE_JOB_MEMORY_MB, 0: no limit")
  set(INSIGHT_COMPILE_JOB_MEMORY_MB 2500 CACHE STRING
      "Memory (MiB), which is reserved per parallel compile job, if INSIGHT_MAX_COMPILE_JOBS=auto")
  set(_insight_max_compile_jobs ${INSIGHT_MAX_COMPILE_JOBS})
  if (_insight_max_compile_jobs STREQUAL "auto")
    cmake_host_system_information(RESULT _insight_total_mem_mb QUERY TOTAL_PHYSICAL_MEMORY)
    math(EXPR _insight_max_compile_jobs "${_insight_total_mem_mb} / ${INSIGHT_COMPILE_JOB_MEMORY_MB}")
    if (_insight_max_compile_jobs LESS 1)
      set(_insight_max_compile_jobs 1)
    endif()
  endif()
  if (_insight_max_compile_jobs GREATER 0)
    message(STATUS "Limiting the number of parallel compile jobs to ${_insight_max_compile_jobs} (see INSIGHT_MAX_COMPILE_JOBS)")
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS insight_compile=${_insight_max_compile_jobs})
    set(CMAKE_JOB_POOL_COMPILE insight_compile)
  endif()
endif()

if(WIN32)
 # one Windows API level for all targets (Qt6 requires Windows 10).
 # Header-only libraries like boost.asio configure themselves from it:
 # modules compiled with different values may disagree about the layout
 # of objects, which are shared between them (e.g. the io_service of Wt)
 add_compile_definitions(_WIN32_WINNT=0x0A00)

 ## too big files with debug in WIN32
 ## not for targets with a filtered .def file (see insight_win32_filtered_exports)
 add_link_options("$<$<NOT:$<BOOL:$<TARGET_PROPERTY:INSIGHT_FILTERED_EXPORTS>>>:LINKER:--export-all-symbols>")
 #set(CMAKE_CXX_VISIBILITY_PRESET hidden)
 #set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
endif()

enable_testing()

if (DEFINED ENV{WM_PROJECT_VERSION})
 message(FATAL_ERROR "It seems that an OpenFOAM environment is loaded. Please build InsightCAE without any OpenFOAM environment variables set!")
endif()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/CMake/")
list(APPEND CMAKE_LIBRARY_PATH $ENV{INSIGHT_THIRDPARTYDIR}/lib)
list(APPEND CMAKE_INCLUDE_PATH $ENV{INSIGHT_THIRDPARTYDIR}/include)


OPTION(INSIGHT_BUILD_ADDONS "Build all present add-ons" ON)
OPTION(INSIGHT_BUILD_FREECAD "Install FreeCAD workbench" OFF)
OPTION(INSIGHT_BUILD_OPENFOAM "Build the OpenFOAM extensions (OpenFOAM is required)" ON)
OPTION(INSIGHT_BUILD_CODEASTER "Build the Code_Aster extensions" ON)
OPTION(INSIGHT_BUILD_MEDREADER "Build the Code_Aster MED reader plugin for Paraview (libmed is required to be installed)" OFF)
OPTION(INSIGHT_BUILD_COOLPROP "Build the CoolProp library" OFF)
OPTION(INSIGHT_BUILD_CAD "Build the ISCAD modeling language parser (OCE is required)" ON)
OPTION(INSIGHT_BUILD_TOOLKIT "Build the Insight toolkit and related tools" ON)
OPTION(INSIGHT_BUILD_PYTHONBINDINGS "Build python bindings for Insight toolkit and related tools (SWIG is required)" ON)
OPTION(INSIGHT_BUILD_INSTALLDESKTOP "Install MIME types and Desktop integration (already during build)" OFF)
OPTION(INSIGHT_BUILD_TESTS "Build all executables for testing" OFF)
OPTION(INSIGHT_PDL_OUT_OF_LINE "Generate the member functions of PDL parameter structs out of line into a separate source file per header (reduces compile time and memory)" ON)
OPTION(INSIGHT_DEVELOPMENT_FILES "create CMake package files to build other projects with CMake and InsightCAE as a dependency" ON)
OPTION(INSIGHT_INSTALL_DESKTOP "Install MIME types and Desktop integration" ON)
OPTION(INSIGHT_FORCE_OCC "Use OCC, even if OCE is available" OFF)

OPTION(INSIGHT_GNUPLOT_CHARTRENDERER "Enable gnuplot for rendering charts" ON)
OPTION(INSIGHT_MATPLOTLIB_CHARTRENDERER "Enable matplotlib for rendering charts" OFF)

SET(INSIGHT_SUPERBUILD "" CACHE STRING "Path to superbuild (build directory). If set, use dependencies from that superbuild")

option(BUILD_DOCUMENTATION "Use Doxygen to create the documentation (doxygen is required)" OFF)

option(INSIGHT_UPDATE_PO "Regenerate the .pot/.po translation files in the source tree during build (disable e.g. on CI working copies)" OFF)

option(INSIGHT_BUILD_GUICOMPONENTS "Enable the GUI tools (workbench, CAD, case builder..., Qt is required)" ON)
if (INSIGHT_BUILD_GUICOMPONENTS)
 OPTION(INSIGHT_BUILD_WORKBENCH "Build the workbench GUI (Qt is required)" ON)
 OPTION(INSIGHT_BUILD_ISCAD "Build the ISCAD editor (OCE and Qt is required)" ON)
endif()

SET(INSIGHT_PACKAGE_NAME_SUFFIX "" CACHE STRING "suffix to add to package name (with a dash)")


if (CMAKE_TOOLCHAIN_FILE)
  # MXE: the toolchain file is <mxe>/usr/<target>/share/cmake/mxe-conf.cmake,
  # the matching wrapper script is <mxe>/usr/bin/<target>-cmake
  get_filename_component(_mxe_target_prefix "${CMAKE_TOOLCHAIN_FILE}/../../.." ABSOLUTE)
  get_filename_component(_mxe_target "${_mxe_target_prefix}" NAME)
  get_filename_component(_mxe_usr "${_mxe_target_prefix}" DIRECTORY)
  set(_mxe_wrapper "${_mxe_usr}/bin/${_mxe_target}-cmake")
  if (NOT EXISTS "${_mxe_wrapper}")
    set(_mxe_wrapper "/opt/mxe/usr/bin/x86_64-w64-mingw32.shared-cmake")
  endif()
  set(CMAKE_WRAPPER "${_mxe_wrapper}" CACHE STRING "required in MXE cross build, cmake is called through wrapper script there")
else()
  set(CMAKE_WRAPPER ${CMAKE_COMMAND})
endif()

if (INSIGHT_BUILD_ISCAD AND NOT INSIGHT_BUILD_CAD)
 message(FATAL_ERROR "It is not possible to build ISCAD without the CAD parser library. Please reconsider your option selection.")
endif()
if (INSIGHT_BUILD_WORKBENCH AND NOT INSIGHT_BUILD_TOOLKIT)
 message(FATAL_ERROR "It is not possible to build insight workbench without the toolkit library. Please reconsider your option selection.")
endif()

if (NOT ${INSIGHT_SUPERBUILD} STREQUAL "")
 include (${INSIGHT_SUPERBUILD}/InsightSuperbuildDependencies.cmake)
ENDIF()

# Name of the superbuild's dependency metapackage that the InsightCAE packages
# depend on. Since the ABI change of the thirdparty libraries, the superbuild
# tags all its package names with a generation (e.g. insightcae-dependencies-2026-0)
# and passes the name through InsightSuperbuildDependencies.cmake. Within one
# generation, the package name is the ABI guarantee, so the dependency is
# unversioned. Builds against an older superbuild snapshot without the
# variable fall back to the untagged name.
if (NOT INSIGHT_THIRDPARTY_DEPENDENCIES_PACKAGE)
  set(INSIGHT_THIRDPARTY_DEPENDENCIES_PACKAGE insightcae-dependencies)
endif()
if (INSIGHT_THIRDPARTY_PACKAGE_GENERATION)
  message(STATUS "Thirdparty package generation: ${INSIGHT_THIRDPARTY_PACKAGE_GENERATION}")
endif()
message(STATUS "Packages will depend on thirdparty dependency package: ${INSIGHT_THIRDPARTY_DEPENDENCIES_PACKAGE}")



### determine combined git revision
SET(INSIGHT_VERSION_MAJOR "0")
SET(INSIGHT_VERSION_MINOR "0")
SET(INSIGHT_VERSION_PATCH "0")
SET(INSIGHT_BRANCH "none")



if (EXISTS ${CMAKE_SOURCE_DIR}/.git)
    execute_process(
      COMMAND git describe
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
      OUTPUT_VARIABLE git-rev
      OUTPUT_STRIP_TRAILING_WHITESPACE
      RESULT_VARIABLE ret
    )
    if (ret EQUAL "0")
     execute_process(
       COMMAND git rev-parse --abbrev-ref HEAD
       WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
       OUTPUT_VARIABLE INSIGHT_BRANCH
       OUTPUT_STRIP_TRAILING_WHITESPACE
     )
     if (INSIGHT_BRANCH STREQUAL "HEAD")
       execute_process(
         COMMAND bash -c "basename $(git log -1 --pretty=%D|sed -e 's/,/\\n/g'|grep \"origin/\"|tail -n 1)"
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
         OUTPUT_VARIABLE INSIGHT_BRANCH
         OUTPUT_STRIP_TRAILING_WHITESPACE
       )
     endif()
     message(STATUS "InsightCAE git branch: ${INSIGHT_BRANCH}")
     message(STATUS "InsightCAE git describe: ${git-rev}")
     STRING(REGEX REPLACE
         "^([0-9]+)\\.([0-9]+)[-]*([^ ]+|)\$"
         "\\1;\\2;\\3" VERSIONS ${git-rev})
 
     LIST(GET VERSIONS 0 INSIGHT_VERSION_MAJOR)
     LIST(GET VERSIONS 1 INSIGHT_VERSION_MINOR)
     LIST(GET VERSIONS 2 INSIGHT_VERSION_PATCH)
     message(STATUS "InsightCAE version major=${INSIGHT_VERSION_MAJOR} / minor=${INSIGHT_VERSION_MINOR} / patch=${INSIGHT_VERSION_PATCH}")
   else()
     message(STATUS "git describe failed")
   endif()
endif()

add_definitions(
    -DINSIGHT_VERSION_MAJOR=${INSIGHT_VERSION_MAJOR}
    -DINSIGHT_VERSION_MINOR=${INSIGHT_VERSION_MINOR}
    -DINSIGHT_VERSION_PATCH=${INSIGHT_VERSION_PATCH}
    -DINSIGHT_BRANCH=${INSIGHT_BRANCH}
    )



INCLUDE(InstallRequiredSystemLibraries)
SET(CPACK_PACKAGE_DESCRIPTION_SUMMARY "InsightCAE")

### change package name according to build options
SET(CPACK_PACKAGE_NAME "insightcae")
if (NOT "${INSIGHT_PACKAGE_NAME_SUFFIX}" STREQUAL "")
  SET(CPACK_PACKAGE_NAME "${CPACK_PACKAGE_NAME}-${INSIGHT_PACKAGE_NAME_SUFFIX}")
endif()

set(CPACK_DEB_COMPONENT_INSTALL OFF)
set(CPACK_RPM_COMPONENT_INSTALL OFF)
set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME base)
set(INSIGHT_INSTALL_COMPONENT base)

set(CPACK_COMPONENTS_IGNORE_GROUPS 1)
SET(CPACK_PACKAGE_VENDOR "Hannes Kroeger")
SET(CPACK_PACKAGE_CONTACT "hannes.kroeger@silentdynamics.de")
SET(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A workbench for Computer-Aided Engineering")
set(CPACK_PACKAGE_VERSION_MAJOR ${INSIGHT_VERSION_MAJOR})
set(CPACK_PACKAGE_VERSION_MINOR ${INSIGHT_VERSION_MINOR})
set(CPACK_PACKAGE_VERSION_PATCH ${INSIGHT_VERSION_PATCH})


string(TOLOWER "${CPACK_PACKAGE_NAME}" CPACK_PACKAGE_NAME_LOWERCASE)
find_program(DPKG_PROGRAM dpkg DOC "dpkg program of Debian-based systems")

SET(TARGETS_TO_INSTALL "")

add_subdirectory(src/desktop)

SET(CPACK_SET_DESTDIR ON)


set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)


## Self-contained binaries
# Executables and libraries find the InsightCAE libraries relative to their own
# location ($ORIGIN), so that build directory, installation and unpacked archives work
# without LD_LIBRARY_PATH. Third-party libraries are found at the absolute locations
# they were linked against (INSTALL_RPATH_USE_LINK_PATH).
# Old-style DT_RPATH (--disable-new-dtags) instead of RUNPATH: DT_RPATH also applies
# when the loader resolves the dependencies of third-party libraries that carry no
# RPATH themselves (boost, OCC, gsl, ...), so the dependency packages need no changes.
# Consequence: these locations take precedence over LD_LIBRARY_PATH.
# OpenFOAM-dependent targets are excluded (see OpenFOAMDetection.cmake), they rely on
# the OpenFOAM environment.
if (UNIX AND NOT APPLE)
  set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")
  set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)
  foreach(_kind EXE SHARED MODULE)
    string(APPEND CMAKE_${_kind}_LINKER_FLAGS " -Wl,--disable-new-dtags")
  endforeach()
endif()


## DEBUG
if (WIN32 AND (CMAKE_BUILD_TYPE STREQUAL "Debug"))
#  # Root CMakeLists.txt — strip -g out of the Debug flag string
#  string(REGEX REPLACE "-g[0-9]?" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
#  # CMAKE_CXX_FLAGS_DEBUG is now just "-O0" (or whatever remains)
  # foreach(lang C CXX)
  #   string(REPLACE "-g" "-g1" CMAKE_${lang}_FLAGS_DEBUG "${CMAKE_${lang}_FLAGS_DEBUG}")
  #   string(REPLACE "-O0" "" CMAKE_${lang}_FLAGS_DEBUG "${CMAKE_${lang}_FLAGS_DEBUG}")
  # endforeach()
  add_compile_options(-Wa,-mbig-obj -gdwarf-2 -O1)
endif()

## profiling
# if (WIN32)
#     add_compile_options(-pg -mno-fentry)
#     add_link_options(-pg)
# else()
#     add_compile_options(-pg)
#     add_link_options(-pg)
# endif()

if (INSIGHT_BUILD_GUICOMPONENTS OR INSIGHT_BUILD_TOOLKIT)
  find_package(Qt6 CONFIG REQUIRED COMPONENTS Core Gui Widgets)
endif()

# Qt6's moc evaluates __has_include and fails on armadillo's computed
# SuperLU include (ARMA_INCFILE_WRAP). moc doesn't need SuperLU anyway.
set(CMAKE_AUTOMOC_MOC_OPTIONS -DARMA_DONT_USE_SUPERLU)

macro(target_enable_qt TARGET)
  find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets)

  set_target_properties(${TARGET} PROPERTIES
      AUTOMOC ON
      AUTORCC ON
      AUTOUIC ON
  )
endmacro()


macro(create_script SCRIPTFILE SCR_CONTENT)
#   message(STATUS  "CTS: ${SCR_CONTENT}")
  set(SRC "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${SCRIPTFILE}")
  message(STATUS "Creating ${SRC}")
  file(WRITE "${SRC}" "${SCR_CONTENT}")
  install(FILES "${SRC}" DESTINATION bin COMPONENT ${INSIGHT_INSTALL_COMPONENT})
endmacro(create_script)


set(IS_INSIGHTCAE_PROJECT 1) # activate depency of pdl-generated headers on pdl target
include(InsightCAE_CMakeFunctions)


include(CMakePackageConfigHelpers)

add_custom_target(cmake_dev_config ALL COMMENT "CMake development configuration")
set(INSIGHT_ConfigPackageLocation lib/cmake/insightcae)
SET(INSIGHT_CMAKE_CONFIG_DIR_BIN "${CMAKE_BINARY_DIR}/${INSIGHT_ConfigPackageLocation}")


if (INSIGHT_BUILD_TOOLKIT)

    find_package(Armadillo REQUIRED)

    find_package(GSL REQUIRED)

    if (WIN32 AND CMAKE_CROSSCOMPILING)
      # MXE: target python from the python-win package (<target prefix>/python3),
      # the interpreter (build-time scripts only) is the host python3 of the same minor version
      foreach(_root ${CMAKE_FIND_ROOT_PATH})
        file(GLOB _pylib "${_root}/python3/lib/libpython3.[0-9]*.dll.a")
        if (_pylib AND EXISTS "${_root}/python3/include/Python.h")
          list(GET _pylib 0 _pylib)
          set(Python3_INCLUDE_DIR "${_root}/python3/include" CACHE PATH "target python headers")
          set(Python3_LIBRARY "${_pylib}" CACHE FILEPATH "target python import library")
          set(INSIGHT_WIN_PYTHON_HOME "${_root}/python3" CACHE PATH "target python installation (python3XY.dll, Lib, DLLs)")
          break()
        endif()
      endforeach()
      if (NOT Python3_EXECUTABLE)
        find_program(Python3_EXECUTABLE NAMES python3 python NO_CMAKE_FIND_ROOT_PATH)
      endif()
    endif()
    find_package(Python3 COMPONENTS Interpreter Development)
    if (Python3_Development_FOUND)
        set(PYTHONLIBS_FOUND ON)
        # variables of the former FindPythonLibs module, still used throughout the project
        set(PYTHON_LIBRARY ${Python3_LIBRARIES})
        set(PYTHON_LIBRARIES ${Python3_LIBRARIES})
        set(PYTHON_INCLUDE_DIR ${Python3_INCLUDE_DIRS})
        set(PYTHON_INCLUDE_DIRS ${Python3_INCLUDE_DIRS})
        message(STATUS "Using Python ${Python3_VERSION}: ${Python3_LIBRARIES}")
    else()
        set(PYTHONLIBS_FOUND OFF)
        message(STATUS "No python libraries found - python analyses will be unavailable")
    endif()

    # modifies Boost_LIBRARIES for some reason, put it first!
    find_package(wt)

    set(BOOST_COMPONENTS
        regex
        filesystem
        date_time
        timer
        thread
        iostreams
        program_options
        )
    if (PYTHONLIBS_FOUND)
        list(APPEND BOOST_COMPONENTS python${Python3_VERSION_MAJOR}${Python3_VERSION_MINOR})
    endif()

    find_package(Boost COMPONENTS ${BOOST_COMPONENTS} REQUIRED)
    # boost::process v1 API (v2 is the default since boost 1.88)
    add_compile_definitions(BOOST_PROCESS_VERSION=1)

    add_subdirectory(CMake/vtkTargets)

endif()

include_directories(${ARMADILLO_INCLUDE_DIRS})
include_directories(${GSL_INCLUDE_DIR})
include_directories(${PYTHON_INCLUDE_DIRS})



function(JOIN VALUES GLUE OUTPUT)
  string (REPLACE ";" "${GLUE}" _TMP_STR "${VALUES}")
  set (${OUTPUT} "${_TMP_STR}" PARENT_SCOPE)
endfunction()




if (INSIGHT_BUILD_OPENFOAM)
    SET(INSIGHT_OF_ALIASES "")

    # detect all OpenFOAM installations defined in CMake/openfoam/versions
    include(openfoam/OpenFOAMDetection)
    insight_detect_openfoam_versions()

    create_script("insight.aliases.OpenFOAM"
"${INSIGHT_OF_ALIASES}
"
)

    # re-detection is a one-shot request
    if (INSIGHT_OF_REDETECT)
      set(INSIGHT_OF_REDETECT OFF CACHE BOOL "" FORCE)
    endif()

endif()


# Default OpenFOAM environment: used by the toolkit, if no environment is
# specified explicitly (e.g. empty parameter run/OFEname).
# It is the newest detected version (highest OF_VERSION, all forks). If no
# installation is detected (e.g. on Windows or without INSIGHT_BUILD_OPENFOAM),
# the following fallback is used.
set(INSIGHT_DEFAULT_OFE_FALLBACK        OFesi2606)
set(INSIGHT_DEFAULT_OFE_FALLBACK_ENV_ID 670)
set(INSIGHT_DEFAULT_OFE "" CACHE STRING
  "Default OpenFOAM environment (empty: newest detected OpenFOAM version)")
if (INSIGHT_DEFAULT_OFE)
  set(INSIGHT_DEFAULT_OFE_ID ${INSIGHT_DEFAULT_OFE})
elseif (INSIGHT_OF_DETECTED_VERSIONS)
  # list is ordered by OF_VERSION
  list(GET INSIGHT_OF_DETECTED_VERSIONS -1 INSIGHT_DEFAULT_OFE_ID)
else()
  set(INSIGHT_DEFAULT_OFE_ID ${INSIGHT_DEFAULT_OFE_FALLBACK})
endif()
get_property(INSIGHT_DEFAULT_OFE_ENV_ID GLOBAL PROPERTY INSIGHT_OF_${INSIGHT_DEFAULT_OFE_ID}_ENV_ID)
if (NOT INSIGHT_DEFAULT_OFE_ENV_ID)
  if (INSIGHT_DEFAULT_OFE_ID STREQUAL INSIGHT_DEFAULT_OFE_FALLBACK)
    set(INSIGHT_DEFAULT_OFE_ENV_ID ${INSIGHT_DEFAULT_OFE_FALLBACK_ENV_ID})
  else()
    message(FATAL_ERROR "INSIGHT_DEFAULT_OFE=${INSIGHT_DEFAULT_OFE_ID} is not a defined OpenFOAM version")
  endif()
endif()
message(STATUS "Default OpenFOAM environment: ${INSIGHT_DEFAULT_OFE_ID} (version ${INSIGHT_DEFAULT_OFE_ENV_ID})")


find_package(Intl REQUIRED)

include("CMake/Gettext_helpers.cmake")

macro(target_setup_gettext TARGET_NAME GETTEXT_DOMAIN)
    set(GETTEXT_TARGET "${TARGET_NAME}-gettext")
    set(GETTEXT_OUTPUT_DIR "locale")
    set(GETTEXT_LANGUAGES "en" "de")

    target_compile_definitions(${TARGET_NAME} PRIVATE "GETTEXT_DOMAIN=\"${GETTEXT_DOMAIN}\"")
    target_compile_definitions(${TARGET_NAME} PRIVATE "GETTEXT_OUTPUT_DIR=\"${GETTEXT_OUTPUT_DIR}\"")

    get_target_property(ALL_SOURCES ${TARGET_NAME} SOURCES)
    # optional additional sources, which are not part of the target
    # but whose strings belong to the same domain
    list(APPEND ALL_SOURCES ${ARGN})

    CONFIGURE_GETTEXT(
     DOMAIN ${GETTEXT_DOMAIN}
     TARGET_NAME ${GETTEXT_TARGET}
     SOURCES ${ALL_SOURCES}
     POTFILE_DESTINATION ${GETTEXT_OUTPUT_DIR}

     XGETTEXT_ARGS
      "--keyword=_"
      "--add-comments=TRANSLATORS:"
      "--package-name=${GETTEXT_DOMAIN}"
      "--package-version=${PROJECT_VERSION}"
      "--copyright-holder=hkroeger"
      "--no-location"

    MSGMERGE_ARGS
      "--no-location"


     LANGUAGES ${GETTEXT_LANGUAGES}
     BUILD_DESTINATION ${CMAKE_BINARY_DIR}/share/insight/${GETTEXT_OUTPUT_DIR}
     INSTALL_DESTINATION share/insight/${GETTEXT_OUTPUT_DIR}
     INSTALL_COMPONENT ${INSIGHT_INSTALL_COMPONENT}
     ALL
    )

    # make sure the translations are up to date, whenever the target itself is built
    add_dependencies(${TARGET_NAME} ${GETTEXT_TARGET})
endmacro(target_setup_gettext)

IF(INSIGHT_BUILD_PYTHONBINDINGS)
  FIND_PACKAGE(SWIG REQUIRED)
  # SWIG <= 4.2.0 passes by-value std::unique_ptr arguments without std::move
  # (wrapper compile error "use of deleted function unique_ptr(const unique_ptr&)")
  IF(SWIG_VERSION VERSION_LESS_EQUAL "4.2.0")
    MESSAGE(FATAL_ERROR "SWIG ${SWIG_VERSION} found (${SWIG_EXECUTABLE}), but the python bindings need SWIG > 4.2.0 (4.4.0 is known to work). Install a newer SWIG or set INSIGHT_BUILD_PYTHONBINDINGS=OFF.")
  ENDIF()
  set(UseSWIG_TARGET_NAME_PREFERENCE STANDARD)
  #set(USE_TARGET_INCLUDE_DIRECTORIES TRUE)
  INCLUDE(${SWIG_USE_FILE})
ENDIF()

set (CMAKE_CXX_STANDARD 17)
ADD_DEFINITIONS(
    -Wno-old-style-cast
    -ftemplate-depth=900
    -fpermissive 
    -Wno-deprecated
    -Wno-deprecated-declarations # OCCT 8 deprecates most TCollection/TopTools typedefs and Standard_* aliases
    -Wno-register # lots of warnings from fx32
    # Other flags
)




# OF_VERSIONS: the OpenFOAM versions, for which targets are created.
# Can be set to a subset before calling setup_*_target_OF; defaults to all detected versions.
# Either an explicit list (set(OF_VERSIONS OFesi2112 OFesi2506)) or a selection by
# fork and version range, e.g. select_OF_versions(FORK esi MIN OFesi1806)
# (see CMake/openfoam/OpenFOAMDetection.cmake).
macro(version_list_OF)
  if (NOT OF_VERSIONS)
    set(OF_VERSIONS ${INSIGHT_OF_DETECTED_VERSIONS})
  endif()
endmacro(version_list_OF)




macro(setup_exe_target_OF PRJ_NAME sources of_include_dirs of_libs include_dirs libs is_of_targets)
  version_list_OF()
  foreach (_ofvers ${OF_VERSIONS})
   if (${_ofvers}_FOUND)
    project(${PRJ_NAME}${_ofvers})
    
    #assemble list of full include paths
    set(${PRJ_NAME}_INCLUDE_DIRS ${include_dirs})
    foreach (_inc_dir ${of_include_dirs})
      list (APPEND ${PRJ_NAME}_INCLUDE_DIRS
      ${${_ofvers}_LIBSRC_DIR}/${_inc_dir}/lnInclude
      ${${_ofvers}_LIBSRC_DIR}/${_inc_dir}
      )
    endforeach()
    
    # dito for libs
    set(${PRJ_NAME}_LIBRARIES ${libs})
    foreach (_lib ${of_libs})
      list (APPEND ${PRJ_NAME}_LIBRARIES
      ${${_ofvers}_LIB_DIR}/lib${_lib}.so
      )
    endforeach()
    
    foreach (_targ ${is_of_targets})
      list (APPEND ${PRJ_NAME}_LIBRARIES
      ${_targ}${_ofvers}
      )
      list (APPEND ${PRJ_NAME}_INCLUDE_DIRS
      ${${_targ}${_ofvers}_SOURCE_DIR}
      )
    endforeach()

    setup_exe_target_for_OF(${_ofvers}
      ${PRJ_NAME}${_ofvers}
      "${sources}"
      "${PRJ_NAME}"
      "${${PRJ_NAME}_INCLUDE_DIRS}"
      "${${PRJ_NAME}_LIBRARIES}"
    )
   endif()
  endforeach()
endmacro(setup_exe_target_OF)




macro(setup_lib_target_OF PRJ_NAME sources of_include_dirs of_libs include_dirs libs is_of_targets)
  version_list_OF()
  foreach (_ofvers ${OF_VERSIONS})
   if (${_ofvers}_FOUND)
    project(${PRJ_NAME}${_ofvers})
    
    #assemble list of full include paths
    set(${PRJ_NAME}_INCLUDE_DIRS ${include_dirs})
    foreach (_inc_dir ${of_include_dirs} ${${_ofvers}_INC_DIRS})
      list (APPEND ${PRJ_NAME}_INCLUDE_DIRS
      ${${_ofvers}_LIBSRC_DIR}/${_inc_dir}/lnInclude
      ${${_ofvers}_LIBSRC_DIR}/${_inc_dir}
      )
    endforeach()
    
    # dito for libs
    set(${PRJ_NAME}_LIBRARIES ${libs})
    foreach (_lib ${of_libs})
      list (APPEND ${PRJ_NAME}_LIBRARIES
      ${${_ofvers}_LIB_DIR}/lib${_lib}.so
      )
    endforeach()
    foreach (_lib ${${_ofvers}_OF_LIBS})
      list (APPEND ${PRJ_NAME}_LIBRARIES
      ${${_ofvers}_LIB_DIR}/lib${_lib}.so
      )
    endforeach()

    
    #LIST(APPEND ${PRJ_NAME}_LIBRARIES ${${_ofvers}_LIBS})
    foreach (_targ ${is_of_targets})
      list (APPEND ${PRJ_NAME}_LIBRARIES
      ${_targ}${_ofvers}
      )
      list (APPEND ${PRJ_NAME}_INCLUDE_DIRS
      ${${_targ}${_ofvers}_SOURCE_DIR}
      )
    endforeach()

    setup_lib_target_for_OF(${_ofvers}
      ${PRJ_NAME}${_ofvers}
      "${sources}"
      "${PRJ_NAME}"
      "${${PRJ_NAME}_INCLUDE_DIRS}"
      "${${PRJ_NAME}_LIBRARIES}"
    )
   endif()
  endforeach()
endmacro(setup_lib_target_OF)




macro(setup_test_OF PRJ_NAME cmd)
  version_list_OF()
  foreach (_ofvers ${OF_VERSIONS})
   if (${_ofvers}_FOUND)
    add_test(NAME ${PRJ_NAME}${_ofvers} 
	COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/${cmd} ${_ofvers} ${${_ofvers}_ISCFG_BASHRC} ${CMAKE_CURRENT_SOURCE_DIR}
    ) 
   endif()
  endforeach()
endmacro()

macro(add_test_OF TESTNAME CMD)
    version_list_OF()
    foreach (_ofvers ${OF_VERSIONS})
     if (${_ofvers}_FOUND)
      add_test(
          NAME ${TESTNAME}${_ofvers}
          COMMAND bash -lc "source ${${_ofvers}_ISCFG_BASHRC};${CMD} ${_ofvers} ${ARGN}"
      )
     endif()
    endforeach()
endmacro()

macro(casebuilder_test_OF TEST_NAME INPUT_FILE)
  version_list_OF()
  foreach (_ofvers ${OF_VERSIONS})
   if (${_ofvers}_FOUND)
    set(TESTDIR ${CMAKE_CURRENT_BINARY_DIR}/${TEST_NAME}${_ofvers})
    add_test(NAME ${TEST_NAME}${_ofvers}
        COMMAND bash -c "mkdir -p ${TESTDIR} && cd ${TESTDIR} && rm -rf * && isofCaseBuilder -r ${CMAKE_CURRENT_SOURCE_DIR}/${INPUT_FILE} --ofe ${_ofvers}"
    )
   endif()
  endforeach()
endmacro()


# Registers a directory with analysis feature manifests (*.features) of a
# module (the label of its .module file), see test/analyses/README.md.
# The manifests are checked and their test configurations are turned into
# ctests, when tests are built. Add-ons, which are not configured, register
# nothing, so their tests simply don't exist.
#   insight_register_analysis_manifests(<module> <dir> [REQUIRES_MODULES <module>...])
function(insight_register_analysis_manifests MODULE DIR)
  cmake_parse_arguments(ARG "" "" "REQUIRES_MODULES" ${ARGN})
  get_filename_component(_dir ${DIR} ABSOLUTE BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
  if (INSIGHT_CURRENT_ADDON)
    set(_addon ${INSIGHT_CURRENT_ADDON})
  else()
    set(_addon core)
  endif()
  string(REPLACE ";" "," _req "${ARG_REQUIRES_MODULES}")
  set_property(GLOBAL APPEND PROPERTY INSIGHT_ANALYSIS_MANIFEST_DIRS
      "${MODULE}|${_dir}|${_addon}|${_req}")
endfunction()


macro(insight_workflow_test TEST_NAME INPUT_FILE)
    set(TESTDIR ${CMAKE_CURRENT_BINARY_DIR}/${TEST_NAME})
    add_test(NAME ${TEST_NAME}
        COMMAND bash -c "mkdir -p ${TESTDIR} && cd ${TESTDIR} && rm -rf * && cp ${CMAKE_CURRENT_SOURCE_DIR}/${INPUT_FILE} . && analyze ${INPUT_FILE}"
    )
endmacro()


macro(install_script NAME SCRIPTFILE)

  file(GLOB COPY_FILES
    RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    ${SCRIPTFILE})
  set(SRC "${CMAKE_CURRENT_SOURCE_DIR}/${SCRIPTFILE}")
  set(DST "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${SCRIPTFILE}")

  add_custom_command(
    MAIN_DEPENDENCY ${SRC}
    COMMAND ${CMAKE_COMMAND} -E copy ${SRC} ${DST}
    OUTPUT ${DST}
    )
  install(PROGRAMS ${SCRIPTFILE} ${SRC} DESTINATION bin COMPONENT ${INSIGHT_INSTALL_COMPONENT})

  add_library(${NAME} INTERFACE ${DST})

endmacro(install_script)



macro(copy_shared_files TARGETNAME DSTLOCATION)
  set(DSTS "")

  foreach (SHAREDFILE ${ARGN})
    file(GLOB COPY_FILES
      RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
      ${SHAREDFILE})
    get_filename_component(FNAME ${SHAREDFILE} NAME)
    set(SRC "${CMAKE_CURRENT_SOURCE_DIR}/${SHAREDFILE}")
    set(DST "${CMAKE_BINARY_DIR}/share/insight/${DSTLOCATION}/${FNAME}")
    add_custom_command(
      MAIN_DEPENDENCY ${SRC}
      COMMAND ${CMAKE_COMMAND} -E copy ${SRC} ${DST}
      OUTPUT ${DST}
    )
    install(FILES ${SHAREDFILE}
      DESTINATION share/insight/${DSTLOCATION}
      COMPONENT ${INSIGHT_INSTALL_COMPONENT})
    list(APPEND DSTS ${DST})
  endforeach()

  add_library(${TARGETNAME} INTERFACE ${DSTS})
endmacro(copy_shared_files)


macro(add_shared_file TARGET DSTLOCATION)

  string(REGEX REPLACE "[,\.;/\\ ]" "_" TARGETNAME ${DSTLOCATION})
  set(TARGETNAME "${TARGET}_files_${TARGETNAME}")
  copy_shared_files(${TARGETNAME} ${DSTLOCATION} ${ARGN})
  add_dependencies(${TARGET} ${TARGETNAME})

  # remember the configured analysis modules (used by test/analyses: module
  # files of add-ons, which were switched off, may remain in the build tree)
  if ("${DSTLOCATION}" STREQUAL "modules.d")
    foreach(_modfile ${ARGN})
      get_filename_component(_modlabel ${_modfile} NAME_WE)
      set_property(GLOBAL APPEND PROPERTY INSIGHT_CONFIGURED_MODULES ${_modlabel})
    endforeach()
  endif()

endmacro(add_shared_file)



macro(install_shared_directory NAME SHAREDDIR DSTLOCATION)

  file(GLOB COPY_FILES
    RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/${SHAREDDIR}
    ${SHAREDDIR}/*)

  SET(DSTS "")
  foreach(file ${COPY_FILES})
   set(SRC "${CMAKE_CURRENT_SOURCE_DIR}/${SHAREDDIR}/${file}")
   set(DST "${CMAKE_BINARY_DIR}/share/insight/${DSTLOCATION}/${file}")

   add_custom_command(
     MAIN_DEPENDENCY ${SRC}
     COMMAND ${CMAKE_COMMAND} -E copy ${SRC} ${DST}
     OUTPUT ${DST}
     )
   LIST(APPEND DSTS ${DST})
   install(FILES ${SHAREDDIR}/${file} DESTINATION share/insight/${DSTLOCATION} COMPONENT ${INSIGHT_INSTALL_COMPONENT})
  endforeach()

  add_library(${NAME} INTERFACE ${DSTS})

endmacro(install_shared_directory)




macro (add_sources SRCS)
    #message("ARGC='${ARGC}' ARGV='${ARGV}' ARGN='${ARGN}'")
    file (RELATIVE_PATH _relPath "${PROJECT_SOURCE_DIR}" "${CMAKE_CURRENT_LIST_DIR}")
    #message("relPath='${_relPath}'")
    foreach (_src ${ARGN})
        if (_relPath)
            list (APPEND ${SRCS} "${_relPath}/${_src}")
        else()
            list (APPEND ${SRCS} "${_src}")
        endif()
    endforeach()
    if (_relPath)
        # propagate SRCS to parent directory
        set (${SRCS} ${${SRCS}} PARENT_SCOPE)
    endif()
endmacro()




macro (add_include_dir VARNAME)
list (APPEND ${VARNAME}
 ${CMAKE_CURRENT_LIST_DIR}
)
set (${VARNAME} ${${VARNAME}} PARENT_SCOPE)
endmacro()




########################################################################################
##
##   Python integration

macro (get_python_install_path PATHVARNAME INSTALL_PREFIX)
 execute_process(
         COMMAND ${Python3_EXECUTABLE} -c "import sysconfig; print( sysconfig.get_path( 'purelib', 'posix_prefix', vars={'base': '${INSTALL_PREFIX}', 'platbase': '${INSTALL_PREFIX}'} ) )"
    OUTPUT_VARIABLE _ABS_PYTHON_MODULE_PATH
    OUTPUT_STRIP_TRAILING_WHITESPACE
 )
 get_filename_component ( _ABS_PYTHON_MODULE_PATH ${_ABS_PYTHON_MODULE_PATH} ABSOLUTE )
 set ( ${PATHVARNAME} ${_ABS_PYTHON_MODULE_PATH} )
 file ( RELATIVE_PATH _REL_PYTHON_MODULE_PATH ${CMAKE_INSTALL_PREFIX} ${_ABS_PYTHON_MODULE_PATH} )
 set ( ${PATHVARNAME}_REL ${_REL_PYTHON_MODULE_PATH} )
endmacro()


get_python_install_path(INSIGHT_INSTALL_PYTHON_PATH ${CMAKE_INSTALL_PREFIX})
get_python_install_path(INSIGHT_PYTHON_PATH ${CMAKE_BINARY_DIR})

set(CMAKE_SWIG_OUTDIR ${INSIGHT_PYTHON_PATH}/Insight)

macro (add_pybindings TARGETNAME IFFILE LIBS)
  IF(INSIGHT_BUILD_PYTHONBINDINGS)
    set(PYTARGET ${TARGETNAME}_python)
    set_property(SOURCE ${IFFILE} PROPERTY CPLUSPLUS ON)
    set_property(SOURCE ${IFFILE} PROPERTY INCLUDE_DIRECTORIES ${toolkit_SOURCE_DIR})
    set_property(SOURCE ${IFFILE} PROPERTY SWIG_MODULE_NAME ${TARGETNAME})
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.20")
      # let swig write a depfile (-MD) listing all %include'd .i files and headers.
      # Must be a source property set before swig_add_library, which evaluates it.
      set_property(SOURCE ${IFFILE} PROPERTY USE_SWIG_DEPENDENCIES TRUE)
    endif()
    swig_add_library(${PYTARGET}
        LANGUAGE python
        SOURCES ${IFFILE})
    target_link_libraries(${PYTARGET} ${LIBS})
    # the module is installed as a file (not as a target), so CMake does not
    # rewrite its RPATH on installation: use the relative install RPATH in the build dir too
    file(RELATIVE_PATH _pyrel_libdir ${CMAKE_SWIG_OUTDIR} ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
    set_target_properties(${PYTARGET}
        PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_SWIG_OUTDIR}
                   BUILD_WITH_INSTALL_RPATH TRUE
                   INSTALL_RPATH "$ORIGIN/${_pyrel_libdir}"
        )
    INSTALL ( FILES $<TARGET_FILE:${PYTARGET}> DESTINATION ${INSIGHT_INSTALL_PYTHON_PATH_REL}/Insight COMPONENT ${INSIGHT_INSTALL_COMPONENT})
    INSTALL ( FILES ${CMAKE_SWIG_OUTDIR}/${TARGETNAME}.py DESTINATION ${INSIGHT_INSTALL_PYTHON_PATH_REL}/Insight COMPONENT ${INSIGHT_INSTALL_COMPONENT})
  ENDIF()
endmacro()


macro(install_package_script PACKAGENAME)

  set(DSTS "")
  foreach (_src ${ARGN})

    STRING(REPLACE "/" "_" TARGNAME ${PACKAGENAME}_${_src})
    STRING(REPLACE "." "_" TARGNAME ${TARGNAME})
    file(GLOB COPY_FILES
      RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
      ${_src})
    set(SRC "${CMAKE_CURRENT_SOURCE_DIR}/${_src}")
    set(DST "${INSIGHT_PYTHON_PATH}/Insight/${PACKAGENAME}/${_src}")

    add_custom_command(
      MAIN_DEPENDENCY ${SRC}
      COMMAND ${CMAKE_COMMAND} -E copy ${SRC} ${DST}
      OUTPUT ${DST}
    )
    LIST(APPEND DSTS ${DST})

    get_filename_component(DST_DIR ${INSIGHT_INSTALL_PYTHON_PATH_REL}/Insight/${PACKAGENAME}/${_src} DIRECTORY)
    install(
      FILES ${_src}
      DESTINATION ${DST_DIR} #share/insight/python/Insight/${PACKAGENAME}
      COMPONENT ${INSIGHT_INSTALL_COMPONENT}
      )
  endforeach()

  add_library(${PACKAGENAME}_files INTERFACE ${DSTS})

endmacro(install_package_script)









add_subdirectory(src)
add_subdirectory(share)
add_subdirectory(test)
if (EXISTS ${CMAKE_SOURCE_DIR}/doc/CMakeLists.txt)
  add_subdirectory(doc)
else()
  message(STATUS "doc submodule not checked out: documentation is not built")
endif()


SET(CPACK_PACKAGE_INSTALL_DIRECTORY "CMake ${CMake_VERSION_MAJOR}.${CMake_VERSION_MINOR}")

set(PACKAGE_VERSION ${CPACK_PACKAGE_VERSION_MAJOR}.${CPACK_PACKAGE_VERSION_MINOR}.${CPACK_PACKAGE_VERSION_PATCH})
if(WIN32)

  # The Windows installer is made by ci/windows (NSIS). The Linux package
  # naming below must not be used, even if the cross build container has
  # dpkg or /etc/os-release: it would put e.g. "~ubuntu-resolute" into
  # PACKAGE_VERSION and InsightCAEConfigVersion.cmake.
  message(STATUS "Package version: ${PACKAGE_VERSION}")

elseif(DPKG_PROGRAM)

  SET(CPACK_GENERATOR "DEB")
  # Let dpkg-shlibdeps derive the dependencies on system libraries, so that the
  # package names match the distribution release the package is built on
  # (e.g. libpoppler-cpp0v5 on jammy vs. libpoppler-cpp3 on resolute).
  # Libraries without package info (the thirdparty libraries in /opt/insightcae)
  # are skipped, CPack passes --ignore-missing-info. They are found through
  # LD_LIBRARY_PATH, so cpack has to run with the thirdparty environment sourced.
  # Our own libraries are looked up in the package itself.
  set (CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set (CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS ${CMAKE_INSTALL_PREFIX}/lib) # needs CMake >= 3.20
  execute_process(
    COMMAND ${DPKG_PROGRAM} --print-architecture
    OUTPUT_VARIABLE CPACK_DEBIAN_PACKAGE_ARCHITECTURE
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  execute_process(
    COMMAND lsb_release -cs
    OUTPUT_VARIABLE CPACK_DEBIAN_SYSTEM_DISTRIBUTION_CODENAME
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  execute_process(
    COMMAND bash -c "lsb_release -as 2>/dev/null|sed -n '1p'|tr -d '\n'|tr '[:lower:][:upper:]' '[:lower:][:lower:]'"
    OUTPUT_VARIABLE CPACK_DEBIAN_SYSTEM_DISTRIBUTION_NAME
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )

  set(CPACK_PACKAGE_VERSION_PATCH ${CPACK_PACKAGE_VERSION_PATCH}~${CPACK_DEBIAN_SYSTEM_DISTRIBUTION_NAME}-${CPACK_DEBIAN_SYSTEM_DISTRIBUTION_CODENAME})
  set(PACKAGE_VERSION ${PACKAGE_VERSION}~${CPACK_DEBIAN_SYSTEM_DISTRIBUTION_NAME}-${CPACK_DEBIAN_SYSTEM_DISTRIBUTION_CODENAME})
  message(STATUS "Package version: ${PACKAGE_VERSION}")

  set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME_LOWERCASE}_${PACKAGE_VERSION}_${CPACK_DEBIAN_PACKAGE_ARCHITECTURE}")
  # dependencies which are not linked (tools, thirdparty packages)
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "${INSIGHT_THIRDPARTY_DEPENDENCIES_PACKAGE}")

else()

 if(EXISTS /etc/redhat-release)
   SET(CPACK_GENERATOR "RPM")
   execute_process(
      COMMAND bash -c "cut -f 1 -d ' ' /etc/redhat-release | tr '[:lower:][:upper:]' '[:lower:][:lower:]'"
      OUTPUT_VARIABLE CPACK_RPM_SYSTEM_NAME
      OUTPUT_STRIP_TRAILING_WHITESPACE
   )
   execute_process(
      COMMAND bash -c "cut -f 4 -d ' ' /etc/redhat-release |cut -f 1 -d '.'"
      OUTPUT_VARIABLE CPACK_RPM_SYSTEM_VERSION
      OUTPUT_STRIP_TRAILING_WHITESPACE
   )
   execute_process(
     COMMAND uname -m
     OUTPUT_VARIABLE CPACK_RPM_PACKAGE_ARCHITECTURE
     OUTPUT_STRIP_TRAILING_WHITESPACE
   )
 elseif(EXISTS /etc/os-release)
    SET(CPACK_GENERATOR "RPM")
    execute_process(
        COMMAND bash -c "grep '^ID=\\\".*\\\"' /etc/os-release|sed -e 's/ID=\\\"\\(.*\\)\\\"/\\1/g'"
        OUTPUT_VARIABLE CPACK_RPM_SYSTEM_NAME
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if (CPACK_RPM_SYSTEM_NAME STREQUAL "opensuse-leap")
      set(CPACK_RPM_SYSTEM_NAME "leap")
    endif()
    
    execute_process(
        COMMAND bash -c "grep '^VERSION_ID=\\\".*\\\"' /etc/os-release|sed -e 's/VERSION_ID=\\\"\\(.*\\)\\\"/\\1/g'|cut -f 1 -d '.'"
        OUTPUT_VARIABLE CPACK_RPM_SYSTEM_VERSION
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    execute_process(
        COMMAND uname -m
        OUTPUT_VARIABLE CPACK_RPM_PACKAGE_ARCHITECTURE
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
 endif()
 
 if (CPACK_RPM_SYSTEM_NAME)
   set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME_LOWERCASE}_${CPACK_PACKAGE_VERSION_MAJOR}.${CPACK_PACKAGE_VERSION_MINOR}-${CPACK_PACKAGE_VERSION_PATCH}~${CPACK_RPM_SYSTEM_NAME}-${CPACK_RPM_SYSTEM_VERSION}.${CPACK_RPM_PACKAGE_ARCHITECTURE}")
   # depend on the dependency metapackage of the generation we were built against
   # (a file dependency like /opt/insightcae/bin/insight_setthirdpartyenv.sh would
   # be satisfied by every generation)
   set(CPACK_RPM_PACKAGE_REQUIRES "${INSIGHT_THIRDPARTY_DEPENDENCIES_PACKAGE}")
   set(CPACK_RPM_SPEC_MORE_DEFINE "%define __python python3")
 endif()

endif()


write_basic_package_version_file(
  "${INSIGHT_CMAKE_CONFIG_DIR_BIN}/InsightCAEConfigVersion.cmake"
  VERSION ${PACKAGE_VERSION}
  COMPATIBILITY AnyNewerVersion
)
add_custom_command(
 TARGET cmake_dev_config
 COMMAND ${CMAKE_COMMAND} -E
     copy ${CMAKE_SOURCE_DIR}/CMake/InsightCAE_CMakeFunctions.cmake ${CMAKE_SOURCE_DIR}/CMake/win32_filtered_def.py ${INSIGHT_CMAKE_CONFIG_DIR_BIN}
 COMMAND ${CMAKE_COMMAND} -E
     copy ${CMAKE_SOURCE_DIR}/gen-sets.py ${CMAKE_BINARY_DIR}/bin
)
install(
  FILES ${CMAKE_SOURCE_DIR}/CMake/InsightCAE_CMakeFunctions.cmake ${CMAKE_SOURCE_DIR}/CMake/win32_filtered_def.py
  DESTINATION ${INSIGHT_ConfigPackageLocation}
  COMPONENT ${INSIGHT_INSTALL_COMPONENT}
)
install(
    FILES ${CMAKE_SOURCE_DIR}/gen-sets.py
    DESTINATION bin
    COMPONENT ${INSIGHT_INSTALL_COMPONENT}
)

set(_inccmd "")
foreach(_f ${TARGETS_TO_INSTALL})
    set(_inccmd "${_inccmd}\ninclude(\"\${CMAKE_CURRENT_LIST_DIR}/${_f}\")")
endforeach()
configure_file(CMake/InsightCAEConfig.cmake.in
  "${INSIGHT_CMAKE_CONFIG_DIR_BIN}/InsightCAEConfig.cmake"
  @ONLY #COPYONLY
)


install(
  FILES
    "${INSIGHT_CMAKE_CONFIG_DIR_BIN}/InsightCAEConfig.cmake"
    "${INSIGHT_CMAKE_CONFIG_DIR_BIN}/InsightCAEConfigVersion.cmake"
  DESTINATION
    ${INSIGHT_ConfigPackageLocation}
  COMPONENT
    ${INSIGHT_INSTALL_COMPONENT}
)

INCLUDE(CPack)
