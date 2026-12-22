#ifndef INSIGHT_FEATUREMANIFESTGUI_H
#define INSIGHT_FEATUREMANIFESTGUI_H

#include "featuremanifest.h"

namespace insight {
namespace featuremanifest {


struct GuiOptions
{
    std::vector<Registration> registrations;
    std::vector<boost::filesystem::path> manifests; // opened at start
    bool verbose = false;
    /**
     * edits a copy of the first manifest through the GUI functions, writes
     * its configurations and runs the setup configurations (offscreen test)
     */
    bool selftest = false;
    /**
     * save an image of the window and quit (hidden option, for checking the layout)
     */
    boost::filesystem::path screenshot;
    std::string screenshotSetup; // comma separated: check, configs
};


int runFeatureManifestGui(int argc, char* argv[], const GuiOptions& opts);


} // namespace featuremanifest
} // namespace insight

#endif // INSIGHT_FEATUREMANIFESTGUI_H
