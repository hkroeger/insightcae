
set(PRJ extendedRigidBodyMotion)

set(SRC 
    movingmeshpart.cpp movingmeshpart.h
    relativemovingbody.cpp relativemovingbody.h
    followingmrfzone.cpp followingmrfzone.h
    movingrotatingwallvelocity.cpp movingrotatingwallvelocity.h

 extendedRigidBodyMotion.C
 additionalforceandmoment.cpp
 directforce.cpp
 patchmomentumforce.cpp
)

set(OF_INCLUDE_DIRS
)

set(OF_LIBS 
)

set(INCLUDE_DIRS
)

set(LIBS
    Boost::headers
)

set(OF_VERSIONS OFplus OFesi1806 OFesi1906 OFesi2112 OFesi2506 OFesi2606)
setup_lib_target_OF(${PRJ}
    "${SRC}"
    "${OF_INCLUDE_DIRS}" "${OF_LIBS}"
    "${INCLUDE_DIRS}" "${LIBS}"
    "extendedForcesFunctionObject;forceSources;globalCoordinateSystems")

