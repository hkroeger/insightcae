set(PRJ finiteAreaExtendedFixedValueBC)

set(SRC 
 extendedFixedValueFaPatchFields.C
)

set(OF_INCLUDE_DIRS
  finiteArea/lnInclude
)

set(OF_LIBS 
)

set(INCLUDE_DIRS 
  ${ARMADILLO_INCLUDE_DIRS}
  ${GSL_INCLUDE_DIR}
  ${CMAKE_CURRENT_LIST_DIR}
)

set(LIBS
)

set(IS_OF_LIBS 
 fieldDataProvider
)
set(OF_VERSIONS OFesi2112 OFesi2506 OFesi2606)
setup_lib_target_OF(${PRJ} "${SRC}" "${OF_INCLUDE_DIRS}" "${OF_LIBS}" "${INCLUDE_DIRS}" "${LIBS}" "${IS_OF_LIBS}")
