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


#include "openfoamdict.h"
#include "openfoamtools.h"
#include <iterator>
#include <sstream>

#define BOOST_SPIRIT_DEBUG

#include "boost/spirit/include/qi.hpp"
#include "boost/spirit/repository/include/qi_confix.hpp"
#include <boost/spirit/include/qi_eol.hpp>

#include <boost/fusion/include/std_pair.hpp>
#include "boost/lexical_cast.hpp"

#include "boost/iostreams/filtering_stream.hpp"
#include "boost/iostreams/filter/gzip.hpp"

#include "base/tools.h"

using namespace std;
using namespace boost;


namespace std
{


bool operator==(
    const insight::OFDictData::data& d,
    const std::string& s )
{
    const std::string* s1=boost::get<std::string>(&d);
    if (!s1) return false;
    return (*s1==s);
}

bool operator==(
    const std::string& s,
    const insight::OFDictData::data& d )
{
    return d==s;
}

}



namespace insight
{


namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;

template <typename Iterator>
struct skip_grammar : public qi::grammar<Iterator>
{
        skip_grammar() : skip_grammar::base_type(skip, "PL/0")
        {
            skip
                =   boost::spirit::ascii::space
                | repo::confix("/*", "*/")[*(qi::char_ - "*/")]
                | repo::confix("//", qi::eol)[*(qi::char_ - qi::eol)]
                ;
        }

