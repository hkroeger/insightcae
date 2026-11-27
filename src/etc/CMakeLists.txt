project(InsightConfiguration)

# insight_setenv.sh sources insight_setthirdpartyenv.sh, if it is located next to it.
# Otherwise (build directory, archive unpacked somewhere else) the following one is used.
set(_default_thirdparty_configscript "")
if (EXISTS "/opt/insightcae/bin/insight_setthirdpartyenv.sh")
  set(_default_thirdparty_configscript "/opt/insightcae/bin/insight_setthirdpartyenv.sh")
endif()
set(INSIGHT_THIRDPARTY_CONFIGSCRIPT "${_default_thirdparty_configscript}" CACHE FILEPATH
    "configuration script of the dependency tree, sourced by insight_setenv.sh if none is next to it")

configure_file(insight_setenv.sh.in ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/insight_setenv.sh @ONLY)
install(PROGRAMS ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/insight_setenv.sh
        DESTINATION bin COMPONENT ${INSIGHT_INSTALL_COMPONENT})

install_script(insight_aliases insight_aliases.sh)
