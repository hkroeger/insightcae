# Try to find OCC
# Once done this will define
#
# OCC_FOUND          - system has OCC - OpenCASCADE
# OCC_INCLUDE_DIR    - where the OCC include directory can be found
# OCC_LIBRARY_DIR    - where the OCC library directory can be found
# OCC_LIBRARIES      - Link this to use OCC
# OCC_OCAF_LIBRARIES - Link this to use OCC OCAF framework

if (NOT INSIGHT_FORCE_OCC)
 find_package(OCE QUIET)
else()
 set(OCE_FOUND FALSE)
endif()

if (OCE_FOUND)

 set(OCC_LIBRARIES ${OCE_LIBRARIES})
 message(AUTHOR_WARNING "need to sort out OCE libraries that have libGL dependency to make offscreen rendering with VTK working properly")
 set(OCC_GUI_LIBRARIES "")

 set(OCC_INCLUDE_DIRS ${OCE_INCLUDE_DIR} ${OCE_INCLUDE_DIRS})
 set(OCC_INCLUDE_DIR ${OCC_INCLUDE_DIRS})

else()

 message(STATUS "OCE not found, looking for OpenCASCADE")
 find_package(OpenCASCADE)
 set(OCC_FOUND ${OpenCASCADE_FOUND})

 if (WIN32)
   # OpenCASCADE's config appends _WIN32_WINNT=0x0601 (Windows 7) to the
   # directory compile definitions, while Qt6 targets define 0x0A00
   # (Windows 10, the minimum of Qt6). The mismatch gives a "redefined"
   # warning in every Qt-using file; use the Qt6 value everywhere.
   get_directory_property(_occ_defs COMPILE_DEFINITIONS)
   list(TRANSFORM _occ_defs REPLACE "_WIN32_WINNT=0x0601" "_WIN32_WINNT=0x0A00")
   set_directory_properties(PROPERTIES COMPILE_DEFINITIONS "${_occ_defs}")
 endif()

 set(OCC_LIBRARIES
     ${OpenCASCADE_FoundationClasses_LIBRARIES}
     ${OpenCASCADE_ModelingData_LIBRARIES}
     ${OpenCASCADE_ModelingAlgorithms_LIBRARIES}

     #${OpenCASCADE_DataExchange_LIBRARIES} # split in libs with and without libGL dependency
     )

 if ("${OpenCASCADE_MAJOR_VERSION}.${OpenCASCADE_MINOR_VERSION}" VERSION_GREATER_EQUAL 7.8)
   # since OCCT 7.8, the data exchange toolkits are merged into TKDE*
   list(APPEND OCC_LIBRARIES
     TKXSBase TKDE TKDESTEP TKDEIGES TKDESTL # only those without GL dependency
     )
   set(OCC_GUI_LIBRARIES
     TKXCAF TKDEVRML TKXmlXCAF TKBinXCAF TKRWMesh
     )
 else()
   list(APPEND OCC_LIBRARIES
     TKXSBase TKSTEPBase TKSTEPAttr TKSTEP209 TKSTEP TKIGES TKSTL # only those without GL dependency
     )
   set(OCC_GUI_LIBRARIES
     TKXCAF TKXDEIGES TKXDESTEP TKVRML TKXmlXCAF TKBinXCAF TKRWMesh
     )
 endif()
 list(APPEND OCC_GUI_LIBRARIES
     ${OpenCASCADE_Visualization_LIBRARIES}
     ${OpenCASCADE_ApplicationFramework_LIBRARIES}
     )

 set(OCC_INCLUDE_DIRS ${OpenCASCADE_INCLUDE_DIR})
 set(OCC_INCLUDE_DIR ${OpenCASCADE_INCLUDE_DIR})
endif()




if (OCE_FOUND OR OCC_FOUND)

 file(READ "${OCC_INCLUDE_DIR}/Standard_Version.hxx" version_header)

 string(REGEX MATCH "#define *.*_VERSION_MAJOR *([0-9]+)" matched_line "${version_header}")
 string(REGEX REPLACE "#define *.*_VERSION_MAJOR *([0-9]+)" "\\1" OCC_VERSION_MAJOR "${matched_line}")

 string(REGEX MATCH "#define *.*_VERSION_MINOR *([0-9]+)" matched_line "${version_header}")
 string(REGEX REPLACE "#define *.*_VERSION_MINOR *([0-9]+)" "\\1" OCC_VERSION_MINOR "${matched_line}")

 string(REGEX MATCH "#define *.*_VERSION_MAINTENANCE *([0-9]+)" matched_line "${version_header}")
 string(REGEX REPLACE "#define *.*_VERSION_MAINTENANCE *([0-9]+)" "\\1" OCC_VERSION_MAINTENANCE "${matched_line}")

 message(STATUS "Found OCC/OCE ${OCC_VERSION_MAJOR}.${OCC_VERSION_MINOR}.${OCC_VERSION_MAINTENANCE}")

endif()
