/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2026  Hannes Kroeger <hannes@kroegeronline.net>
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
 */

#include "pointtable.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <locale>
#include <sstream>
#include <iomanip>

namespace insight {
namespace cad {


std::size_t NumericTable::minColumns() const
{
  if (rows.empty()) return 0;
  std::size_t n=std::numeric_limits<std::size_t>::max();
  for (const auto& r: rows) n=std::min(n, r.size());
  return n;
}


std::size_t NumericTable::maxColumns() const
{
  std::size_t n=0;
  for (const auto& r: rows) n=std::max(n, r.size());
  return n;
}


namespace {


std::string trim(const std::string& s)
{
  auto b=s.find_first_not_of(" \t\r\n\f\v");
  if (b==std::string::npos) return std::string();
  auto e=s.find_last_not_of(" \t\r\n\f\v");
  return s.substr(b, e-b+1);
}


bool parseNumber(std::string f, bool allowDecimalComma, double& value)
{
  f=trim(f);
  if (f.size()>=2 && f.front()=='"' && f.back()=='"')
    f=trim(f.substr(1, f.size()-2));
  if (f.empty()) return false;

  if (allowDecimalComma
      && f.find('.')==std::string::npos
      && std::count(f.begin(), f.end(), ',')==1)
  {
    std::replace(f.begin(), f.end(), ',', '.');
  }

  std::istringstream is(f);
  is.imbue(std::locale::classic());
  double v;
  is >> v;
  if (is.fail()) return false;
  is >> std::ws;
  if (!is.eof()) return false;
  value=v;
  return true;
}


std::vector<std::string> split(const std::string& line, char delim)
{
  std::vector<std::string> fields;
  std::string cur;
  bool quoted=false;
  for (char c: line)
  {
    if (c=='"') quoted=!quoted;
    if (c==delim && !quoted)
    {
      fields.push_back(cur);
      cur.clear();
    }
    else
      cur+=c;
  }
  fields.push_back(cur);

  // trailing empty fields (e.g. from a spreadsheet selection)
  while (!fields.empty() && trim(fields.back()).empty())
    fields.pop_back();

  return fields;
}


std::vector<std::string> splitWhitespace(const std::string& line)
{
  std::vector<std::string> fields;
  std::istringstream is(line);
  std::string f;
  while (is >> f) fields.push_back(f);
  return fields;
}


bool parseFields(
    const std::vector<std::string>& fields,
    bool allowDecimalComma,
    std::vector<double>& row )
{
  if (fields.empty()) return false;
  row.clear();
  for (const auto& f: fields)
  {
    double v;
    if (!parseNumber(f, allowDecimalComma, v))
      return false;
    row.push_back(v);
  }
  return true;
}


}


NumericTable parseNumericTable(const std::string& text, bool preferDecimalComma)
{
  NumericTable result;

  std::istringstream is(text);
  std::string rawline;
  while (std::getline(is, rawline))
  {
    std::string line=trim(rawline);
    if (line.empty()) continue;
    if (line[0]=='#' || line[0]=='%' || line.compare(0, 2, "//")==0)
      continue;

    std::vector<double> row;
    bool ok=false;

    if (rawline.find('\t')!=std::string::npos)
    {
      ok=parseFields(split(line, '\t'), true, row);
    }
    else if (line.find(';')!=std::string::npos)
    {
      ok=parseFields(split(line, ';'), true, row);
    }
    else if (line.find(',')!=std::string::npos)
    {
      // comma separated, or whitespace separated with decimal commas
      if (preferDecimalComma)
        ok=parseFields(splitWhitespace(line), true, row)
           || parseFields(split(line, ','), false, row);
      else
        ok=parseFields(split(line, ','), false, row)
           || parseFields(splitWhitespace(line), true, row);
    }
    else
    {
      ok=parseFields(splitWhitespace(line), false, row);
    }

    if (ok)
      result.rows.push_back(row);
    else
      result.skippedLines++;
  }

  return result;
}


std::string formatPointTable(
    const std::vector<std::pair<double,double> >& points,
    char sep,
    const std::string& header )
{
  std::ostringstream os;
  os.imbue(std::locale::classic());
  os << std::setprecision(std::numeric_limits<double>::max_digits10);
  if (!header.empty()) os << header << "\n";
  for (const auto& p: points)
  {
    os << p.first << sep << p.second << "\n";
  }
  return os.str();
}


}
}