        qi::rule<Iterator> skip;

};

template <typename Iterator, typename ResultType, typename Skipper = skip_grammar<Iterator> >
struct OpenFOAMDictParserBase
  : public qi::grammar<Iterator, ResultType(), Skipper>
{
    typedef ResultType result_type;
    typedef OpenFOAMDictParserBase<Iterator,ResultType,Skipper> base_type;

    qi::rule<Iterator, ResultType(), Skipper> startRule;

    qi::rule<Iterator, OFDictData::entry(), Skipper> rpair, rmacroEntry, rkeyValue;
    qi::rule<Iterator, std::string()> rmacro;
    qi::rule<Iterator, std::string()> ridentifier;
    qi::rule<Iterator> rparenGroup;
    qi::rule<Iterator, std::string()> rstring;
    qi::rule<Iterator, std::string()> rraw;
    qi::rule<Iterator, OFDictData::data(), Skipper> rentry;
    qi::rule<Iterator, OFDictData::dimensionedData(), Skipper> rdimensionedData;
    qi::rule<Iterator, OFDictData::dict(), Skipper> rsubdict;
    qi::rule<Iterator, OFDictData::list(), Skipper> rlist;

    OpenFOAMDictParserBase()
        : qi::grammar<Iterator, ResultType(), Skipper>(startRule)
    {
      using namespace qi;

        // Keys may be words or quoted strings (regular expressions, e.g. "(p|pcorr)").
        // Quoted keys keep their quotes, like string values.
        // Macro entries like "$p;" are kept as opaque entries (key "$p", empty value),
        // they are not expanded.
        rmacroEntry = rmacro >> qi::attr(OFDictData::data(std::string())) >> -qi::lit(';');
        rkeyValue =
            ( rstring | ridentifier ) >> ( (rentry>>qi::lit(';')) | rsubdict | (rraw>>qi::lit(';'))) ;
        rpair  =  rmacroEntry | rkeyValue;
        // A word may contain parentheses only as balanced pairs, e.g. div(phi,U)
        // or div(((rho*nuEff)*dev2(T(grad(U))))). An unmatched ')' ends the word,
        // so that lists like (gas liquid) are parsed correctly.
        // This is the same rule as in OpenFOAM's tokenizer.
        // No skipper in these rules: whitespace ends a word.
        rparenGroup  =  qi::lit('(') >> *( (~char_("\"\\/;{}()")-qi::space) | rparenGroup ) >> qi::lit(')');
        ridentifier  =  qi::raw[ alpha >> *( (~char_("\"\\/;{}()")-qi::space) | rparenGroup ) ];
        // $name, $:scoped.name, $a/b, ${braced/name}
        rmacro = qi::raw[ char_('$') >>
                    ( ( qi::lit('{') >> *(~char_('}')) >> qi::lit('}') )
                    | +( (~char_("\"\\;{}()")-qi::space) | rparenGroup ) ) ];
        rstring = qi::lexeme[ char_('"') >> *(~qi::char_('"')) >> char_('"') ];
        rraw = ( ~qi::char_("\"{}();") >> *(~qi::char_(';')) )|qi::string("");
        qi::real_parser<double, qi::strict_real_policies<double> > strict_double;
        rentry = ( strict_double | rlist |  rdimensionedData | qi::int_ | rstring | rmacro | ridentifier | rsubdict );
        rdimensionedData = ridentifier >> qi::lit('[') >> qi::repeat(7)[qi::int_] >> qi::lit(']') >> rentry;
        rsubdict = qi::lit('{') >> *(rpair) >> qi::lit('}');
        rlist = qi::omit[ -qi::int_ ] >> qi::lit('(') >> *(rentry) >> qi::lit(')');
    }

};


template <typename Iterator, typename Skipper = skip_grammar<Iterator> >
struct OpenFOAMDictParser
    : public OpenFOAMDictParserBase<Iterator,OFDictData::dict,Skipper>
{

    OpenFOAMDictParser()
        : OpenFOAMDictParser::base_type()
    {
      using namespace qi;

      this->startRule =
          *( this->rpair );
    }

};



template <typename Iterator, typename Skipper = skip_grammar<Iterator> >
struct OpenFOAMBoundaryDictParser
  : public OpenFOAMDictParserBase<Iterator, OFDictData::dict,Skipper>
{
    OpenFOAMBoundaryDictParser()
        : OpenFOAMBoundaryDictParser::base_type()
    {
      using namespace qi;

      this->startRule =
         this->rpair >> //header
         qi::omit[ qi::int_ ] >> qi::lit('(') // boundary list
               >> *(this->rpair) // patch entry
               >> qi::lit(')') >> (-qi::lit(';'));
    }

};



template <typename Iterator, typename Skipper = skip_grammar<Iterator> >
struct OpenFOAMEMeshParser
    : public OpenFOAMDictParserBase<
          Iterator,
          boost::fusion::vector<OFDictData::entry,OFDictData::list,OFDictData::list>,
          Skipper>
{

    OpenFOAMEMeshParser()
        : OpenFOAMEMeshParser::base_type()
    {
        using namespace qi;

        this->startRule =
               this->rpair  //header
            >> this->rlist // point list
            >> this->rlist // edges list
            ;
    }

};


template <typename Parser, typename Result, typename Iterator>
bool parseOpenFOAMDict(Iterator first, Iterator last, Result& d)
{
    Iterator orgbegin=first;
    bool r=false;
    try
    {
        Parser parser;
        skip_grammar<Iterator> skip;

        r = qi::phrase_parse(
                     first,
                     last,
                     parser,
                     skip,
                     d
                 );
    }
    catch ( const qi::expectation_failure<std::string::iterator>& e )
    {
        std::ostringstream os;
        os << e.what_;
//         throw insight::Exception(os.str(), int(e.first-orgbegin), int(e.last-orgbegin));
        r=false;
    }

    if (first != last) // fail if we did not get a full match
        r=false;
    
    return r;
}


void readOpenFOAMDict(const boost::filesystem::path& dictFile, OFDictData::dict& d)
{
    boost::filesystem::path compressedDictFile = dictFile;
    compressedDictFile.replace_extension(".gz");
    
    if (exists(dictFile))
    {
//         cout<<"reading ascii dictionary "<<dictFile.string()<<endl;
        std::ifstream f(dictFile.string());
        if (!readOpenFOAMDict(f, d))
            throw insight::Exception("Failed to read dictionary "+dictFile.string());
    }
    else if (exists(compressedDictFile))
    {
//         cout<<"reading gz dictionary "<<compressedDictFile.string()<<endl;
        std::ifstream compressedDict(compressedDictFile.string());
        boost::iostreams::filtering_streambuf<boost::iostreams::input> in;
        in.push(boost::iostreams::gzip_decompressor());
        in.push(compressedDict);     

        std::istream f(&in);
        if (!readOpenFOAMDict(f, d))
            throw insight::Exception("Failed to read dictionary "+compressedDictFile.string());
    }
    else
    {
        throw insight::Exception("Neither dictionary "+dictFile.string()+" nor "+compressedDictFile.string()+" exist!");
    }
}




bool readOpenFOAMDict(std::istream& in, OFDictData::dict& d)
{
    std::istreambuf_iterator<char> eos;
    std::string contents(std::istreambuf_iterator<char>(in), eos);
    
    if (!parseOpenFOAMDict<OpenFOAMDictParser<std::string::iterator> >(
            contents.begin(), contents.end(), d))
    {
        return false;
    }
    
    // remove "FoamFile" entry, if present
    OFDictData::dict::iterator i=d.find("FoamFile");
    if (i!=d.end())
    {
      d.erase(i);
    }

    return true;
}




void writeOpenFOAMDict(
    const boost::filesystem::path& dictpath,
    const OFDictData::dictFile& dict )
{
  if (!exists(dictpath.parent_path())) 
  {
    boost::filesystem::create_directories(dictpath.parent_path());
  }

  std::ofstream out(dictpath.c_str());
  writeOpenFOAMDict( out, dict, boost::filesystem::path(dictpath).stem().string() );
}




void writeOpenFOAMDict(std::ostream& out, const OFDictData::dictFile& d, const std::string& objname)
{
  out /*<< std::scientific*/ << std::setprecision(18);
    out<<"FoamFile"<<endl
       <<"{"<<endl
       <<" version     "+toString(d.dictVersion)+";"<<endl
       <<" format      ascii;"<<endl
       <<" class       "+d.className+";"<<endl
       <<" object      " << objname << ";"<<endl
       <<"}"<<endl;

    for (OFDictData::dict::const_iterator i=d.begin(); i!=d.end(); i++)
    {
      out<< i->first << " " << i->second;
      const OFDictData::data* o=&(i->second);
      if (!boost::get<OFDictData::dict>(o)) out<<";";
      out << "\n";
    }
}


bool readOpenFOAMBoundaryDict(std::istream& in, OFDictData::dict& d)
{
    std::istreambuf_iterator<char> eos;
    std::string contents(std::istreambuf_iterator<char>(in), eos);

    if (!parseOpenFOAMDict<OpenFOAMBoundaryDictParser<std::string::iterator> >(contents.begin(), contents.end(), d))
    {
        return false;
    }

    // remove "FoamFile" entry, if present
    OFDictData::dict::iterator i=d.find("FoamFile");
    if (i!=d.end())
    {
      d.erase(i);
    }

    for ( OFDictData::dict::const_iterator i=d.begin(); i!=d.end(); i++)
        {
          std::cout << "\"" << i->first << "\"" << std::endl;
        }

   return true;
}


bool readOpenFOAMEMesh(std::istream& in, insight::eMesh& em)
{
    std::istreambuf_iterator<char> eos;
    std::string contents(std::istreambuf_iterator<char>(in), eos);

    boost::fusion::vector<OFDictData::entry,OFDictData::list,OFDictData::list> d;
    if (!parseOpenFOAMDict<OpenFOAMEMeshParser<std::string::iterator> >(
            contents.begin(), contents.end(), d))
    {
        return false;
    }

    auto ptListRaw=boost::fusion::at_c<1>(d);
    std::vector<arma::mat> ptList;
    std::transform(
        ptListRaw.begin(), ptListRaw.end(),
        std::back_inserter(ptList),
        [](const OFDictData::data& e)
        {
            auto&v=boost::get<OFDictData::list>(e);
            return vec3(
                as_scalar(v[0]),
                as_scalar(v[1]),
                as_scalar(v[2])
                );
        }
        );


    auto edgListRaw=boost::fusion::at_c<2>(d);
    typedef std::pair<int,int> Edge;
    std::vector<Edge> edges;
    std::transform(
        edgListRaw.begin(), edgListRaw.end(),
        std::back_inserter(edges),
        [](const OFDictData::data& e)
        {
            auto&el=boost::get<OFDictData::list>(e);
            return Edge(
                boost::get<int>(el[0]),
                boost::get<int>(el[1])
                );
        }
        );

    em=eMesh(ptList, edges);

    return true;
}




void writeOpenFOAMBoundaryDict(std::ostream& out, const OFDictData::dictFile& d, bool filterZeroSizesPatches)
{
  struct PatchInfo { std::string name; int startFace; int nFaces; };
  typedef std::vector<PatchInfo> Ordering;

  Ordering ord;
  for ( const OFDictData::dictFile::value_type& i: d )
  {
    auto sd=d.subDict(i.first);

    int nfaces=sd.getInt("nFaces");

    if ( !(filterZeroSizesPatches && nfaces==0) )
      ord.push_back( PatchInfo{i.first, sd.getInt("startFace"), nfaces} );
  }

  std::sort(ord.begin(), ord.end(),
            [](const Ordering::value_type& f, const Ordering::value_type& s)
            {
              if (f.startFace == s.startFace)
                return (f.nFaces < s.nFaces);
              else
                return (f.startFace < s.startFace);
            }
  );

  out /*<< std::scientific*/ << std::setprecision(18);
    out<<"FoamFile"<<endl
       <<"{"<<endl
       <<" version     "+toString(d.dictVersion)+";"<<endl
       <<" format      ascii;"<<endl
       <<" class       "+d.className+";"<<endl
       <<" object      boundary;"<<endl
       <<"}"<<endl;

    out << ord.size() << endl
        << "(" << endl;

    for (const auto& j: ord)
    {
      auto i=d.find(j.name);
      out<< i->first << "\n" << i->second;
//       const OFDictData::data* o=&(i->second);
      //if (!boost::get<OFDictData::dict>(o)) out<<";";
      out << "\n";
    }

    out << ")" << endl;
}

void writeOpenFOAMSequentialDict(std::ostream& out, const OFDictData::dictFile& d, const std::string& objname, bool skip_header)
{
  out /*<< std::scientific*/ << std::setprecision(18);
  if (!skip_header)
  {
    out<<"FoamFile"<<endl
       <<"{"<<endl
       <<" version     "+toString(d.dictVersion)+";"<<endl
       <<" format      ascii;"<<endl
       <<" class       "+d.className+";"<<endl
       <<" object      " << objname << ";"<<endl
       <<"}"<<endl;
  }
  for (OFDictData::dict::const_iterator i=d.begin(); i!=d.end(); i++)
  {
    out<< i->second;
//       const OFDictData::data* o=&(i->second);
    //if (!boost::get<OFDictData::dict>(o)) out<<";";
    out << "\n";
  }
}

bool patchExists(const OFDictData::dict& bd, const std::string& patchName)
{
  return (bd.find(patchName)!=bd.end());
}

namespace OFDictData
{

std::vector<int> dimension(int d0, int d1, int d2, int d3, int d4, int d5, int d6)
{
  std::vector<int> d(7);
  d[0]=d0;
  d[1]=d1;
  d[2]=d2;
  d[3]=d3;
  d[4]=d4;
  d[5]=d5;
  d[6]=d6;
  return d;
}

double as_scalar(const data& d)
{
    if (const double *v = boost::get<double>(&d))
    {
        return *v;
    }
    else if (const int *v = boost::get<int>(&d))
    {
        return *v;
    }
    else 
    {
        throw insight::Exception("could not cast dict entry into scalar!");
        return nan("NAN");
    }
}

dimensionedData::dimensionedData()
: boost::fusion::tuple<
  std::string,
  std::vector<int>,
  data>()
{
}

dimensionedData::dimensionedData(const std::string& n, const std::vector<int>& dim, const data& d)
: boost::fusion::tuple<
  std::string,
  std::vector<int>,
  data>(n, dim, d)
{
}

list::list()
{}

list::list(std::initializer_list<OFDictData::data> ini)
  : std::vector<OFDictData::data>(ini)
{

}
    
    
void list::insertNoDuplicate(const OFDictData::data& d)
{
  std::vector< OFDictData::data >::const_iterator location;
  location = std::find( begin(), end(), d );
  if (location==end()) push_back(d);
}


void dict::merge_overwrite(const std::map<std::string, data> &tbi)
{
    for (const auto& [k, v] : tbi)
        insert_or_assign(k, v);
}

void dict::operator+=(const std::map<std::string, data> &tbi)
{
    merge_overwrite(tbi);
}

dict& dict::subDict(const std::string& key, bool createIfNonexistent)
{
  dict::iterator i=find(key);
  if ( (i==end()) && createIfNonexistent )
  {
    (*this)[key]=dict();
  }
  return this->lookup<dict>(key);
}

list& dict::getList(const std::string& key, bool createIfNonexistent)
{
  dict::iterator i=find(key);
  if ( (i==end()) && createIfNonexistent )
  {
    (*this)[key]=list();
  }
  return this->lookup<list>(key);
}

void dict::write(std::ostream& os, int indentLevel) const
{
  std::string prec(indentLevel, ' ');
  std::string pren(indentLevel+1, ' ');
  
  os << prec << "{\n";
  for(dict::const_iterator i=begin(); i!=end(); i++)
  {
    os << pren << i->first << SPACE;
    if (const dict *d = boost::get<dict>(&i->second))
    {
      //os << *d;
      os<<"\n";
      d->write(os, indentLevel+1);
    }
    else
    {
      os << i->second << ";\n";
    }
  }
  os << prec << "}\n";
}


std::vector<std::string> dict::findKeys(const boost::regex& re) const
{
  std::vector<std::string> result;
  for (auto& pe: *this)
  {
    if (boost::regex_search(pe.first, re))
    {
      result.push_back(pe.first);
    }
  }
  return result;
}


OFDictData::dictFile::dictFile()
: className("dictionary"),
  dictVersion(2),
  OFversion(-1),
  isSequential(false),
  no_header(false)
{
}

void OFDictData::dictFile::write(const boost::filesystem::path& dictPath) const
{
  if (!exists(dictPath.parent_path())) 
  {
    boost::filesystem::create_directories(dictPath.parent_path());
  }
  
  {
    std::ofstream f(dictPath.c_str());
    if (isSequential)
      writeOpenFOAMSequentialDict(f, *this, boost::filesystem::path(dictPath).stem().string(), no_header);
    else
      writeOpenFOAMDict(f, *this, boost::filesystem::path(dictPath).stem().string());
  }
}


OFDictData::list vector3(const arma::mat& v)
{
  return vector3(v(0), v(1), v(2));
}

OFDictData::data vectorSpace(const arma::mat& v)
{
  if (v.n_elem==1)
  {
    return as_scalar(v);
  }
  else
  {
    OFDictData::list l;
    for (int i=0; i<v.n_elem; i++)
      l.push_back(v(i));
    return l;
  }
}

OFDictData::list vector3(double x, double y, double z)
{
  OFDictData::list l;
  l.push_back(x);
  l.push_back(y);
  l.push_back(z);
  return l;
}

std::ostream& operator<<(std::ostream& os, const dimensionSet& d)
{
  os << "[ ";
  for (size_t i=0; i<7; i++) 
    os << d[i] << " ";
  os << "]";
  return os;
}

std::ostream& operator<<(std::ostream& os, const dimensionedData& d)
{
  os << boost::fusion::get<0>(d) << " " 
     << boost::fusion::get<1>(d) << " " 
     << boost::fusion::get<2>(d);
  return os;
}

std::ostream& operator<<(std::ostream& os, const dict& d)
{
  d.write(os);
  return os;
}


std::ostream& operator<<(std::ostream& os, const list& l)
{
  std::string sep=" ";
  if (l.size()>9) sep="\n";
  
  os << "("+sep;
  for (list::const_iterator i=l.begin(); i!=l.end(); i++)
  {
    os<<*i<<sep;
  }
  os<<")";
  return os;
}


string toString(const data &d)
{
    std::ostringstream os;
    os << d;
    return os.str();
}


std::string toUniformField(const data& d)
{
    return "uniform "+toString(d);
}

std::string toUniformField(const arma::mat& v)
{
    return toUniformField(vectorSpace(v));
}

}

}
