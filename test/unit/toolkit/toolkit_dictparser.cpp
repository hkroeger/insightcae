#include "openfoam/openfoamdict.h"

#include "boost/filesystem.hpp"

#include <iostream>
#include <set>

using namespace std;
using namespace insight;
namespace fs = boost::filesystem;


/**
 * Parses all OpenFOAM dictionaries in <source dir>/dictparser.
 * Compressed dictionaries (*.gz) are read as well.
 * Fails, if any of them can not be parsed or if there are none.
 *
 * Usage: testexe_toolkit_dictparser <source dir>
 */
int main(int argc, char* argv[])
{
  if (argc!=2)
  {
    cerr<<"Usage: "<<argv[0]<<" <source dir>"<<endl;
    return -1;
  }

  fs::path dictDir = fs::path(argv[1]) / "dictparser";

  try
  {
    if (!fs::is_directory(dictDir))
      throw std::runtime_error("directory "+dictDir.string()+" with test dictionaries does not exist");

    // sorted, for reproducible output
    std::set<fs::path> dictFiles;
    for (fs::directory_iterator i(dictDir); i!=fs::directory_iterator(); ++i)
    {
      if (fs::is_regular_file(i->status()))
      {
        auto fp = i->path();
        // readOpenFOAMDict expects the name without .gz
        if (fp.extension()==".gz") fp.replace_extension();
        dictFiles.insert(fp);
      }
    }

    if (dictFiles.empty())
      throw std::runtime_error("no test dictionaries found in "+dictDir.string());

    int nFailed=0;
    for (const auto& df: dictFiles)
    {
      cout<<"=== "<<df.filename().string()<<endl;
      try
      {
        OFDictData::dict dictdata;
        readOpenFOAMDict(df, dictdata);
        cout<<dictdata<<endl;
      }
      catch (const std::exception& e)
      {
        cerr<<"FAILED to parse "<<df.string()<<": "<<e.what()<<endl;
        ++nFailed;
      }
    }

    if (nFailed>0)
    {
      cerr<<nFailed<<" of "<<dictFiles.size()<<" dictionaries could not be parsed."<<endl;
      return -1;
    }

    return 0;
  }
  catch (const std::exception& e)
  {
    cerr<<e.what()<<endl;
    return -1;
  }
}
