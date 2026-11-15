#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    // catalyst requires the separately installed catalystFoam library
    {
        std::vector<std::string> found;
        tc.executeCommand(
            ".",
            "IFS=:; for d in $FOAM_USER_LIBBIN $FOAM_SITE_LIBBIN $FOAM_LIBBIN $LD_LIBRARY_PATH; do"
            " [ -e \"$d/libcatalystFoam.so\" ] && echo \"FOUND:$d\"; done; true",
            {}, &found );

        if (std::none_of(found.begin(), found.end(),
                         [](const std::string& l) { return l.find("FOUND:")==0; }))
            throw insight::UnsupportedFeature(
                "libcatalystFoam.so is not available in this OpenFOAM installation", false);
    }

    catalyst::Parameters p;
    p.fields={"U", "p"};
    catalyst::Parameters::scripts_default_generate_type s;
    s.name="catalyst_pipeline";
    s.extractBlock=true;
    s.slice=true;
    p.scripts={s};
    tc.insert(new catalyst(tc, p));

    // no paraview client will be listening, but the solver should run anyway
    tc.runTest();

  });
}
