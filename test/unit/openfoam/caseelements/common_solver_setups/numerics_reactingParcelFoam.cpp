#include "reactingcase.h"

using namespace insight;

int main(int argc, char*argv[])
{
  return executeTest([=](){

    insight::assertion(argc==2, "expected exactly one command line argument");

    // without any parcel injection
    ReactingFoamCylinderCase<reactingParcelFoamNumerics> tc(argv[1]);

    tc.runTest();
  });
}
