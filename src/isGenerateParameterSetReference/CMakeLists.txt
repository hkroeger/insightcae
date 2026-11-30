project(psdoc)

set(psdoc_SOURCES
    isgenerateparametersetreference.cpp
    latextable.h latextable.cpp
    latexdocumentation.h latexdocumentation.cpp
)

add_executable(isGenerateParameterSetReference ${psdoc_SOURCES})
target_link_libraries(isGenerateParameterSetReference Boost::headers Boost::filesystem Boost::program_options)
target_link_libraries(isGenerateParameterSetReference toolkit)

install(TARGETS isGenerateParameterSetReference RUNTIME DESTINATION bin)
