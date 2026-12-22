/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2014  Hannes Kroeger <hannes@kroegeronline.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 */

#include "oftimedirectories.h"
#include "base/analysis.h"
#include "base/cppextensions.h"
#include "base/linearalgebra.h"
#include "base/boost_include.h"
#include "base/progressdisplayer/textprogressdisplayer.h"
#include "base/tools.h"
#include "base/translations.h"

#include "base/units.h"
#include "openfoam/openfoamcase.h"
#include "openfoam/ofes.h"
#include "openfoam/solveroutputanalyzer.h"
#include "openfoam/caseelements/numerics/meshingnumerics.h"
#include "openfoam/createpatch.h"
#include "openfoam/openfoamdict.h"
#include "base/fileio.h"

#include "boost/regex.hpp"
#include "boost/iostreams/filtering_stream.hpp"
#include "boost/iostreams/filter/gzip.hpp"

#include <algorithm>
#include <boost/filesystem/operations.hpp>
#include <map>
#include <cmath>
#include <limits>

#include "vtkSTLReader.h"
#include "vtkSmartPointer.h"
#include "vtkPolyData.h"
#include "vtkPolyDataReader.h"
#include "vtkCellData.h"
#include "base/warningdispatcher.h"

using namespace std;
using namespace arma;
using namespace boost;
using namespace boost::filesystem;

namespace insight
{


TimeDirectoryList listTimeDirectories(
    const boost::filesystem::path& dir,
    const boost::filesystem::path& fta )
{
    TimeDirectoryList list;
    if ( exists( dir ) )
    {
        directory_iterator end_itr; // default construction yields past-the-end
        for ( directory_iterator itr( dir );
                itr != end_itr;
                ++itr )
        {
            if ( is_directory(itr->status()) )
            {
              auto td = itr->path();
              std::string fn=td.filename().string();
              if (isNumber(fn))
              {
                  double time = toNumber<double>(fn);
                  if (!fta.empty())
                  {
                    if (exists(td/fta))
                      list[time]=td/fta;
                  }
                  else
                    list[time]=td;
              }
            }
        }
    }
    return list;
}

std::string getLatestTimeDirectory(
    const boost::filesystem::path& dir )
{
  auto tds = listTimeDirectories(dir);
  if (tds.size()<1)
  {
    throw insight::Exception(
          _("No time directories present in case %s"),
          dir.string().c_str() );
  }
  return tds.rbegin()->second.string();
}




std::string formatTimeName(double t, int precision)
{
  // same formatting as Foam::Time::timeName(t, precision) with timeFormat general
  std::ostringstream buf;
  buf.precision(precision);
  buf << t;
  return buf.str();
}




int timeNamePrecision(const std::string& timeName)
{
  if (!isNumber(timeName))
    return 0;

  double t = toNumber<double>(timeName);
  for (int p=1; p<=18; ++p) // 18 = OpenFOAM's Time::maxPrecision_
  {
    if (formatTimeName(t, p)==timeName)
      return p;
  }
  return 0;
}




int requiredTimePrecision(
    const boost::filesystem::path& caseDir,
    bool parallel,
    int currentPrecision )
{
  auto tds = listTimeDirectories(
      parallel ? caseDir/"processor0" : caseDir );
  if (tds.empty())
    return 0;

  auto latest = tds.rbegin()->second.filename().string();

  if (formatTimeName(tds.rbegin()->first, currentPrecision)==latest)
    return currentPrecision;

  return timeNamePrecision(latest);
}




bool ensureTimePrecisionCoversTimeDirectories(const boost::filesystem::path& caseDir, bool parallel)
{
  auto cdp = caseDir/"system"/"controlDict";
  if (!boost::filesystem::exists(cdp))
    return false;

  OFDictData::dict cd;
  readOpenFOAMDict(cdp, cd);

  if (cd.find("timeFormat")!=cd.end() && cd.getString("timeFormat")!="general")
    return false;

  int curPrec = 6; // OpenFOAM default
  if (cd.find("timePrecision")!=cd.end())
    curPrec = int(cd.getDoubleOrInt("timePrecision"));

  int reqPrec = requiredTimePrecision(caseDir, parallel, curPrec);
  if (reqPrec<=0 || reqPrec==curPrec)
    return false;

  std::string content;
  readFileIntoString(cdp, content);

  boost::regex re("^([ \\t]*timePrecision[ \\t]+)[0-9]+([ \\t]*;)");
  std::string newEntry = str(format("%d")%reqPrec);
  if (boost::regex_search(content, re))
  {
    content = boost::regex_replace(
        content, re, "${1}"+newEntry+"${2}" );
  }
  else
  {
    content += "\ntimePrecision "+newEntry+";\n";
  }

  {
    std::ofstream f(cdp.string());
    f << content;
  }

  insight::Warning(
      _("The latest time directory in case %s is named with a time precision of %d digits,"
        " but the controlDict has timePrecision %d. Changed timePrecision in the controlDict to %d"
        " (otherwise OpenFOAM would not find the time directory on restart)."),
      caseDir.string().c_str(), reqPrec, curPrec, reqPrec );

  return true;
}


}
