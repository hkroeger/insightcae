
#include "base/latextools.h"
#include "base/casedirectory.h"
#include "base/exception.h"

#include <iostream>
#include <fstream>
#include <sstream>

#include "boost/process/v1.hpp"

using namespace insight;


#define CHECK(cond) \
  if (!(cond)) throw insight::Exception("check failed (line %d): %s", __LINE__, #cond)


std::vector<LatexLogMessage> parse(const std::string& log)
{
    std::istringstream is(log);
    auto e = parseLatexLogErrors(is);
    std::cout << "----\n" << formatLatexLogErrors(e) << std::endl;
    return e;
}


int main(int, char*[])
{
  try
  {
    {
      // classic format, nonstopmode, help text follows
      auto e = parse(
          "This is pdfTeX, Version 3.141592653-2.6-1.40.25 (TeX Live 2023) (preloaded format=pdflatex)\n"
          "(./report.tex\n"
          "LaTeX2e <2023-11-01>\n"
          "! Undefined control sequence.\n"
          "l.12 Some text \\badmacro\n"
          "                         {with argument}\n"
          "The control sequence at the end of the top line\n"
          "of your error message was never \\def'ed.\n"
          "\n"
          "! Emergency stop.\n"
          "l.12\n"
          "\n"
          "No pages of output.\n"
          );
      CHECK(e.size()==1);
      CHECK(e[0].message=="Undefined control sequence.");
      CHECK(e[0].texLine==12);
      CHECK(e[0].context.find("\\badmacro")!=std::string::npos);
      CHECK(e[0].context.find("{with argument}")!=std::string::npos);
      CHECK(e[0].context.find("never")==std::string::npos);
    }

    {
      // -file-line-error format with -halt-on-error
      auto e = parse(
          "(./report.tex\n"
          "./report.tex:27: LaTeX Error: File `chart_1.pdf' not found.\n"
          "\n"
          "See the LaTeX manual or LaTeX Companion for explanation.\n"
          "Type  H <return>  for immediate help.\n"
          " ...                                              \n"
          "                                                  \n"
          "l.27 \\includegraphics{chart_1.pdf}\n"
          "                                  \n"
          "!  ==> Fatal error occurred, no output PDF file produced!\n"
          );
      CHECK(e.size()==1);
      CHECK(e[0].file=="./report.tex");
      CHECK(e[0].texLine==27);
      CHECK(e[0].message=="LaTeX Error: File `chart_1.pdf' not found.");
      CHECK(e[0].context.find("\\includegraphics{chart_1.pdf}")!=std::string::npos);
    }

    {
      // several errors, nonstopmode without halt
      auto e = parse(
          "./report.tex:5: Missing $ inserted.\n"
          "<inserted text> \n"
          "                $\n"
          "l.5 a_b\n"
          "\n"
          "./report.tex:9: Undefined control sequence.\n"
          "l.9 \\foo\n"
          "\n"
          );
      CHECK(e.size()==2);
      CHECK(e[0].texLine==5);
      CHECK(e[1].texLine==9);
      CHECK(e[1].message=="Undefined control sequence.");
    }

    {
      // only the fatal message
      auto e = parse(
          "(./report.tex\n"
          "! Emergency stop.\n"
          "<*> report.tex\n"
          "               \n"
          "*** (job aborted, no legal \\end found)\n"
          );
      CHECK(e.size()==1);
      CHECK(e[0].message=="Emergency stop.");
    }

    {
      // no error message: tail of log
      std::ostringstream log;
      for (int i=0; i<50; ++i) log << "line " << i << "\n";
      auto e = parse(log.str());
      CHECK(e.size()==1);
      CHECK(e[0].message.empty());
      CHECK(e[0].context.find("line 49")!=std::string::npos);
      CHECK(e[0].context.find("line 29")==std::string::npos);
    }

    {
      // missing log file
      auto e = parseLatexLogErrors("/nonexistent/dir/report.log");
      CHECK(e.size()==1);
      CHECK(e[0].message.find("could not be read")!=std::string::npos);
    }

    // real pdflatex run, if available
    if (!boost::process::search_path("pdflatex").empty())
    {
      CaseDirectory tmp(false, "latexlog-test");
      auto tex = tmp/"broken.tex";
      {
        std::ofstream f(tex.string());
        f << "\\documentclass{article}\n"
             "\\begin{document}\n"
             "Hello \\badmacro{} world\n"
             "\\end{document}\n";
      }
      LatexRunner runner(tex);
      CHECK(!runner.build());
      std::cout << "---- real run:\n" << formatLatexLogErrors(runner.errors) << std::endl;
      CHECK(!runner.errors.empty());
      CHECK(runner.errors[0].message.find("Undefined control sequence")!=std::string::npos);
      CHECK(runner.errors[0].texLine==3);

      LatexCompilationFailed ex(tex, runner.logFile(), runner.errors);
      std::cout << ex.message() << "\n" << ex.description()->errorDetails_ << std::endl;
    }
    else
    {
      std::cout << "pdflatex not found, skipping real run" << std::endl;
    }
  }
  catch (const std::exception& e)
  {
    std::cerr << e.what() << std::endl;
    return -1;
  }

  return 0;
}
