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

// #define BOOST_SPIRIT_DEBUG

#include "latextools.h"

#include <string>

#include <boost/filesystem.hpp>
#include "base/exception.h"
#include "boost/algorithm/string.hpp"
#include "base/tools.h"
#include "base/casedirectory.h"
#include "boost/process/v1.hpp"
#include "base/externalprograms.h"

#include <fstream>
#include <sstream>
#include "boost/regex.hpp"

#ifndef Q_MOC_RUN
#include "boost/spirit/include/qi.hpp"
#include "boost/variant/recursive_variant.hpp"
#include "boost/spirit/repository/include/qi_confix.hpp"
#include <boost/spirit/include/qi_eol.hpp>
#include <boost/spirit/include/phoenix.hpp>
#include <boost/phoenix/function.hpp>
#include <boost/phoenix/function/adapt_callable.hpp>
#include <boost/spirit/include/qi_no_case.hpp>
#include <boost/spirit/home/classic/utility/distinct.hpp>
#include <boost/spirit/include/qi.hpp>
#include <boost/spirit/include/karma.hpp>
#include <boost/spirit/repository/include/qi_iter_pos.hpp>

#include <boost/mpl/if.hpp>
#include <boost/mpl/assert.hpp>
#include <boost/mpl/bool.hpp>
#include <boost/utility/enable_if.hpp>
#endif

namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;

using namespace boost;

namespace insight
{

std::string cleanSymbols(const std::string& s)
{
  std::string result(s);
  boost::replace_all(result, "_", "\\_");
  boost::replace_all(result, "#", "\\#");
  boost::replace_all(result, "^", "\\textasciicircum");
  boost::replace_all(result, "[", "{[}");
  boost::replace_all(result, "]", "{]}");
  return result;
}




boost::filesystem::path cleanLatexImageFileName(const boost::filesystem::path& s)
{
  std::string stem=s.stem().string();
  replace_all(stem, ".", "_");
  replace_all(stem, " ", "_");
  return s.parent_path()/(stem+s.extension().string());
}


boost::filesystem::path findSharedImageFile(const std::string& file)
{
    auto spl = SharedPathList::global();
    boost::filesystem::path p = file;
    try
    {
        p=spl.getSharedFilePath(file+".png");
    }
    catch(...)
    {
        try
        {
            p=spl.getSharedFilePath(file+".svg");
        }
        catch(...)
        {
            try
            {
                p=spl.getSharedFilePath(file+".jpg");
            }
            catch(...)
            {
                try
                {
                    p=spl.getSharedFilePath(file+".pdf");
                }
                catch(...)
                {
                    p=file;
                }
            }
        }
    }
    return p;
}





struct Replacements
{
  std::string reformatted_;
  std::string specialchars_;
  qi::symbols<char, std::string> simple_replacements_;

  enum Format {
    BOLD
  };
  
  Replacements()
  {
    specialchars_="$\\";
  }
  virtual ~Replacements();
  virtual void appendText(const std::string& text)
  {
    reformatted_ += text;
  }
  
