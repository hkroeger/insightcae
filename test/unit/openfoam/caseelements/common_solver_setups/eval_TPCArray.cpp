#include "openfoamcasewithcylindermesh.h"
#include "openfoam/caseelements/analysiscaseelements.h"

using namespace insight;


void assertOutputWithPrefix(const boost::filesystem::path& dir, const std::string& prefix)
{
    std::vector<boost::filesystem::path> found;
    for (const auto& d: { dir/"postProcessing", dir })
    {
        if (!boost::filesystem::is_directory(d)) continue;
        for (const auto& e: boost::filesystem::directory_iterator(d))
        {
            auto fn=e.path().filename().string();
            if (boost::filesystem::is_directory(e) && fn.compare(0, prefix.size(), prefix)==0)
                found.push_back(e.path());
        }
    }
    insight::assertion(found.size()>0, "no output from TPC array \"%s\"", prefix.c_str());
    for (const auto& f: found)
        assertFunctionObjectOutput(dir, f.filename().string());
}


int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    SimpleFoamCylinderOpenFOAMCase tc(argv[1]);

    tc.insert(new LinearTPCArray(tc, LinearTPCArray::Parameters()
                                 .set_p0(vec3(0,-0.15,0.2))
                                 .set_e_ax(vec3(0,0,1))
                                 .set_e_rad(vec3(1,0,0))
                                 .set_e_tan(vec3(0,1,0))
                                 .set_axSpan(0.5)
                                 .set_tanSpan(0.3)
                                 .set_R(0.4)
                                 .set_np(5)
                                 .set_nph(2)
                                 .set_outputControl("timeStep")
                                 .set_name("lintpc") ));

    tc.insert(new RadialTPCArray(tc, RadialTPCArray::Parameters()
                                 .set_p0(vec3(0,0,0.2))
                                 .set_e_ax(vec3(0,0,1))
                                 .set_e_rad(vec3(1,0,0))
                                 .set_e_tan(vec3(0,1,0))
                                 .set_axSpan(0.5)
                                 .set_tanSpan(M_PI)
                                 .set_R(0.4)
                                 .set_np(5)
                                 .set_nph(2)
                                 .set_outputControl("timeStep")
                                 .set_name("radtpc") ));

    tc.runTest();

    assertOutputWithPrefix(tc.dir(), "lintpc");
    assertOutputWithPrefix(tc.dir(), "radtpc");
  });
}
