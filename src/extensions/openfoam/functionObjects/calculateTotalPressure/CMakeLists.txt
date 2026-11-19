set(PRJ calculateTotalPressure)

set(SRC 
 calculatetotalpressure.cpp
)

set(OF_INCLUDE_DIRS
#  OpenFOAM finiteVolume OSspecific/POSIX lduSolvers
)

set(OF_LIBS 
#finiteVolume 
)

set(INCLUDE_DIRS 
)

set(LIBS 
    uniof
)

setup_lib_target_OF(${PRJ} "${SRC}" "${OF_INCLUDE_DIRS}" "${OF_LIBS}" "${INCLUDE_DIRS}" "${LIBS}" "uniof_tools")
