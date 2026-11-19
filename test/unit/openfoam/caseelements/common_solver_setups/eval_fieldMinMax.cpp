#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new fieldMinMax(tc, fieldMinMax::Parameters()
                         .set_fields({"U", "p"})
                         .set_outputControl("timeStep")
                         .set_name("minmax") ));

    tc.runTest();

    auto r = fieldMinMax::readOutput(tc, tc.dir(), "minmax");
    insight::assertion(r.size()>0, "no output from fieldMinMax");
    for (const auto& f: r)
        insight::assertion(f.second.n_rows>0, "no output for field %s from fieldMinMax", f.first.c_str());
  });
}
