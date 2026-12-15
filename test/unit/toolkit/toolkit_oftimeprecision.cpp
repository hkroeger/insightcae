
#include "base/exception.h"
#include "base/casedirectory.h"
#include "base/fileio.h"
#include "openfoam/oftimedirectories.h"

#include <fstream>
#include <iostream>

using namespace insight;
namespace fs = boost::filesystem;


#define CHECK(cond) \
  if (!(cond)) throw insight::Exception("check failed (line %d): %s", __LINE__, #cond)


void writeControlDict(const fs::path& cd, const std::string& entries)
{
  fs::create_directories(cd/"system");
  std::ofstream f((cd/"system"/"controlDict").string());
  f << "FoamFile\n{\n    version 2.0;\n    format ascii;\n    class dictionary;\n    object controlDict;\n}\n"
       "// a comment, which has to survive\n"
       "application pimpleFoam;\n"
    << entries;
}

std::string readControlDict(const fs::path& cd)
{
  std::string c;
  readFileIntoString(cd/"system"/"controlDict", c);
  return c;
}

void mkTimes(const fs::path& d, const std::vector<std::string>& names)
{
  for (const auto& n: names)
    fs::create_directories(d/n);
}


int main(int, char*[])
{
  try
  {
    CHECK(timeNamePrecision("0")==1);
    CHECK(timeNamePrecision("1.5")==2);
    CHECK(timeNamePrecision("5.2499")==5);
    CHECK(timeNamePrecision("5.249903858509169")==16);
    CHECK(timeNamePrecision("5.2499038585091693")==17);
    CHECK(timeNamePrecision("1e-05")==1);
    CHECK(timeNamePrecision("1.1922569999999999")==17);
    CHECK(timeNamePrecision("constant")==0);
    CHECK(timeNamePrecision("5.000")==0); // not producible in general format

    {
      // serial, existing entry is replaced
      CaseDirectory cd(false);
      writeControlDict(cd, "timeFormat general;\ntimePrecision  6;\nrunTimeModifiable true;\n");
      mkTimes(cd, {"0", "1.5", "5.249903858509169"});
      fs::create_directories(cd/"constant");

      CHECK(requiredTimePrecision(cd, false)==16);
      CHECK(requiredTimePrecision(cd, false, 17)==16); // 17 digits gives 5.2499038585091693
      CHECK(ensureTimePrecisionCoversTimeDirectories(cd, false));
      auto c=readControlDict(cd);
      std::cout<<c<<std::endl;
      CHECK(c.find("timePrecision  16;")!=std::string::npos);
      CHECK(c.find("a comment, which has to survive")!=std::string::npos);
      CHECK(c.find("runTimeModifiable true;")!=std::string::npos);

      // second call: nothing to do
      CHECK(!ensureTimePrecisionCoversTimeDirectories(cd, false));
      CHECK(readControlDict(cd)==c);
    }

    {
      // parallel, no entry => appended; serial dir contains only 0
      CaseDirectory cd(false);
      writeControlDict(cd, "endTime 10;\n");
      mkTimes(cd, {"0"});
      mkTimes(cd/"processor0", {"0", "2.00390625", "5.96128372"});
      CHECK(requiredTimePrecision(cd, false)==6); // "0" is reproduced at 6
      CHECK(requiredTimePrecision(cd, true)==9);
      CHECK(ensureTimePrecisionCoversTimeDirectories(cd, true));
      auto c=readControlDict(cd);
      std::cout<<c<<std::endl;
      CHECK(c.find("timePrecision 9;")!=std::string::npos);
    }

    {
      // too high precision: lowered (latest name only, earlier ones don't matter)
      CaseDirectory cd(false);
      writeControlDict(cd, "timePrecision 17;\n");
      mkTimes(cd, {"0", "1.5", "5.249903858509169", "6.1922569999999999", "7.192257"});
      CHECK(ensureTimePrecisionCoversTimeDirectories(cd, false));
      CHECK(readControlDict(cd).find("timePrecision 7;")!=std::string::npos);
    }

    {
      // sufficient precision: untouched
      CaseDirectory cd(false);
      writeControlDict(cd, "timePrecision 8;\n");
      mkTimes(cd, {"0", "1.2345"});
      auto c0=readControlDict(cd);
      CHECK(!ensureTimePrecisionCoversTimeDirectories(cd, false));
      CHECK(readControlDict(cd)==c0);
    }

    {
      // fixed format: untouched
      CaseDirectory cd(false);
      writeControlDict(cd, "timeFormat fixed;\ntimePrecision 6;\n");
      mkTimes(cd, {"5.249903858509169"});
      auto c0=readControlDict(cd);
      CHECK(!ensureTimePrecisionCoversTimeDirectories(cd, false));
      CHECK(readControlDict(cd)==c0);
    }

    {
      // no controlDict
      CaseDirectory cd(false);
      mkTimes(cd, {"5.249903858509169"});
      CHECK(!ensureTimePrecisionCoversTimeDirectories(cd, false));
    }
  }
  catch (const std::exception& e)
  {
    std::cerr<<e.what()<<std::endl;
    return -1;
  }
  return 0;
}
