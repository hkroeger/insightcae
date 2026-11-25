
set(PRJ extendedRigidBodyDynamics)

set(SRC
 prescribedvelocity.cpp
)

set(OF_INCLUDE_DIRS
)

set(OF_LIBS
)

set(INCLUDE_DIRS
)

set(LIBS
    uniof Boost::headers
)

set(OF_VERSIONS OFesi2112 OFesi2506 OFesi2606)
setup_lib_target_OF(${PRJ}
    "${SRC}"
    "${OF_INCLUDE_DIRS}" "${OF_LIBS}"
    "${INCLUDE_DIRS}" "${LIBS}"
    "forceSources")
linkToolkit_OF_ShLib( ${PRJ} )
