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

#ifndef INSIGHT_LATEXTOOLS_H
#define INSIGHT_LATEXTOOLS_H

#include <string>
#include <vector>
#include <boost/filesystem.hpp>

#include "base/exception.h"

namespace insight 
{

std::string cleanSymbols(const std::string& s);
boost::filesystem::path cleanLatexImageFileName(const boost::filesystem::path& s);

/**
 * Class for handling simplified LaTeX code. 
 * Intended for unified treatment in Qt help and result reports with formulas.
 * Difference to real LaTeX: 
 * - no comments
 * - Special chars "% # _ [ ]" allowed in text (shall be compatible with paths, common filenames, variable names etc)
 * - \\n means line break (equal to double backslash)
 * Only simple subset of latex supported:
 * - inline formula $..$ and unnumbered display formula $$ .. $$
 * - \\includegraphics
 * - \\url
 * Handling includes:
 * - storing
 * - correcting external file references (to files in insight shared directory)
 * - compiling into PDF
 * - converting into HTML
 * - converting into plain text
 */
class SimpleLatex
{
  std::string simpleLatex_code_;
  
public:
  SimpleLatex();
  SimpleLatex(const SimpleLatex& slt);
  SimpleLatex(const std::string& simpleLatex);
  SimpleLatex(const char * simpleLatex);

  const std::string& simpleLatex() const;
  std::string& simpleLatex();
  
  std::string toLaTeX() const;
  std::string toHTML(int imageWidth) const;
  std::string toPlainText() const;

  bool empty() const;
  
  static std::string LaTeXFromPlainText(const std::string& plainText);

  bool operator!=(const SimpleLatex& o) const;
};




/**
 * One error message extracted from a (pdf)LaTeX log file
 */
struct LatexLogMessage
{
    std::string file;     // source file name, if known (from -file-line-error format)
    int texLine = -1;     // line number in source file, -1 if unknown
    std::string message;  // the error message itself (without leading "! ")
    std::string context;  // following log lines (help text, "l.<N> ..." source excerpt)
};

/**
 * Extracts the error messages from a pdflatex log file.
 * Recognizes both the classic "! msg" and the "file:line: msg" (-file-line-error) formats.
 * If no error message is found, the tail of the log is returned as a single
 * entry with empty message. If the log does not exist, an entry stating that is returned.
 */
std::vector<LatexLogMessage> parseLatexLogErrors(
    const boost::filesystem::path& logFile,
    size_t maxErrors = 5 );

std::vector<LatexLogMessage> parseLatexLogErrors(
    std::istream& log,
    size_t maxErrors = 5 );

/**
 * Format extracted messages into human readable text
 */
std::string formatLatexLogErrors(const std::vector<LatexLogMessage>& errors);



class LatexCompilationFailed
    : public Exception
{
    std::vector<LatexLogMessage> errors_;

public:
    LatexCompilationFailed(
        const boost::filesystem::path& texFile,
        const boost::filesystem::path& logFile,
        const std::vector<LatexLogMessage>& errors );

    const std::vector<LatexLogMessage>& errors() const;
};




struct LatexRunner
{
    boost::filesystem::path tex_file;
    boost::filesystem::path workdir;
    std::string base_name;   // without extension
    int max_runs = 5;

    // errors extracted from the log, filled by build() if a run failed
    std::vector<LatexLogMessage> errors;

    LatexRunner(const boost::filesystem::path& tex);

    boost::filesystem::path logFile() const;

    // Run pdflatex once, return exit code
    int run_pdflatex();

    // // Run bibtex once if .aux references a bibliography
    bool run_bibtex();

    // Check .log for "Rerun" warnings
    bool needs_rerun();

    // Check .aux for \bibdata (means bibtex is needed)
    bool needs_bibtex(const std::string& aux_file);

    // Full build loop
    bool build();
};


}

#endif // INSIGHT_LATEXTOOLS_H
