project(insightVtk)

# A single VTK installation is used for onscreen (GUI) and offscreen (batch)
# rendering. The render window implementation is selected at runtime by VTK
# (X11, EGL or OSMesa, see VTK_DEFAULT_OPENGL_WINDOW).

unset(VTKm_DIR CACHE)

set(INSIGHT_VTK_COMPONENTS
    FiltersCore
    FiltersGeneral
    FiltersSources
    FiltersGeneric
    FiltersExtraction
    FiltersPoints
    FiltersFlowPaths
    FiltersVerdict
    FiltersParallel
    FiltersProgrammable
    CommonColor
    CommonCore
    CommonDataModel
    CommonMisc
    CommonExecutionModel
    IOLegacy
    IOGeometry
    IOExport
    IOImage
    IOXML
    ImagingCore
    RenderingCore
    RenderingFreeType
    RenderingLabel
    RenderingOpenGL2
    RenderingVolume
    RenderingVolumeOpenGL2
    RenderingAnnotation
    InteractionWidgets
    InteractionStyle
)
if (INSIGHT_BUILD_GUICOMPONENTS)
    list(APPEND INSIGHT_VTK_COMPONENTS GUISupportQt)
endif()

find_package(VTK
    COMPONENTS ${INSIGHT_VTK_COMPONENTS}
    REQUIRED
    NO_CMAKE_PATH NO_CMAKE_ENVIRONMENT_PATH
    HINTS ${VTK_DIR}
)
message(STATUS "Using VTK ${VTK_VERSION} from ${VTK_DIR}")

set(LIBS "")
set(INCS "")

