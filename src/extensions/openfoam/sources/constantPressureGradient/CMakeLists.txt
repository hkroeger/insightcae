set(PRJ constantPressureGradient)

set(SRC 
 constantPressureGradientExplicitSource.C
 constantPressureGradientExplicitSourceIO.C
)

set(OF_INCLUDE_DIRS
#  OpenFOAM finiteVolume OSspecific/POSIX lduSolvers 
#  sampling fileFormats lagrangian/basic
#  meshTools triSurface sampling surfMesh
)

set(OF_LIBS 
#finiteVolume 
#triSurface lagrangian 
#meshTools forces surfMesh sampling
)

set(INCLUDE_DIRS
)

set(LIBS 
# toolkit
)

# set(PROJECT_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}") #hack
# add_subdirectory(faceQualityMarker)
set(OF_VERSIONS OF22x OF23x OFplus OFesi1806 OFesi1906 OFesi2112 OFesi2506 OFesi2606)
setup_lib_target_OF(${PRJ} "${SRC}" "${OF_INCLUDE_DIRS}" "${OF_LIBS}" "${INCLUDE_DIRS}" "${LIBS}" "")
 