  virtual void appendImage(double width, const std::string& imagename) =0;
  virtual void appendSvgImage(double width, const std::string& imagename) =0;
  virtual void appendInlineFormula(const std::string& latex_formula) =0;
  virtual void appendDisplayFormula(const std::string& latex_formula) =0;
  virtual void appendFormattedText(const std::string& text, Format fmt) =0;
  virtual void appendFootnote(const std::string& footnotetext) =0;

};

Replacements::~Replacements()
{}




struct PlainTextReplacements
: Replacements
{

  PlainTextReplacements();

  void appendImage(double, const std::string& imagename) override
  {
    boost::filesystem::path fname = findSharedImageFile(imagename);

    reformatted_ += str(format("\nfile://%s\n") % fname.generic_string() );
  }

  void appendSvgImage(double, const std::string& imagename) override
  {
      return appendImage(0., imagename);
  }

  void appendInlineFormula(const std::string& latex_formula) override
  {
    reformatted_ += latex_formula;
  }

  void appendDisplayFormula(const std::string& latex_formula) override
  {
    reformatted_ += "\n  "+latex_formula+"\n";
  }

  void appendFormattedText(const std::string& text, Format) override
  {
    reformatted_ += text;
  }

  void appendFootnote(const std::string& footnotetext) override
  {
      reformatted_ += " (" + footnotetext + ")";
  }
};

PlainTextReplacements::PlainTextReplacements()
{}


struct LaTeXReplacements
: Replacements
{

  LaTeXReplacements();

  void appendImage(double width, const std::string& imagename) override
  {
    boost::filesystem::path fname = findSharedImageFile(imagename);
    fname = boost::filesystem::path(fname).replace_extension("");
    reformatted_ += str(
        format("\\includegraphics[keepaspectratio,width=%d\\linewidth]{%s}")
        % width % fname.generic_string() );
  }

  void appendSvgImage(double width, const std::string& imagename) override
  {
      boost::filesystem::path fname = findSharedImageFile(imagename);
      fname = boost::filesystem::path(fname).replace_extension("");
      reformatted_ += str(
          format("\\includesvg[width=%d\\linewidth]{%s}")
          % width % fname.generic_string() );
  }

  void appendInlineFormula(const std::string& latex_formula) override
  {
    reformatted_ += "$"+latex_formula+"$";
  }
  void appendDisplayFormula(const std::string& latex_formula) override
  {
    reformatted_ += "$$"+latex_formula+"$$";
  }
  void appendFormattedText(const std::string& text, Format) override
  {
    reformatted_ += "{\\bf "+text+"}";
  }
  void appendFootnote(const std::string& footnotetext) override
  {
      reformatted_ += "\\footnote{" + footnotetext + "}";
  }

};

LaTeXReplacements::LaTeXReplacements()
{
  specialchars_+="\n_#[]^%&~<>";
  simple_replacements_.add("\n", "\\\\\n");
  simple_replacements_.add("_", "\\_");
  simple_replacements_.add("#", "\\#");
  simple_replacements_.add("&", "\\&");
  simple_replacements_.add("\\%", "\\%");
  simple_replacements_.add("%", "\\%");
  simple_replacements_.add("[", "{[}");
  simple_replacements_.add("]", "{]}");
  simple_replacements_.add("~", "\\textasciitilde ");
  simple_replacements_.add("^", "\\textasciicircum ");
  simple_replacements_.add("<", "\\textless ");
  simple_replacements_.add(">", "\\textgreater ");
}

struct TemporaryCachedFile
: public boost::filesystem::path
{
  TemporaryCachedFile(const std::string& extension)
    : boost::filesystem::path
      (
        boost::filesystem::unique_path
        (
          boost::filesystem::temp_directory_path()
          / ("html-replacement-%%%%%%%."+extension)
        )
       )
  {
  }

  ~TemporaryCachedFile()
  {
    if (boost::filesystem::exists(*this))
      boost::filesystem::remove(*this);
  }
};





typedef std::shared_ptr<TemporaryCachedFile> TemporaryCachedFilePtr;

// maybe need to add some expiry duration...
struct FilesCache
    : std::map<std::string, TemporaryCachedFilePtr>
{
};

void runLatex(const std::string& formula_code, const boost::filesystem::path& output)
{
  insight::CurrentExceptionContext ex("rendering formula into PNG image");

  insight::dbg()<<"formula code: "<<formula_code<<std::endl;

  CaseDirectory subdir(false, boost::filesystem::temp_directory_path()/"runLatex" );
  insight::dbg()<<"subdir: "<<subdir<<std::endl;

  boost::filesystem::path tex_filename = subdir/"input.tex";
  std::ofstream tex( tex_filename.string() );
  tex<<
        "\\documentclass{article}\n"
        "\\pagestyle{empty}\n"
        "\\begin{document}\n"
        "\\[" << formula_code << "\\]\n"
        "\\newpage\n"
        "\\end{document}"
        ;
  tex.close();


  boost::process::system
  (
     boost::process::search_path("latex"),
     boost::process::args
        ({
          "-file-line-error-style",
          "-interaction=nonstopmode",
          tex_filename.filename().string()
         }),
     boost::process::start_dir(boost::filesystem::absolute(subdir))
  );

  boost::process::system
  (
     boost::process::search_path("dvipng"),
     boost::process::args
        ({"--freetype0",
          "-Q", "9",
          "-z", "3",
          "--depth",
          "-q",
          "-T", "tight",
          "-D", "150",
          "-bg", "Transparent",
          "-o", output.string(),
          tex_filename.replace_extension(".dvi").string()
         })
  );

  insight::dbg()<<"tex file: "<<tex_filename<<", output file: "<<output<<std::endl;
}

struct FormulaRenderFilesCache
: public FilesCache
{
  boost::filesystem::path renderLatexFormula(const std::string& formula_code)
  {
    auto i=find(formula_code);
    if (i!=end())
    {
      return *i->second;
    }
    else
    {
      TemporaryCachedFilePtr result(new TemporaryCachedFile("png"));

      runLatex(formula_code, *result);

      insert(value_type(formula_code, result));
      return *result;
    }
  }
};




struct HTMLReplacements
: Replacements
{
  static FormulaRenderFilesCache formulaCache;

  int imageWidth_;

  HTMLReplacements(int imageWidth);
  
  void appendImage(double width, const std::string& imagename) override
  {
    boost::filesystem::path fname = findSharedImageFile(imagename);
    std::string code =
        str(format("<img width=\"%d\" src=\"file:///%s\">")
            % int( double(imageWidth_)*width ) % fname.generic_path().string() );
    reformatted_ += code;
  }

  void appendSvgImage(double width, const std::string& imagename) override
  {
      return appendImage(width, imagename);
  }

  void appendInlineFormula(const std::string& latex_formula) override
  {
    auto rff = formulaCache.renderLatexFormula(latex_formula);
    std::string code = "<img src=\"file:///"+rff.generic_path().string()+"\">";
    reformatted_ += code;
  }

  void appendDisplayFormula(const std::string& latex_formula) override
  {
    auto rff = formulaCache.renderLatexFormula(latex_formula);
    std::string code = "<br>\n  <img src=\"file:///"+rff.generic_path().string()+"\"><br>\n";
    reformatted_ += code;
  }

  void appendFormattedText(const std::string& text, Format) override
  {
    reformatted_ += "<b>"+text+"</b>";
  }

  void appendFootnote(const std::string& footnotetext) override
  {
      reformatted_ += " ("+footnotetext+")";
  }
};

FormulaRenderFilesCache HTMLReplacements::formulaCache;

std::string combine(const std::vector<std::string>& strings)
{
  return join(strings, "");
}

HTMLReplacements::HTMLReplacements(int imageWidth)
  : imageWidth_(imageWidth)
{
  specialchars_+="\n&<>^~";
  simple_replacements_.add("\n", "<br>\n");
  simple_replacements_.add("&", "&amp;");
  simple_replacements_.add("<", "&lt;");
  simple_replacements_.add(">", "&gt;");
  simple_replacements_.add("^", "&circ;");
  simple_replacements_.add("~", "&tilde;");
}

struct StringParser
  : qi::grammar<std::string::iterator >
{
  
  qi::rule< std::string::iterator > start;   
  qi::rule< std::string::iterator, std::string() >
   inlineformula, displayformula, image, svgimage, verbatimtext;
    

    StringParser(Replacements& rep)
    : qi::grammar<std::string::iterator>::base_type(start)
    {
      inlineformula =  qi::as_string[
            '$' > +(~qi::char_("$")) - qi::char_('$')  > '$'
      ];
      displayformula =  qi::as_string[
          qi::lit("$$") > +(~qi::char_("$")) - qi::char_('$') > qi::lit("$$")
      ];
      verbatimtext =
            qi::lit("\\begin{verbatim}")
          > qi::lexeme[ *( (qi::as_string[~qi::char_(rep.specialchars_)])|rep.simple_replacements_ - qi::lit("\\end{verbatim}") ) ][ qi::_val = phx::bind(&combine, qi::_1) ]
          > qi::lit("\\end{verbatim}");

      image = 
      (
	qi::lit("\\includegraphics") 
        > '[' > qi::lit("width") > '=' > (qi::double_|qi::attr(1.0)) > qi::lit("\\linewidth") > ']'
        > '{' > qi::as_string[qi::lexeme[ *(qi::char_ - qi::char_('}')) ]] > '}'
      ) [ phx::bind(&Replacements::appendImage, &rep, qi::_1, qi::_2) ]
	;

      svgimage =
          (
              qi::lit("\\includesvg")
              > '[' > qi::lit("width") > '=' > (qi::double_|qi::attr(1.0)) > qi::lit("\\linewidth") > ']'
              > '{' > qi::as_string[qi::lexeme[ *(qi::char_ - qi::char_('}')) ]] > '}'
              ) [ phx::bind(&Replacements::appendSvgImage, &rep, qi::_1, qi::_2) ]
          ;

      start = *(
        ( qi::lit("\\footnote")
           > '{'
           > qi::as_string[ *(qi::char_ - qi::char_('}')) ]
                          [ phx::bind(&Replacements::appendFootnote, &rep, qi::_1) ]
           > '}' )
        |
        verbatimtext
          [ phx::bind(&Replacements::appendText, &rep, qi::_1) ]
        |
        ( '{' >>
          ( qi::as_string[ qi::lit("\\bf") >> qi::lexeme[ *(qi::char_ - qi::char_('}')) ] >> '}' ] )
            [ phx::bind(&Replacements::appendFormattedText, &rep, qi::_1, Replacements::BOLD) ]
//          |
//          ( qi::as_string[ qi::lit("\\sl") >> qi::lexeme[ *(qi::char_ - qi::char_('}')) ] >>qi::lit("}") ] )
//            [ phx::bind(&Replacements::appendFormattedText, &rep, qi::_1, Replacements::BOLD) ]
        )
        |
          // plain text; stops at '{' as well, so that a {\bf ...} inside the
          // text is recognized by the alternative above
          qi::as_string[ +(~qi::char_(rep.specialchars_+"{")) ]
                [ phx::bind(&Replacements::appendText, &rep, qi::_1) ]
        |
        image
        |
        svgimage
        |
        displayformula
          [ phx::bind(&Replacements::appendDisplayFormula, &rep, qi::_1) ]
        |
        inlineformula
          [ phx::bind(&Replacements::appendInlineFormula, &rep, qi::_1) ]
            |
            rep.simple_replacements_ [ phx::bind(&Replacements::appendText, &rep, qi::_1) ]
        |
          // a '{' which does not start {\bf ...}
          qi::as_string[ qi::char_('{') ]
                [ phx::bind(&Replacements::appendText, &rep, qi::_1) ]
          )
      ; 
      
//       text = "Text{" >> content >> "};";  
//       escChar = '\\' >> qi::char_("\\{}");
      
//       BOOST_SPIRIT_DEBUG_NODE(formula);
//       BOOST_SPIRIT_DEBUG_NODE(image);
//       BOOST_SPIRIT_DEBUG_NODE(start);
      
          qi::on_error<qi::fail>(start,
                   phx::ref(std::cout)
                   << "Error! Expecting "
                   << qi::_4
                   << " here: '"
                   << phx::construct<std::string>(qi::_3, qi::_2)
                   << "'\n"
                  );
    }
};



std::string reformat(const std::string& simplelatex, Replacements& rep)
{
  std::string original(simplelatex);

#ifdef WIN32
  boost::replace_all(original, "\r\n", "\n");
#endif
  
  StringParser parser(rep);
  
  std::string::iterator 
    start=original.begin(), 
    end=original.end();
    
  bool r = qi::parse(
      start,
      end,
      parser
  );
  
  if (start != end)
  {
      std::ostringstream msg;
      msg << "Failed to translate simple latex text: \""<<simplelatex<<"\""<<std::endl
          <<"Fail at "<<int(start-original.begin())<<", \""<<std::string(start, end)<<"\""<<std::endl;
    throw insight::Exception(msg.str());
  }
  
  return rep.reformatted_;
}



SimpleLatex::SimpleLatex()
{}


SimpleLatex::SimpleLatex(const SimpleLatex& slt)
: simpleLatex_code_(slt.simpleLatex_code_)
{}


SimpleLatex::SimpleLatex(const std::string &slt)
    : simpleLatex_code_(slt)
{}

SimpleLatex::SimpleLatex(const char * simpleLatex)
    : simpleLatex_code_(simpleLatex)
{}

const std::string& SimpleLatex::simpleLatex() const
{
  return simpleLatex_code_;
}



std::string& SimpleLatex::simpleLatex()
{
  return simpleLatex_code_;
}




std::string SimpleLatex::toLaTeX() const
{
  LaTeXReplacements rep;
  return reformat(simpleLatex_code_, rep);
}




std::string SimpleLatex::toHTML(int imageWidth) const
{
  HTMLReplacements rep(imageWidth);
  return reformat(simpleLatex_code_, rep);
}



std::string SimpleLatex::toPlainText() const
{
  PlainTextReplacements rep;
  return reformat(simpleLatex_code_, rep);
}

bool SimpleLatex::empty() const
{
  return simpleLatex_code_.empty();
}



std::string SimpleLatex::LaTeXFromPlainText(const std::string&)
{
    throw insight::Exception("SimpleLatex::LaTeXFromPlainText: Not Implemented");
}




bool SimpleLatex::operator!=(const SimpleLatex &o) const
{
    return simpleLatex_code_!=o.simpleLatex_code_;
}





namespace
{

bool isSecondaryLatexError(const std::string& msg)
{
    return boost::starts_with(msg, "Emergency stop")
        || boost::starts_with(msg, "==> Fatal error occurred")
        || boost::starts_with(msg, " ==> Fatal error occurred");
}

// lines without information in error context
bool isLatexHelpBoilerplate(const std::string& line)
{
    auto t = boost::trim_copy(line);
    return t.empty()
        || t == "..."
        || boost::starts_with(t, "Type  H <return>")
        || ( boost::starts_with(t, "See the ")
             && boost::ends_with(t, "for explanation.") );
}

}



std::vector<LatexLogMessage> parseLatexLogErrors(
    std::istream& log,
    size_t maxErrors )
{
    static const boost::regex
        // -file-line-error format: "./report.tex:12: Undefined control sequence."
        fileLineError("^(\\S[^:]*\\.[A-Za-z0-9]+):([0-9]+): (.+)$"),
        // source line indicator: "l.12 \foo"
        lineIndicator("^l\\.([0-9]+)( .*)?$");

    const size_t maxContextLines = 8, tailLines = 20;

    std::vector<std::string> lines;
    {
        std::string line;
        while (std::getline(log, line))
        {
            if (!line.empty() && line.back()=='\r') line.pop_back();
            lines.push_back(line);
        }
    }

    std::vector<LatexLogMessage> primary, secondary;

    for (size_t i=0; i<lines.size(); ++i)
    {
        const auto& line = lines[i];
        LatexLogMessage m;
        boost::smatch match;

        if (boost::starts_with(line, "! "))
        {
            m.message = line.substr(2);
        }
        else if (boost::regex_match(line, match, fileLineError))
        {
            m.file = match[1];
            m.texLine = std::stoi(match[2]);
            m.message = match[3];
        }
        else
            continue;

        // collect context up to and including the "l.<N> ..." line
        std::vector<std::string> ctx;
        size_t j=i+1;
        for (; j<lines.size() && ctx.size()<maxContextLines; ++j)
        {
            const auto& cl = lines[j];
            if (boost::starts_with(cl, "! ")
                || boost::regex_match(cl, fileLineError))
            {
                break; // next error
            }
            if ( isLatexHelpBoilerplate(cl) )
                continue;
            ctx.push_back(cl);
            if (boost::regex_match(cl, match, lineIndicator))
            {
                if (m.texLine<0) m.texLine=std::stoi(match[1]);
                // the following line contains the rest of the source line
                if (j+1<lines.size() && !boost::trim_copy(lines[j+1]).empty())
                {
                    ctx.push_back(lines[j+1]);
                    ++j;
                }
                ++j;
                break;
            }
        }
        m.context = boost::join(ctx, "\n");
        i = j-1;

        if (isSecondaryLatexError(m.message))
            secondary.push_back(m);
        else if (primary.size()<maxErrors)
            primary.push_back(m);
    }

    if (primary.empty() && secondary.empty())
    {
        // no error message identified: present tail of log
        LatexLogMessage m;
        size_t s = lines.size()>tailLines ? lines.size()-tailLines : 0;
        m.context = boost::join(
            std::vector<std::string>(lines.begin()+s, lines.end()), "\n" );
        if (m.context.empty())
            m.message = "the log file is empty";
        primary.push_back(m);
    }
    else if (primary.empty())
    {
        primary = secondary;
    }

    return primary;
}




std::vector<LatexLogMessage> parseLatexLogErrors(
    const boost::filesystem::path& logFile,
    size_t maxErrors )
{
    std::ifstream log(logFile.string());
    if (!log.is_open())
    {
        LatexLogMessage m;
        m.message = "log file "+logFile.string()+" could not be read";
        return { m };
    }
    return parseLatexLogErrors(log, maxErrors);
}




std::string formatLatexLogErrors(const std::vector<LatexLogMessage>& errors)
{
    std::ostringstream os;
    for (size_t k=0; k<errors.size(); ++k)
    {
        const auto& e = errors[k];
        if (k>0) os << "\n";
        if (!e.message.empty())
        {
            os << "* ";
            if (!e.file.empty()) os << e.file << ":";
            if (e.texLine>=0) os << (e.file.empty()?"line ":"") << e.texLine << ": ";
            else if (!e.file.empty()) os << " ";
            os << e.message << "\n";
        }
        else
        {
            os << "No error message found in log file. Last lines of the log:\n";
        }
        if (!e.context.empty())
        {
            std::vector<std::string> cl;
            boost::split(cl, e.context, boost::is_any_of("\n"));
            for (const auto& l: cl)
                os << "    " << l << "\n";
        }
    }
    return os.str();
}




LatexCompilationFailed::LatexCompilationFailed(
    const boost::filesystem::path& texFile,
    const boost::filesystem::path& logFile,
    const std::vector<LatexLogMessage>& errors )
  : Exception(
        "Failed to compile LaTeX file %s into PDF%s",
        texFile.filename().string().c_str(),
        ( (!errors.empty() && !errors.front().message.empty()) ?
             (": "+errors.front().message) : std::string(".") ).c_str() ),
    errors_(errors)
{
    errorDescription_->errorDetails_ =
        "pdflatex reported:\n"
        + formatLatexLogErrors(errors)
        + "\nComplete log: " + logFile.string() + "\n";
}




const std::vector<LatexLogMessage>& LatexCompilationFailed::errors() const
{
    return errors_;
}




LatexRunner::LatexRunner(const boost::filesystem::path& tex)
  : tex_file(tex.filename()),
    workdir(boost::filesystem::absolute(tex.parent_path())),
    base_name(tex_file.stem().string())
{}



boost::filesystem::path LatexRunner::logFile() const
{
    return workdir/(base_name+".log");
}



// Run pdflatex once, return exit code
int LatexRunner::run_pdflatex()
{
    // copy into a boost::process::environment (not the native_environment
    // view returned by this_process::environment()): only the former has a
    // char->wchar_t converter, which is needed on Windows where the
    // filesystem::path executable selects a wide-char executor
    boost::process::environment env = boost::this_process::environment();
    // avoid wrapping of long lines in the log file
    env["max_print_line"] = "1000";

    int ret = boost::process::system(
        ExternalPrograms::path("pdflatex"),
        boost::process::args({
            "-interaction=nonstopmode",
            "-halt-on-error",
            "-file-line-error",
            tex_file.string() }),
        boost::process::std_out > boost::process::null,
        boost::process::std_err > boost::process::null,
        boost::process::start_dir(workdir),
        env
        );
    return ret;
}




// Run bibtex once if .aux references a bibliography
bool LatexRunner::run_bibtex()
{
    std::string aux_file = base_name + ".aux";
    if (!needs_bibtex(aux_file))
        return false;

    boost::process::system(
        "bibtex",
        boost::process::args({base_name}),
        boost::process::std_out > boost::process::null,
        boost::process::std_err > boost::process::null,
        boost::process::start_dir(workdir)
        );
    return true;
}




// Check .log for "Rerun" warnings
bool LatexRunner::needs_rerun()
{
    std::string log_file = base_name + ".log";
    std::ifstream log( (workdir/log_file).string() );
    if (!log.is_open()) return false;

    std::string line;
    // Standard patterns that require a rerun
    static const std::vector<boost::regex> rerun_patterns = {
        boost::regex("Rerun to get cross-references right"),
        boost::regex("Rerun to get outlines right"),
        boost::regex("Rerun LaTeX"),
        boost::regex("There were undefined references"),
        boost::regex("Label\\(s\\) may have changed"),
    };

    while (std::getline(log, line)) {
        for (const auto& pattern : rerun_patterns) {
            if (boost::regex_search(line, pattern))
                return true;
        }
    }
    return false;
}



// Check .aux for \bibdata (means bibtex is needed)
bool LatexRunner::needs_bibtex(const std::string& aux_file)
{
    std::ifstream aux( (workdir/aux_file).string() );
    if (!aux.is_open()) return false;
    std::string line;
    while (std::getline(aux, line))
    {
        if (line.find("\\bibdata") != std::string::npos)
            return true;
    }
    return false;
}



// Full build loop
bool LatexRunner::build()
{
    std::cout << "[1] Running pdflatex..." << std::endl;
    errors.clear();
    if (run_pdflatex() != 0)
    {
        errors = parseLatexLogErrors(logFile());
        insight::dbg() << "pdflatex failed:\n" << formatLatexLogErrors(errors) << std::endl;
        return false;
    }

    // Run bibtex if needed (after first pdflatex pass)
    if (run_bibtex())
    {
        std::cout << "[bibtex] Running bibtex..." << std::endl;
    }

    for (int i = 2; i <= max_runs; ++i)
    {
        if (!needs_rerun())
        {
            std::cout << "Done. Stable after " << (i - 1) << " run(s)." << std::endl;
            return true;
        }

        std::cout << "[" << i << "] Rerun needed, running pdflatex..." << std::endl;
        if (run_pdflatex() != 0)
        {
            errors = parseLatexLogErrors(logFile());
            insight::dbg() << "pdflatex failed on run " << i << ":\n"
                           << formatLatexLogErrors(errors) << std::endl;
            return false;
        }
    }

    std::cerr << "Warning: reached max runs (" << max_runs << "), references may be unresolved." << std::endl;
    return true;
}




}
