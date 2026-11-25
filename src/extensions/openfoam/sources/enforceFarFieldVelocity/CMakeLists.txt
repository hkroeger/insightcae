set(SRC enforcefarfieldvelocity.cpp)

set(OF_INCLUDE_DIRS
)

set(OF_LIBS
)

set(INCLUDE_DIRS
  ${insight_INCLUDE_DIR}
)

set(OF_VERSIONS OF23x OFesi1806 OFesi1906 OFesi2112 OFesi2506 OFesi2606)
setup_lib_target_OF(enforceFarFieldVelocity "${SRC}" "${OF_INCLUDE_DIRS}" "${OF_LIBS}" "${INCLUDE_DIRS}" "uniof" "")

