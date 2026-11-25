set(PRJ pressureOutletUniformVelocity)

set(SRC
 pressureOutletUniformVelocityFvPatchVectorField.C
)

set(OF_INCLUDE_DIRS
#  OpenFOAM finiteVolume OSspecific/POSIX lduSolvers
#  turbulenceModels/incompressible/LES turbulenceModels/LES/LESfilters transportModels
#  meshTools triSurface sampling surfMesh
)

set(OF_LIBS
#finiteVolume incompressibleRASModels
#incompressibleTransportModels triSurface LESfilters
#surfMesh sampling
)

set(INCLUDE_DIRS
  ${CMAKE_CURRENT_LIST_DIR}
)

set(LIBS
# toolkit
)

set(IS_OF_LIBS
#  fieldDataProvider
)

set(OF_VERSIONS OFesi2112 OFesi2506 OFesi2606)
setup_lib_target_OF(${PRJ} "${SRC}" "${OF_INCLUDE_DIRS}" "${OF_LIBS}" "${INCLUDE_DIRS}" "${LIBS}" "${IS_OF_LIBS}")