# optional: vtk-dicom reader (git submodule)
set(VTKDICOM_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/vtk-dicom")
if (EXISTS "${VTKDICOM_SOURCE_DIR}/CMakeLists.txt")

    include(ExternalProject)

    if (WIN32)
      set(VTKDICOM_LIBNAME libvtkDICOM-pvis.dll.a)
    else()
      set(VTKDICOM_LIBNAME libvtkDICOM-pvis.so)
    endif()

    if (PYTHON_LIBRARY)
      cmake_path(GET PYTHON_LIBRARY PARENT_PATH PY3ROOT)
      cmake_path(GET PY3ROOT PARENT_PATH PY3ROOT) # two dirs up
      set(VTKDICOM_PYARGS -DPython3_ROOT_DIR=${PY3ROOT})
    endif()

    if (CMAKE_CROSSCOMPILING)
      # vtk-dicom needs VTK's host wrapping tools in a cross build.
      # MXE builds them into <mxe>/usr/<build triplet>/vtkCompileTools-9
      if (NOT VTKCompileTools_DIR)
        get_filename_component(_mxe_usr "${CMAKE_FIND_ROOT_PATH}" DIRECTORY)
        file(GLOB _vtkct_dirs "${_mxe_usr}/*/vtkCompileTools-9")
        if (_vtkct_dirs)
          list(GET _vtkct_dirs 0 _vtkct_dir)
        endif()
        set(VTKCompileTools_DIR "${_vtkct_dir}" CACHE PATH "host VTK compile tools (cross build)")
      endif()
      list(APPEND VTKDICOM_PYARGS -DVTKCompileTools_DIR=${VTKCompileTools_DIR})
    endif()

    ExternalProject_Add( vtkdicom
       DOWNLOAD_COMMAND "" # Disable download
       SOURCE_DIR "${VTKDICOM_SOURCE_DIR}"
       INSTALL_DIR ${CMAKE_BINARY_DIR}
       CMAKE_COMMAND ${CMAKE_WRAPPER}
       CMAKE_ARGS
         -DBUILD_SHARED_LIBS=ON
         -DBUILD_PYTHON_WRAPPERS=OFF
         -DBUILD_PROGRAMS=OFF
         -DCMAKE_BUILD_TYPE=Release
         -DVTK_DIR=${VTK_DIR}
         ${VTKDICOM_PYARGS}
         -DVTK_VERSIONED_INSTALL=OFF
         -DDICOM_VERSIONED_INSTALL=OFF # defaults to ON and overrides the above: headers would go to include/vtk-<version>
         -DDICOM_CUSTOM_LIBRARY_SUFFIX=pvis
         -DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>
         -DCMAKE_INSTALL_LIBDIR=lib
       BUILD_BYPRODUCTS <INSTALL_DIR>/lib/${VTKDICOM_LIBNAME}
    )
    ExternalProject_Get_Property( vtkdicom INSTALL_DIR )

    list(APPEND LIBS ${INSTALL_DIR}/lib/${VTKDICOM_LIBNAME})
    list(APPEND INCS $<BUILD_INTERFACE:${INSTALL_DIR}/include/vtk>)

    if (WIN32)
      install(DIRECTORY ${INSTALL_DIR}/bin/
        DESTINATION bin
        FILES_MATCHING PATTERN "libvtkDICOM*.dll*")
    endif()
    install(DIRECTORY ${INSTALL_DIR}/lib/
      DESTINATION lib
      FILES_MATCHING PATTERN "libvtkDICOM*.so*" PATTERN "libvtkDICOM*.dll*")

    set(INSIGHT_HAVE_VTKDICOM ON PARENT_SCOPE)
else()
    message(STATUS "vtk-dicom sources not present (git submodule not checked out): DICOM reader is not built")
endif()

if (INSIGHT_BUILD_MEDREADER)
    # built as ExternalProject in src/extensions/paraview
    if (WIN32)
      list(APPEND LIBS ${CMAKE_BINARY_DIR}/medreader/lib/libvtkMedReader-pvis.dll.a)
    else()
      list(APPEND LIBS ${CMAKE_BINARY_DIR}/medreader/lib/libvtkMedReader-pvis.so)
    endif()
    list(APPEND INCS
        $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/medreader/include>
        $<INSTALL_INTERFACE:include>
    )
endif()

# Resolve the imported VTK targets into library files, so that the exported
# InsightCAE targets do not depend on the VTK CMake package.
macro(insight_vtk_add_imported_libs _target)
    if (TARGET ${_target} AND NOT _insight_vtk_visited_${_target})
        set(_insight_vtk_visited_${_target} ON)
        get_target_property(_type ${_target} TYPE)
        if (NOT _type STREQUAL "INTERFACE_LIBRARY")
            get_target_property(_loc ${_target} IMPORTED_LOCATION_RELEASE)
            if (NOT _loc)
                get_target_property(_loc ${_target} IMPORTED_LOCATION)
            endif()
            if (_loc)
                list(APPEND LIBS ${_loc})
            endif()
        endif()
        get_target_property(_incs ${_target} INTERFACE_INCLUDE_DIRECTORIES)
        if (_incs)
            list(APPEND INCS ${_incs})
        endif()
        get_target_property(_deps ${_target} INTERFACE_LINK_LIBRARIES)
        if (_deps)
            foreach (_d ${_deps})
                # strip $<LINK_ONLY:...>
                string(REGEX REPLACE "^\\$<LINK_ONLY:(.*)>$" "\\1" _d "${_d}")
                if (_d MATCHES "^VTK::")
                    insight_vtk_add_imported_libs(${_d})
                endif()
            endforeach()
        endif()
    endif()
endmacro()

foreach (_l ${VTK_LIBRARIES})
    insight_vtk_add_imported_libs(${_l})
endforeach()
list(REMOVE_DUPLICATES LIBS)
list(REMOVE_DUPLICATES INCS)

add_library(insightVtk INTERFACE)
target_include_directories(insightVtk INTERFACE ${INCS})
target_link_libraries(insightVtk INTERFACE ${LIBS})
if (TARGET vtkdicom)
    add_dependencies(insightVtk vtkdicom)
endif()

# Note: the object factory modules (RenderingOpenGL2 etc.) are initialized
# explicitly in the code (see VTKOffscreenScene, IQVTKCADModel3DViewer).

install(
    TARGETS insightVtk EXPORT insightVtk_targets
    LIBRARY DESTINATION lib
    COMPONENT ${INSIGHT_INSTALL_COMPONENT}
    )
export(EXPORT insightVtk_targets
  FILE "${INSIGHT_CMAKE_CONFIG_DIR_BIN}/InsightCAEVtkTarget.cmake"
  NAMESPACE insight::
)
install(EXPORT insightVtk_targets
  FILE InsightCAEVtkTarget.cmake
  NAMESPACE insight::
  DESTINATION ${INSIGHT_ConfigPackageLocation}
)
