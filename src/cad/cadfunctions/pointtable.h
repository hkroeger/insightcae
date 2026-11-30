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

#ifndef INSIGHT_CAD_POINTTABLE_H
#define INSIGHT_CAD_POINTTABLE_H

#include <string>
#include <utility>
#include <vector>

namespace insight {
namespace cad {


/**
 * @brief The NumericTable struct
 * holds the numeric rows read from a text table.
 * Rows may have different numbers of columns.
 */
struct NumericTable
{
  std::vector<std::vector<double> > rows;

  /**
   * @brief skippedLines
   * number of non-empty, non-comment lines, which could not be read
   * as numbers (e.g. headers)
   */
  int skippedLines = 0;

  std::size_t minColumns() const;
  std::size_t maxColumns() const;
};


/**
 * @brief parseNumericTable
 * reads tabular numeric data, as it is copied from a spreadsheet program
 * or found in CSV and other ASCII data files.
 *
 * - empty lines and comment lines (starting with #, % or //) are ignored
 * - lines with non-numeric fields (headers) are skipped and counted
 * - the field delimiter is detected per line: tab, semicolon, comma or whitespace
 * - with tab, semicolon or whitespace delimiters, a decimal comma is accepted (1,5 = 1.5)
 * - fields may be quoted ("1.5")
 *
 * @param preferDecimalComma
 * resolves the ambiguity of lines without tab or semicolon, which contain commas:
 * if true, "1,5" is read as 1.5 (e.g. a single column copied from a spreadsheet
 * in a locale with decimal comma), otherwise as the two values 1 and 5.
 */
NumericTable parseNumericTable(const std::string& text, bool preferDecimalComma=false);


/**
 * @brief formatPointTable
 * writes x/y points as text table with full precision
 * @param sep
 * field separator
 * @param header
 * first line (without newline), omitted if empty
 */
std::string formatPointTable(
    const std::vector<std::pair<double,double> >& points,
    char sep,
    const std::string& header = std::string() );


}
}

#endif // INSIGHT_CAD_POINTTABLE_H
