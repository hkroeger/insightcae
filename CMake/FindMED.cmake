# Copyright (C) 2010-2012  CEA/DEN, EDF R&D
#
# This library is free software; you can redistribute it and/or
# modify it under the terms of the GNU Lesser General Public
# License as published by the Free Software Foundation; either
# version 2.1 of the License.
#
# This library is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
# You should have received a copy of the GNU Lesser General Public
# License along with this library; if not, write to the Free Software
# Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307 USA
#
# See http://www.salome-platform.org/ or email : webmaster.salome@opencascade.com
#

# - Find MED library
# Find the MED includes and library
# This module defines
#  MED3HOME, a directory where MED was installed. This directory is used to help find trhe other values.
#  MED_INCLUDE_DIR, where to find med.h
#  MED_INCLUDE_DIRS, where to find med.h file, concatenated with other include dirs from HDF5 and MPI (if parallel)
#  MED_LIBRARIES, libraries to link against to use MED. (including HDF5 and MPI if parallel)
#  MED_FOUND, If false, do not try to use MED.
# also defined, but not for general use are
#  MED_LIBRARY, the med library.
#  MEDC_LIBRARY, the medC library

SET(MED3HOME $ENV{MED3HOME} CACHE PATH "Path to the med install dir")

if (NOT MED3HOME AND MED_DIR)
    set(MED3HOME ${MED_DIR})
endif()

IF(NOT MED3HOME)
  FIND_PROGRAM(MDUMP mdump)
  IF(MDUMP)
    SET(MED3HOME ${MDUMP})
    GET_FILENAME_COMPONENT(MED3HOME ${MED3HOME} PATH)
    GET_FILENAME_COMPONENT(MED3HOME ${MED3HOME} PATH)
  ENDIF(MDUMP)
ENDIF(NOT MED3HOME)

# MED_DIR (set by the superbuild dependency file) takes precedence
# over MED3HOME (which may come from a stale environment variable)
FIND_PATH(MED_INCLUDE_DIR med.h
  HINTS
  ${MED_DIR}/include
  ${MED3HOME}/include
  PATHS
  /usr/local/include
  /usr/include
  /opt/insightcae/public/med-4.0.0/include
)

FIND_LIBRARY(MED_LIBRARY med
  HINTS
  ${MED_INCLUDE_DIR}/../lib
  ${MED_DIR}/lib
  ${MED3HOME}/lib
  PATHS
  /usr/local/lib
  /usr/lib
  /opt/insightcae/public/med-4.0.0/lib
)

FIND_LIBRARY(MEDC_LIBRARY medC
  HINTS
  ${MED_INCLUDE_DIR}/../lib
  ${MED_DIR}/lib
  ${MED_LIBRARY_DIR}
  ${MED3HOME}/lib
  PATHS
  /usr/local/lib
  /usr/lib
  /opt/insightcae/public/med-4.0.0/lib
)

get_filename_component(MED_LIBRARY_DIR ${MEDC_LIBRARY} PATH)

IF(MED_INCLUDE_DIR)
  IF(MEDC_LIBRARY)
    SET(MED_LIBRARIES ${MEDC_LIBRARY} )
    IF(MED_LIBRARY)
      SET(MED_LIBRARIES ${MED_LIBRARIES} ${MED_LIBRARY} )
    ENDIF(MED_LIBRARY)
    SET( MED_FOUND "YES" )
  ENDIF(MEDC_LIBRARY)
ENDIF(MED_INCLUDE_DIR)

