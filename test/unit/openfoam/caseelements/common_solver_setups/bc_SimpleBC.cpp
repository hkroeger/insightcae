#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/boundaryconditions/simplebc.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    // like bc_EmptyBC, but using SimpleBC with class name "empty"
    class Case : public SimpleFoamBoxOpenFOAMCase
    {
    public:
        using SimpleFoamBoxOpenFOAMCase::SimpleFoamBoxOpenFOAMCase;

        void createWallBC(OFDictData::dict& bd) override
        {
            insert(new SimpleBC(*this, "front", bd, "empty"));
            insert(new SimpleBC(*this, "back", bd, SimpleBC::Parameters().set_className("empty")));
            SimpleFoamBoxOpenFOAMCase::createWallBC(bd);
        }
    } tc(argv[1]);

    tc.runTest();
  });
}
