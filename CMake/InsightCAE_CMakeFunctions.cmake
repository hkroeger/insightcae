
# Capture the directory of this file at include time so macros can reference
# sibling scripts regardless of where the macro is called from.
set(_INSIGHT_CMAKE_DIR ${CMAKE_CURRENT_LIST_DIR})


# On WIN32 (MinGW), export the symbols of a shared library through a .def
# file generated at link time instead of --export-all-symbols. The .def omits
# template instantiations of std/boost/arma/Eigen, which every consumer
# instantiates itself anyway. Needed for libraries with more than 65535
# external symbols (PE export ordinal limit), e.g. toolkit.
function(insight_win32_filtered_exports TARGETNAME)
  if (NOT WIN32)
    return()
  endif()
  if (NOT Python3_EXECUTABLE)
    find_program(Python3_EXECUTABLE NAMES python3 python NO_CMAKE_FIND_ROOT_PATH)
  endif()
  # CMAKE_NM may be the host nm (seen with the MXE toolchain), so take the
  # binutils prefix from the compiler (e.g. x86_64-w64-mingw32.shared-g++)
  get_filename_component(_cxxdir "${CMAKE_CXX_COMPILER}" DIRECTORY)
  get_filename_component(_cxxname "${CMAKE_CXX_COMPILER}" NAME)
  string(REGEX REPLACE "(g\\+\\+|c\\+\\+|clang\\+\\+)(\\.exe)?$" "" _prefix "${_cxxname}")
  find_program(INSIGHT_WIN32_NM NAMES ${_prefix}nm nm
    HINTS ${_cxxdir} NO_CMAKE_FIND_ROOT_PATH)
  find_program(INSIGHT_WIN32_CXXFILT NAMES ${_prefix}c++filt c++filt
    HINTS ${_cxxdir} NO_CMAKE_FIND_ROOT_PATH)
  if (NOT INSIGHT_WIN32_NM OR NOT INSIGHT_WIN32_CXXFILT)
    message(FATAL_ERROR "insight_win32_filtered_exports: ${_prefix}nm / ${_prefix}c++filt not found")
  endif()
  set(_dir ${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${TARGETNAME}_exports)
  set(_def ${_dir}/${TARGETNAME}.def)
  file(GENERATE
    OUTPUT ${_dir}/objects.rsp
    CONTENT "$<JOIN:$<TARGET_OBJECTS:${TARGETNAME}>,\n>\n"
  )
  add_custom_command(TARGET ${TARGETNAME} PRE_LINK
    COMMAND ${Python3_EXECUTABLE} ${_INSIGHT_CMAKE_DIR}/win32_filtered_def.py
            ${INSIGHT_WIN32_NM} ${INSIGHT_WIN32_CXXFILT} ${_def} $<TARGET_FILE_NAME:${TARGETNAME}>
            ${_dir}/objects.rsp
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    COMMENT "Generating filtered export list for ${TARGETNAME}"
    VERBATIM
  )
  target_link_options(${TARGETNAME} PRIVATE ${_def})
  set_target_properties(${TARGETNAME} PROPERTIES INSIGHT_FILTERED_EXPORTS ON)
endfunction()

macro(install_headers NAME HEADERS)
  foreach (_hdr ${HEADERS})
      file (RELATIVE_PATH _relName "${CMAKE_CURRENT_LIST_DIR}" ${_hdr})
      get_filename_component(_pd ${_relName} DIRECTORY)
      # normalize: no "//" or ".." or trailing slash in install destination (CMP0177)
      file (RELATIVE_PATH _hdrDest "/" "/include/insightcae/${_pd}")
      add_custom_command(
          TARGET ${NAME} POST_BUILD
          COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/include/insightcae/${_pd}
          COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_hdr} ${CMAKE_BINARY_DIR}/include/insightcae/${_relName}
      )
      install(
        FILES ${_hdr}
        DESTINATION ${_hdrDest}
        COMPONENT ${INSIGHT_INSTALL_COMPONENT}
      )
 endforeach()
endmacro(install_headers)


