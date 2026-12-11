#ifndef INSIGHT_OFES_H
#define INSIGHT_OFES_H

#include "openfoam/ofenvironment.h"

#include <vector>
#include <string>

#include "boost/ptr_container/ptr_map.hpp"

namespace insight {


class OFEs
    : public std::map<std::string, std::unique_ptr<OFEnvironment> >
{
    OFEs();
    ~OFEs();

public:
    static OFEs& list();

    static std::vector<std::string> all();

    /**
     * returns the label of the environment to use: the given name or,
     * if it is empty, the default environment (preferredOFE())
     */
    static std::string resolve ( const std::string& name );

    /**
     * returns the environment of the given name.
     * An empty name denotes the default environment (preferredOFE()).
     */
    static const OFEnvironment& get ( const std::string& name );

    /**
     * inspects WM_PROJECT_DIR env variable and returns name of currently loaded OFE. Empty string, if none is set
     */
    static std::string detectCurrentOFE(bool *currentOFEDefined=nullptr);
    static std::string currentOrPreferredOFE();
    /**
     * the default environment: newest OpenFOAM version detected at build time
     * (or a fallback defined in CMake, if none was detected)
     */
    static std::string preferredOFE();
    static const OFEnvironment& getCurrent ( );
    static const OFEnvironment& getPreferred();
    static const OFEnvironment& getCurrentOrPreferred();

};


} // namespace insight

#endif // INSIGHT_OFES_H
