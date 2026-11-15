#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/basic/setfieldsconfiguration.h"
#include "openfoam/caseelements/basic/passivescalar.h"

using namespace insight;


bool isNonuniform(const boost::filesystem::path& file)
{
    return boost::regex_search(
        readCaseFile(file),
        boost::regex("internalField\\s+nonuniform") );
}


int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    class Case : public SimpleFoamCylinderOpenFOAMCase
    {
    public:
        using SimpleFoamCylinderOpenFOAMCase::SimpleFoamCylinderOpenFOAMCase;

        void executeSolver() override
        {
            executeCommand(dir_, "setFields");
            insight::assertion(isNonuniform(dir_/"0"/"T"), "setFields did not modify scalar field T");
            insight::assertion(isNonuniform(dir_/"0"/"U"), "setFields did not modify vector field U");
            SimpleFoamCylinderOpenFOAMCase::executeSolver();
        }
    } tc(argv[1]);

    tc.insert(new PassiveScalar(tc, PassiveScalar::Parameters()
                                .set_fieldname("T") ));

    typedef setFieldsConfiguration::Parameters P;
    P p;
    p.defaultValues = {
        P::defaultValues_default_scalar_type{"T", 0.0},
        P::defaultValues_default_vector_type{"U", vec3(0,0,0)}
    };
    P::regionSelectors_default_box_type box;
    box.p0=vec3(-1, -1, -1);
    box.p1=vec3( 1,  1, 0.5);
    box.regionValues = {
        P::regionSelectors_default_box_type::regionValues_default_scalar_type{"T", 1.0},
        P::regionSelectors_default_box_type::regionValues_default_vector_type{"U", vec3(0,0,1)}
    };
    p.regionSelectors = { box };
    tc.insert(new setFieldsConfiguration(tc, p));

    tc.runTest();
  });
}