## installs headers and PDL-generated headers
macro (target_add_PDL TARGETNAME)
  if (NOT DEFINED INSIGHT_PDL_OUT_OF_LINE)
    set(INSIGHT_PDL_OUT_OF_LINE ON)
  endif()
  set(PDL pdl)
  set(GENSETSPY gen-sets.py)
  if (IS_INSIGHTCAE_PROJECT AND NOT CMAKE_CROSSCOMPILING)
      set(GENSETSPY ${CMAKE_SOURCE_DIR}/gen-sets.py)
      set(PDL "${CMAKE_BINARY_DIR}/bin/pdl")
      list(APPEND PDLDEPS ${PDL} ${GENSETSPY})
  endif()

  # find all headers in target's sources, store in HEADERS
  # (reset first: this is a macro, the variable would otherwise
  #  accumulate the headers of previous calls in the same or a parent directory)
  set(HEADERS "")
  get_target_property(FILES ${TARGETNAME} SOURCES)
  foreach (_hdrrel ${FILES})
    get_filename_component(_ext ${_hdrrel} EXT)
    if (_ext STREQUAL ".h")
        if (NOT IS_ABSOLUTE ${_hdrrel})
            set(_hdr ${CMAKE_CURRENT_SOURCE_DIR}/${_hdrrel})
        else()
            set(_hdr ${_hdrrel})
        endif()
        LIST(APPEND HEADERS ${_hdr})
    endif()
  endforeach()

  #mark headers for inclusion in installation
  install_headers(${TARGETNAME} "${HEADERS}")

  # examine each header for PDL code
  foreach (_hdr ${HEADERS})

    # basename into BN
    get_filename_component(BN ${_hdr} NAME_WE)

    list (APPEND ${TARGETNAME}_TIMESTAMPS ${BN}_pdl.timestamp)

    set(DEPS ${PDLDEPS})
    list(APPEND DEPS ${_hdr})

    # Headers containing PDL blocks get a generated source file ${BN}_pdl.cpp,
    # which contains the member function definitions of the parameter structs.
    # They are then compiled once instead of in every includer.
    # (A PDL block, which is added to a header later, is generated inline until the next reconfigure.)
    set(_pdl_cpp_args "")
    set(_pdl_cpp_byproducts "")
    if (INSIGHT_PDL_OUT_OF_LINE)
      file(STRINGS ${_hdr} _pdl_blocks REGEX "^PARAMETERSET>>>")
      if (_pdl_blocks)
        set(_pdl_cpp ${CMAKE_CURRENT_BINARY_DIR}/${BN}_pdl.cpp)
        set(_pdl_cpp_args "--pdl-cpp=${_pdl_cpp}")
        set(_pdl_cpp_byproducts BYPRODUCTS ${_pdl_cpp})
        if (NOT EXISTS ${_pdl_cpp})
          file(WRITE ${_pdl_cpp} "// will be generated by gen-sets.py\n")
        endif()
        target_sources(${TARGETNAME} PRIVATE ${_pdl_cpp})
      endif()
    endif()

    # add rule on how to generate ${BN}_pdl.timestamp, if needed
    add_custom_command( OUTPUT ${BN}_pdl.timestamp
                        ${_pdl_cpp_byproducts}
                        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/include/insightcae
                        COMMAND "${GENSETSPY}" ${_pdl_cpp_args} "${_hdr}" "${PDL}" "${CMAKE_BINARY_DIR}/include/insightcae/"
                        COMMAND touch ${BN}_pdl.timestamp
                        DEPENDS ${DEPS}
                        COMMENT "Generating source code from PDL in header ${_hdr}" )
    install(
      CODE "file( GLOB _GeneratedHeaders \"${CMAKE_CURRENT_BINARY_DIR}/${BN}__*.h\" )"
      CODE "file( INSTALL \${_GeneratedHeaders} DESTINATION ${CMAKE_INSTALL_PREFIX}/include/insightcae )"
      COMPONENT ${INSIGHT_INSTALL_COMPONENT}
     )
  endforeach()

  # Write current header basenames so the cleanup script can detect removed/renamed headers
  set(_pdl_basenames "")
  foreach(_hdr ${HEADERS})
      get_filename_component(_bn ${_hdr} NAME_WE)
      list(APPEND _pdl_basenames ${_bn})
  endforeach()
  string(REPLACE ";" "\n" _pdl_basenames_str "${_pdl_basenames}")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${TARGETNAME}_pdl_headers.txt" "${_pdl_basenames_str}\n")

  add_custom_target( ${TARGETNAME}_PDLGenerator
                    COMMAND ${CMAKE_COMMAND}
                        -DTARGET_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}
                        -DTARGET_NAME=${TARGETNAME}
                        -DINCLUDE_MIRROR_DIR=${CMAKE_BINARY_DIR}/include/insightcae
                        -P ${_INSIGHT_CMAKE_DIR}/pdl_stale_cleanup.cmake
                    DEPENDS ${${TARGETNAME}_TIMESTAMPS}
                    COMMENT "Checking if PDL re-generation is required" )
  add_dependencies( ${TARGETNAME} ${TARGETNAME}_PDLGenerator )

  target_include_directories(${TARGETNAME}
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}> $<INSTALL_INTERFACE:include/insightcae>
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    )
endmacro(target_add_PDL)