IF(${MED_FOUND})
  IF(WINDOWS)
    SET(MED_LIBRARIES ${MED_LIBRARIES} ${HDF5_LIBS})
    SET(MED_INCLUDE_DIRS ${MED_INCLUDE_DIR} ${HDF5_INCLUDE_DIR})
  ELSE(WINDOWS)
    # a MED library built with MPI support (MED_HAVE_MPI in med.h) needs
    # the matching parallel HDF5: medfile.h relies on hdf5.h including mpi.h
    SET(MED_IS_PARALLEL FALSE)
    IF(EXISTS ${MED_INCLUDE_DIR}/med.h)
      FILE(STRINGS ${MED_INCLUDE_DIR}/med.h _med_have_mpi REGEX "^#define MED_HAVE_MPI")
      IF(_med_have_mpi)
        SET(MED_IS_PARALLEL TRUE)
      ENDIF()
    ENDIF()

    # use the HDF5 that MED was built against (HDF_DIR from the superbuild),
    # unless the user explicitly specified HDF5_ROOT.
    # The environment variable is for FindHDF5 of CMake < 3.12 (no CMP0074).
    IF(HDF_DIR AND NOT DEFINED HDF5_ROOT)
      SET(HDF5_ROOT ${HDF_DIR})
      SET(ENV{HDF5_ROOT} ${HDF_DIR})
    ENDIF()
    IF(MED_IS_PARALLEL)
      SET(HDF5_PREFER_PARALLEL TRUE)
    ENDIF()

    # FindHDF5 keeps its cached results (e.g. the system h5cc and serial
    # libhdf5 from an earlier configure) even if HDF5_ROOT changes.
    # Drop them, if they do not point into the requested HDF5 installation.
    IF(DEFINED HDF5_ROOT AND HDF5_ROOT)
      GET_FILENAME_COMPONENT(_med_hdf5_root "${HDF5_ROOT}" REALPATH)
      SET(_med_hdf5_stale FALSE)
      FOREACH(_v HDF5_C_COMPILER_EXECUTABLE HDF5_C_LIBRARY_hdf5 HDF5_C_INCLUDE_DIR)
        IF(${_v})
          GET_FILENAME_COMPONENT(_p "${${_v}}" REALPATH)
          STRING(FIND "${_p}" "${_med_hdf5_root}/" _pos)
          IF(NOT _pos EQUAL 0)
            SET(_med_hdf5_stale TRUE)
          ENDIF()
        ENDIF()
      ENDFOREACH()
      IF(_med_hdf5_stale)
        MESSAGE(STATUS "FindMED: discarding cached HDF5 settings not located in ${HDF5_ROOT}")
        GET_CMAKE_PROPERTY(_cache_vars CACHE_VARIABLES)
        FOREACH(_v ${_cache_vars})
          IF(_v MATCHES "^HDF5_(C|CXX|Fortran|HL|C_HL|CXX_HL|Fortran_HL)_" OR _v STREQUAL "HDF5_DIR")
            UNSET(${_v} CACHE)
          ENDIF()
        ENDFOREACH()
        UNSET(HDF5_FOUND)
        UNSET(HDF5_FOUND CACHE)
      ENDIF()
    ENDIF()

    IF(POLICY CMP0074)
      CMAKE_POLICY(PUSH)
      CMAKE_POLICY(SET CMP0074 NEW) # honour HDF5_ROOT (CMake >= 3.12)
    ENDIF()
    FIND_PACKAGE(HDF5 REQUIRED)
    IF(POLICY CMP0074)
      CMAKE_POLICY(POP)
    ENDIF()
    SET(MED_LIBRARIES ${MED_LIBRARIES} ${HDF5_LIBRARIES})
    SET(MED_INCLUDE_DIRS ${MED_INCLUDE_DIR} ${HDF5_INCLUDE_DIRS})

    IF(MED_IS_PARALLEL AND NOT HDF5_IS_PARALLEL)
      MESSAGE(WARNING "MED in ${MED_INCLUDE_DIR} was built with MPI support, "
        "but the HDF5 found (${HDF5_INCLUDE_DIRS}) is serial. "
        "The MED headers will not compile. Set HDF_DIR or HDF5_ROOT "
        "to the parallel HDF5 that MED was built against.")
    ENDIF()

    IF(HDF5_IS_PARALLEL OR MED_IS_PARALLEL)
      FIND_PACKAGE(MPI REQUIRED)
      # FindMPI >= 2.8.5 provides the per-language variables
      # (MPI_C_INCLUDE_DIRS since CMake 3.10, MPI_C_INCLUDE_PATH before).
      # The legacy MPI_LIBRARY/MPI_EXTRA_LIBRARY are not set by CMake >= 3.10
      # (they would end up as *-NOTFOUND in the link line).
      IF(MPI_C_LIBRARIES)
        SET(MED_LIBRARIES ${MED_LIBRARIES} ${MPI_C_LIBRARIES})
      ELSE()
        IF(MPI_LIBRARY)
          SET(MED_LIBRARIES ${MED_LIBRARIES} ${MPI_LIBRARY})
        ENDIF()
        IF(MPI_EXTRA_LIBRARY)
          SET(MED_LIBRARIES ${MED_LIBRARIES} ${MPI_EXTRA_LIBRARY})
        ENDIF()
      ENDIF()
      IF(MPI_C_INCLUDE_DIRS)
        SET(MED_INCLUDE_DIRS ${MED_INCLUDE_DIRS} ${MPI_C_INCLUDE_DIRS})
      ELSEIF(MPI_C_INCLUDE_PATH)
        SET(MED_INCLUDE_DIRS ${MED_INCLUDE_DIRS} ${MPI_C_INCLUDE_PATH})
      ELSEIF(MPI_INCLUDE_PATH)
        SET(MED_INCLUDE_DIRS ${MED_INCLUDE_DIRS} ${MPI_INCLUDE_PATH})
      ENDIF()
    ENDIF()
  ENDIF(WINDOWS)
ENDIF(${MED_FOUND})

SET(MED_INCLUDE_DIR ${MED_INCLUDE_DIRS})
