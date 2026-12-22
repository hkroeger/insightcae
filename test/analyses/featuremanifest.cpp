#include "featuremanifest.h"

#include "base/exception.h"
#include "base/analysis.h"
#include "base/analysislibrary.h"
#include "base/parameterset.h"
#include "boost/thread.hpp"
#include "base/progressdisplayer.h"
#include "base/supplementedinputdata.h"
#include "base/rapidxml.h"
#include "base/filecontainer.h"
#include "base/parameter.h"
#include "base/parameters/selectablesubsetparameter.h"

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"
#include "boost/format.hpp"
#include "boost/lexical_cast.hpp"
#include "boost/optional.hpp"

#include <fstream>
#include <iostream>
#include <sstream>
#include <regex>
#include <functional>

namespace fs = boost::filesystem;

namespace insight {
namespace featuremanifest {

using analysisfeatures::Extraction;
using analysisfeatures::ExtractedFeature;
using analysisfeatures::ExtractedLeaf;




// ============================================================
// diagnostics
// ============================================================

std::string SourceLocation::str() const
{
    if (file.empty()) return std::string();
    if (line>0) return file.string()+":"+std::to_string(line)+": ";
    return file.string()+": ";
}

void Diagnostics::error(const SourceLocation& l, const std::string& msg)
{ errors.push_back(l.str()+msg); items.push_back({Item::Error, l, msg}); }
void Diagnostics::warning(const SourceLocation& l, const std::string& msg)
{ warnings.push_back(l.str()+msg); items.push_back({Item::Warning, l, msg}); }
void Diagnostics::info(const SourceLocation& l, const std::string& msg)
{ infos.push_back(l.str()+msg); items.push_back({Item::Info, l, msg}); }
void Diagnostics::error(const std::string& msg) { error(SourceLocation(), msg); }
void Diagnostics::warning(const std::string& msg) { warning(SourceLocation(), msg); }
void Diagnostics::info(const std::string& msg) { info(SourceLocation(), msg); }

void Diagnostics::append(const Diagnostics& o)
{
    items.insert(items.end(), o.items.begin(), o.items.end());
    errors.insert(errors.end(), o.errors.begin(), o.errors.end());
    warnings.insert(warnings.end(), o.warnings.begin(), o.warnings.end());
    infos.insert(infos.end(), o.infos.begin(), o.infos.end());
}

void Diagnostics::print(std::ostream& os, bool verbose) const
{
    if (verbose)
        for (const auto& i: infos) os << "info: " << i << "\n";
    for (const auto& w: warnings) os << "warning: " << w << "\n";
    for (const auto& e: errors) os << "error: " << e << "\n";
}




// ============================================================
// tokenizer
// ============================================================

std::vector<std::string> tokenize(const std::string& line, std::string* comment)
{
    std::vector<std::string> tokens;
    size_t i=0, n=line.size();
    if (comment) comment->clear();

    while (i<n)
    {
        while (i<n && isspace(line[i])) ++i;
        if (i>=n) break;

        if (line[i]=='#' && (i+1>=n || isspace(line[i+1])))
        {
            if (comment)
                *comment=boost::trim_copy(line.substr(i+1));
            break;
        }

        std::string tok;
        bool quoted=false;
        while (i<n && (quoted || !isspace(line[i])))
        {
            char c=line[i];
            if (c=='"')
            {
                quoted=!quoted;
            }
            else if (quoted && c=='\\' && i+1<n)
            {
                ++i;
                tok+=line[i];
            }
            else
            {
                tok+=c;
            }
            ++i;
        }
        if (quoted)
            throw insight::Exception("unterminated quote");
        tokens.push_back(tok);
    }
    return tokens;
}


std::string quoteIfNeeded(const std::string& s)
{
    bool need = s.empty() || s=="#";
    for (size_t i=0; i<s.size(); ++i)
    {
        char c=s[i];
        if (isspace(c) || c=='"' || c=='\\') need=true;
        // "#" followed by white space would start a comment
        if (c=='#' && i+1<s.size() && isspace(s[i+1])) need=true;
    }
    if (!need) return s;
    std::string r="\"";
    for (char c: s)
    {
        if (c=='"' || c=='\\') r+='\\';
        r+=c;
    }
    return r+"\"";
}




// ============================================================
// manifest elements
// ============================================================

std::string Condition::str() const
{
    return path+"="+boost::join(values, "|");
}


bool Ignore::matches(const std::string& path) const
{
    // glob: * matches any sequence (including /)
    std::string re;
    for (char c: pattern)
    {
        if (c=='*') re+=".*";
        else if (std::string("\\^$.|?+()[]{}").find(c)!=std::string::npos)
        { re+='\\'; re+=c; }
        else re+=c;
    }
    return std::regex_match(path, std::regex(re));
}


std::string Requirement::str() const
{
    return key+op+value;
}


std::string Expectation::str() const
{
    std::string s=resultPath+" = "+boost::lexical_cast<std::string>(value);
    if (relTol>=0) s+=" (rel. tol. "+boost::lexical_cast<std::string>(relTol)+")";
    if (absTol>=0) s+=" (abs. tol. "+boost::lexical_cast<std::string>(absTol)+")";
    return s;
}


bool Configuration::isFullRun() const
{
    return kind=="smoke" || kind=="eval" || kind=="reference";
}


const Reference* EffectiveManifest::reference(const std::string& name) const
{
    for (const auto& r: references)
        if (r.name==name) return &r;
    return nullptr;
}


boost::filesystem::path Manifest::configsFile() const
{
    auto f=file;
    return f.replace_extension(".configs");
}




namespace {

const std::set<std::string> attributeKeys = {
    "scope", "restrict", "reason", "script", "base", "tol", "abs"
};


bool parseAssignment(const std::string& tok, std::pair<std::string,std::string>& a)
{
    auto p=tok.find('=');
    if (p==std::string::npos || p==0) return false;
    a={tok.substr(0,p), tok.substr(p+1)};
    return true;
}


bool splitAttribute(const std::string& tok, std::string& key, std::string& value)
{
    auto p=tok.find('=');
    if (p==std::string::npos) return false;
    key=tok.substr(0, p);
    if (!attributeKeys.count(key)) return false;
    value=tok.substr(p+1);
    return true;
}


bool parseCondition(const std::string& tok, Condition& c)
{
    auto p=tok.find('=');
    if (p==std::string::npos || p==0) return false;
    c.path=tok.substr(0, p);
    std::vector<std::string> vals;
    std::string vs=tok.substr(p+1);
    boost::split(vals, vs, boost::is_any_of("|"));
    c.values.clear();
    for (const auto& v: vals)
        if (!v.empty()) c.values.insert(v);
    return !c.values.empty();
}


} // anonymous namespace


Manifest parseManifestText(
    const std::string& text,
    const fs::path& file,
    Diagnostics& diag )
{
    Manifest m;
    m.file=file;

    std::istringstream is(text);
    std::string l;
    int lineNo=0;
    bool haveHeader=false;

    while (std::getline(is, l))
    {
        ++lineNo;
        m.rawLines.push_back(l);
        SourceLocation loc{file, lineNo};

        std::vector<std::string> tok;
        std::string comment;
        try
        {
            tok=tokenize(l, &comment);
        }
        catch (const std::exception& e)
        {
            diag.error(loc, e.what());
            continue;
        }

        if (boost::starts_with(comment, "NEW") || boost::starts_with(comment, "STALE"))
            m.markerLines.push_back(lineNo);

        if (tok.empty()) continue;

        const std::string& d=tok[0];

        // split attributes
        std::map<std::string, std::string> attr;
        std::vector<std::string> args;
        std::set<std::string> flags;
        for (size_t i=1; i<tok.size(); ++i)
        {
            std::string k, v;
            if (splitAttribute(tok[i], k, v))
                attr[k]=v;
            else if (tok[i]=="open")
                flags.insert("open");
            else if (tok[i]=="&")
                ; // optional separator in conditions
            else
                args.push_back(tok[i]);
        }

        auto needArgs = [&](size_t n)
        {
            if (args.size()<n)
            {
                diag.error(loc, str(boost::format("directive \"%s\" needs at least %d argument(s)")%d%n));
                return false;
            }
            return true;
        };

        if (d=="analysis" || d=="abstract" || d=="extend")
        {
            if (haveHeader)
            {
                diag.error(loc, "only one of analysis/abstract/extend is allowed");
                continue;
            }
            if (!needArgs(1)) continue;
            haveHeader=true;
            m.kind = d=="analysis" ? Manifest::Analysis
                   : d=="abstract" ? Manifest::Abstract : Manifest::Fragment;
            m.name=args[0];
        }
        else if (d=="library")
        {
            if (!needArgs(1)) continue;
            m.library=args[0];
        }
        else if (d=="inherits")
        {
            if (!needArgs(1)) continue;
            m.inherits.insert(m.inherits.end(), args.begin(), args.end());
        }
        else if (d=="base")
        {
            if (!needArgs(1)) continue;
            m.base=fs::absolute(args[0], file.parent_path());
            m.baseLoc=loc;
        }
        else if (d=="alternatives")
        {
            if (!needArgs(1)) continue;
            for (const auto& a: args)
                m.alternatives.push_back(AlternativesFile{fs::absolute(a, file.parent_path()), loc});
        }
        else if (d=="seed")
        {
            if (!needArgs(1)) continue;
            m.seed=std::stoul(args[0]);
        }
        else if (d=="oracle")
        {
            if (!needArgs(1)) continue;
            if (args[0]=="off") m.oracle=false;
            else if (args[0]=="on") m.oracle=true;
            else diag.error(loc, "oracle expects \"on\" or \"off\"");
        }
        else if (d=="requires")
        {
            if (!needArgs(1)) continue;
            static const std::regex re("([a-z]+)(>=|<=|=|<|>)(.+)");
            for (const auto& a: args)
            {
                std::smatch mt;
                if (!std::regex_match(a, mt, re))
                {
                    diag.error(loc, "invalid requirement \""+a+"\" (expected e.g. ofversion>=655, exe=wine, module=fmu)");
                    continue;
                }
                Requirement r{mt[1], mt[2], mt[3], loc};
                if (r.key!="ofversion" && r.key!="exe" && r.key!="module")
                    diag.error(loc, "unknown requirement \""+r.key+"\" (known: ofversion, exe, module)");
                else if (r.key!="ofversion" && r.op!="=")
                    diag.error(loc, "requirement \""+r.key+"\" only supports \"=\"");
                else
                    m.requirements.push_back(r);
            }
        }
        else if (d=="feature" || d=="value")
        {
            if (!needArgs(2)) continue;
            Entry e;
            e.type = d=="feature" ? Entry::Feature : Entry::Value;
            e.path=args[0];
            e.values.assign(args.begin()+1, args.end());
            e.loc=loc;
            e.open=flags.count("open");
            if (attr.count("scope")) e.scope=attr["scope"];
            if (attr.count("restrict")) e.restrictReason=attr["restrict"];
            if (attr.count("reason")) e.reason=attr["reason"];
            if (e.scope!="mesh" && e.scope!="case" && e.scope!="eval")
                diag.error(loc, "invalid scope \""+e.scope+"\" (mesh, case or eval)");
            if (e.type==Entry::Value && e.open)
                diag.error(loc, "\"open\" is only allowed for features");
            if (attr.count("restrict") && e.restrictReason.empty())
                diag.error(loc, "restrict needs a reason (restrict=\"...\")");
            for (const auto& o: m.entries)
                if (o.path==e.path)
                    diag.error(loc, "path \""+e.path+"\" is already classified in line "+std::to_string(o.loc.line));
            m.entries.push_back(e);
        }
        else if (d=="ignore")
        {
            if (!needArgs(1)) continue;
            for (const auto& a: args)
            {
                Ignore ig;
                ig.pattern=a;
                ig.reason=attr["reason"];
                ig.loc=loc;
                m.ignores.push_back(ig);
            }
        }
        else if (d=="exclude" || d=="regression")
        {
            Rule r;
            r.kind = d=="exclude" ? Rule::Exclude : Rule::Regression;
            r.loc=loc;
            size_t first=0;
            if (r.kind==Rule::Regression)
            {
                if (!needArgs(2)) continue;
                r.label=args[0];
                first=1;
            }
            else
            {
                if (!needArgs(1)) continue;
                r.label=attr["reason"];
                if (r.label.empty())
                    diag.error(loc, "exclude needs a reason=\"...\"");
            }
            bool ok=true;
            for (size_t i=first; i<args.size(); ++i)
            {
                Condition c;
                if (!parseCondition(args[i], c))
                {
                    diag.error(loc, "invalid condition \""+args[i]+"\" (expected path=value[|value...])");
                    ok=false;
                }
                else
                {
                    if (r.kind==Rule::Regression && c.values.size()!=1)
                    {
                        diag.error(loc, "regression conditions need exactly one value: "+args[i]);
                        ok=false;
                    }
                    r.conditions.push_back(c);
                }
            }
            if (ok) m.rules.push_back(r);
        }
        else if (d=="interact")
        {
            if (!needArgs(2)) continue;
            Rule r;
            r.kind=Rule::Interact;
            r.paths=args;
            r.loc=loc;
            m.rules.push_back(r);
        }
        else if (d=="check")
        {
            if (!attr.count("script"))
            {
                diag.error(loc, "check needs script=<file>");
                continue;
            }
            Check c;
            c.script=fs::absolute(attr["script"], file.parent_path());
            if (attr.count("scope")) c.scope=attr["scope"];
            if (c.scope!="case" && c.scope!="eval")
                diag.error(loc, "check: scope has to be case or eval");
            c.loc=loc;
            m.checks.push_back(c);
        }
        else if (d=="smoke")
        {
            if (!needArgs(1)) continue;
            for (const auto& a: args)
            {
                std::pair<std::string,std::string> as;
                if (!parseAssignment(a, as))
                    diag.error(loc, "invalid assignment \""+a+"\" (expected path=value)");
                else
                {
                    for (auto& o: m.smokeOverrides)
                        if (o.first==as.first)
                            diag.error(loc, "smoke override of \""+as.first+"\" is given twice");
                    m.smokeOverrides.push_back(as);
                }
            }
        }
        else if (d=="reference")
        {
            if (!needArgs(1)) continue;
            Reference r;
            r.name=args[0];
            r.loc=loc;
            if (attr.count("base"))
                r.base=fs::absolute(attr["base"], file.parent_path());
            for (size_t i=1; i<args.size(); ++i)
            {
                std::pair<std::string,std::string> as;
                if (!parseAssignment(args[i], as))
                    diag.error(loc, "invalid assignment \""+args[i]+"\" (expected path=value)");
                else
                    r.assignments.push_back(as);
            }
            for (const auto& o: m.references)
                if (o.name==r.name)
                    diag.error(loc, "reference \""+r.name+"\" is defined twice");
            m.references.push_back(r);
        }
        else if (d=="expect")
        {
            if (!needArgs(3)) continue;
            Expectation x;
            x.reference=args[0];
            x.resultPath=args[1];
            x.loc=loc;
            try
            {
                x.value=std::stod(args[2]);
                if (attr.count("tol")) x.relTol=std::stod(attr["tol"]);
                if (attr.count("abs")) x.absTol=std::stod(attr["abs"]);
            }
            catch (const std::exception&)
            {
                diag.error(loc, "expect: invalid number");
                continue;
            }
            if (x.relTol<0 && x.absTol<0)
                diag.error(loc, "expect needs a tolerance: tol=<relative> and/or abs=<absolute>");
            m.expectations.push_back(x);
        }
        else
        {
            diag.error(loc, "unknown directive \""+d+"\"");
        }
    }

    if (!haveHeader)
        diag.error(SourceLocation{file, 0}, "missing analysis/abstract/extend header");
    if (m.kind!=Manifest::Abstract && m.library.empty())
        diag.error(SourceLocation{file, 0}, "missing \"library <module>\"");
    if (m.kind==Manifest::Fragment && !m.ignores.empty())
        diag.error(SourceLocation{file, 0}, "fragments (extend) must not contain ignore lines");
    if (m.kind!=Manifest::Analysis && (!m.references.empty() || !m.expectations.empty()))
        diag.error(SourceLocation{file, 0}, "reference/expect lines are only allowed in analysis manifests");
    if (m.kind==Manifest::Fragment && !m.smokeOverrides.empty())
        diag.error(SourceLocation{file, 0}, "fragments (extend) must not contain smoke lines");
    for (const auto& x: m.expectations)
    {
        bool found=false;
        for (const auto& r: m.references) if (r.name==x.reference) found=true;
        if (!found)
            diag.error(x.loc, "expect refers to the unknown reference \""+x.reference+"\"");
    }
    for (const auto& r: m.references)
    {
        bool any=false;
        for (const auto& x: m.expectations) if (x.reference==r.name) any=true;
        if (!any)
            diag.error(r.loc, "reference \""+r.name+"\" has no expect lines");
    }

    return m;
}


std::string readFile(const fs::path& file)
{
    std::ifstream f(file.string());
    if (!f)
        throw insight::Exception("could not read %s", file.string().c_str());
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}




Manifest parseManifest(const fs::path& file, Diagnostics& diag)
{
    return parseManifestText(readFile(file), fs::absolute(file), diag);
}




// ============================================================
// repository
// ============================================================

void Repository::addFile(const fs::path& file, const std::string& module, Diagnostics& diag)
{
    auto m=parseManifest(file, diag);
    m.module=module;
    manifests.push_back(m);
}


void Repository::load(const std::vector<Registration>& regs, Diagnostics& diag)
{
    registrations=regs;
    for (const auto& r: regs)
    {
        if (!fs::is_directory(r.dir))
        {
            diag.error("manifest directory "+r.dir.string()+" (module "+r.module+") does not exist");
            continue;
        }
        std::vector<fs::path> files;
        for (fs::directory_iterator i(r.dir); i!=fs::directory_iterator(); ++i)
            files.push_back(i->path());
        std::sort(files.begin(), files.end());

        for (const auto& f: files)
        {
            if (f.extension()==".features")
            {
                addFile(f, r.module, diag);
            }
            else if (f.filename()=="NOT_YET_COVERED")
            {
                std::ifstream is(f.string());
                std::string l;
                int n=0;
                while (std::getline(is, l))
                {
                    ++n;
                    auto t=tokenize(l);
                    if (t.empty()) continue;
                    NotYetCovered nyc;
                    nyc.analysis=t[0];
                    nyc.reason=boost::join(std::vector<std::string>(t.begin()+1, t.end()), " ");
                    nyc.loc=SourceLocation{fs::absolute(f), n};
                    if (nyc.reason.empty())
                        diag.error(nyc.loc, "NOT_YET_COVERED entries need a reason");
                    notYetCovered.push_back(nyc);
                }
            }
        }
    }
}


const Manifest* Repository::analysisManifest(const std::string& analysis) const
{
    for (const auto& m: manifests)
        if (m.kind==Manifest::Analysis && m.name==analysis) return &m;
    return nullptr;
}


const Manifest* Repository::abstractManifest(const std::string& name) const
{
    for (const auto& m: manifests)
        if (m.kind==Manifest::Abstract && m.name==name) return &m;
    return nullptr;
}


std::vector<const Manifest*> Repository::fragments(const std::string& analysis) const
{
    std::vector<const Manifest*> r;
    for (const auto& m: manifests)
        if (m.kind==Manifest::Fragment && m.name==analysis) r.push_back(&m);
    return r;
}


const Manifest* Repository::byFile(const fs::path& file) const
{
    auto af=fs::absolute(file);
    for (const auto& m: manifests)
        if (fs::equivalent(m.file, af)) return &m;
    return nullptr;
}




// ============================================================
// module info
// ============================================================

ModuleInfo ModuleInfo::fromLoader()
{
    ModuleInfo mi;
    mi.loadedModules.insert("toolkit");
    for (const auto& li: AnalysisLibraryLoader::analysisLibraries().libraryLoadInfo())
    {
        std::string mod = li.module.empty() ? li.library.filename().string() : li.module;
        mi.moduleConfigFile[mod]=li.configFile;
        mi.moduleLibrary[mod]=li.library;
        if (li.status==AnalysisLibraryLoader::LibraryLoadInfo::Loaded)
        {
            mi.loadedModules.insert(mod);
            // the same library may appear several times in the load info
            // (e.g. found through several module directories)
            auto& am=mi.analysesOfModule[mod];
            for (const auto& a: li.analyses)
            {
                mi.providerOfAnalysis[a]=mod;
                if (std::find(am.begin(), am.end(), a)==am.end())
                    am.push_back(a);
            }
        }
    }
    return mi;
}


bool ModuleInfo::isLoaded(const std::string& module) const
{
    return loadedModules.count(module)>0;
}


std::string ModuleInfo::findModule(const std::string& name) const
{
    if (moduleLibrary.count(name)) return name;
    auto stem=[](std::string n)
    {
        n=fs::path(n).filename().string();
        auto p=n.find(".so");
        if (p!=std::string::npos) n=n.substr(0, p);
        if (boost::starts_with(n, "lib")) n=n.substr(3);
        return n;
    };
    auto sn=stem(name);
    for (const auto& ml: moduleLibrary)
        if (stem(ml.second.string())==sn) return ml.first;
    return std::string();
}




// ============================================================
// resolution
// ============================================================

namespace {

std::unique_ptr<ParameterSet> readParameterSetFile(
    const std::string& analysis,
    const fs::path& file,
    const char* what )
{
    CurrentExceptionContext ex("reading %s %s", what, file.string().c_str());
    XMLDocument doc(file);
    auto aps=std::make_unique<AnalysisParameterSet>();
    {
        // base parameter sets contain only the deviations from the defaults:
        // don't print a warning for every missing parameter
        std::ostringstream discard;
        auto* old=std::cerr.rdbuf(discard.rdbuf());
        try
        {
            aps->readFromRootNode(*doc.rootNode);
        }
        catch (...)
        {
            std::cerr.rdbuf(old);
            throw;
        }
        std::cerr.rdbuf(old);
    }
    aps->resolveRelativePaths(file.parent_path());
    if (aps->analysisTypeName()!=analysis)
        throw insight::Exception(
            "%s %s is for analysis \"%s\", not \"%s\"",
            what, file.string().c_str(), aps->analysisTypeName().c_str(), analysis.c_str() );
    return aps;
}


std::string joinPath(const std::string& parent, const std::string& name)
{
    return parent.empty() ? name : parent+"/"+name;
}


int mergeAlternativesImpl(
    hierarchicalData::Element& base,
    const hierarchicalData::Element& alt,
    const std::string& path,
    std::set<std::string>& provided,
    std::vector<std::string>& duplicates )
{
    int n=0;
    if (auto* bsss = dynamic_cast<SelectableSubsetParameter*>(&base))
    {
        auto* asss = dynamic_cast<const SelectableSubsetParameter*>(&alt);
        if (!asss) return 0;
        const auto& key=asss->selection();
        auto keys=bsss->selectionKeys();
        if (std::find(keys.begin(), keys.end(), key)==keys.end()) return 0;
        if (key==bsss->selection())
        {
            n+=mergeAlternativesImpl(
                (*bsss)(), (*asss)(), joinPath(path, key), provided, duplicates );
        }
        else
        {
            auto p=joinPath(path, key);
            if (provided.insert(p).second)
            {
                bsss->setParametersForSelection(key, (*asss)());
                ++n;
            }
            else
            {
                // already provided by an earlier file: this file may still
                // provide alternatives nested below it, which the earlier
                // file does not select (e.g. a second blade file option)
                auto merged=bsss->getParametersForSelection(key).cloneAs<ParameterSet>();
                std::vector<std::string> nestedDuplicates;
                int m=mergeAlternativesImpl(*merged, (*asss)(), p, provided, nestedDuplicates);
                if (m>0)
                {
                    bsss->setParametersForSelection(key, *merged);
                    n+=m;
                    duplicates.insert(duplicates.end(), nestedDuplicates.begin(), nestedDuplicates.end());
                }
                else
                    duplicates.push_back(p);
            }
        }
    }
    else if (base.nChildren()>0)
    {
        // parameter sets, arrays (common elements), other compounds
        for (int i=0; i<alt.nChildren(); ++i)
        {
            auto name=alt.childElementName(i);
            int j=base.childElementIndex(name);
            if (j<0) continue;
            n+=mergeAlternativesImpl(
                base.childElementRef(j), alt.childElement(i),
                joinPath(path, name), provided, duplicates );
        }
    }
    return n;
}

}


int mergeAlternatives(
    ParameterSet& base,
    const ParameterSet& alt,
    std::set<std::string>& provided,
    std::vector<std::string>& duplicates )
{
    return mergeAlternativesImpl(base, alt, std::string(), provided, duplicates);
}


std::unique_ptr<ParameterSet> loadBaseParameters(
    const std::string& analysis,
    const fs::path& base,
    const std::vector<AlternativesFile>& alternatives,
    Diagnostics* diag )
{
    std::unique_ptr<ParameterSet> ps;
    if (base.empty())
        ps=std::make_unique<AnalysisParameterSet>(analysis);
    else
        ps=readParameterSetFile(analysis, base, "base parameter set");

    std::set<std::string> provided;
    for (const auto& af: alternatives)
    {
        if (!fs::exists(af.file))
        {
            if (diag) diag->error(af.loc, "alternatives parameter set "+af.file.string()+" does not exist");
            continue;
        }
        std::unique_ptr<ParameterSet> alt;
        try
        {
            alt=readParameterSetFile(analysis, af.file, "alternatives parameter set");
        }
        catch (const std::exception& e)
        {
            if (diag) diag->error(af.loc, e.what());
            else throw;
            continue;
        }
        std::vector<std::string> duplicates;
        int n=mergeAlternatives(*ps, *alt, provided, duplicates);
        if (diag)
        {
            for (const auto& d: duplicates)
                diag->warning(af.loc, "alternative \""+d+"\" of "+af.file.filename().string()
                              +" is already provided by an earlier file: ignored");
            if (n==0 && duplicates.empty())
                diag->warning(af.loc, af.file.filename().string()
                              +" provides no alternative: it selects the same alternatives as the base parameter set");
        }
    }
    return ps;
}


void mergeInheritedEntries(
    std::map<std::string, Entry>& entries,
    const Manifest& m )
{
    // an ignore line of a derived manifest overrides inherited entries
    // (e.g. switches of OpenFOAMAnalysis, which the derived analysis hides)
    for (const auto& ig: m.ignores)
    {
        for (auto i=entries.begin(); i!=entries.end(); )
        {
            if (ig.matches(i->first)) i=entries.erase(i);
            else ++i;
        }
    }
    for (const auto& e: m.entries)
        entries[e.path]=e; // later (derived) manifests override
}


EffectiveManifest resolve(
    const Repository& repo,
    const Manifest& m,
    const ModuleInfo& mi,
    Diagnostics& diag )
{
    EffectiveManifest em;
    em.manifest=&m;

    const Manifest* core=&m;
    if (m.kind==Manifest::Fragment)
    {
        core=repo.analysisManifest(m.name);
        if (!core)
        {
            diag.error(SourceLocation{m.file, 0}, "fragment extends \""+m.name+"\", which has no manifest");
            return em;
        }
        if (!mi.isLoaded(m.library))
        {
            diag.info(SourceLocation{m.file, 0}, "fragment skipped: module \""+m.library+"\" is not loaded");
            return em;
        }
    }
    em.analysisManifest=core;
    em.analysis=core->name;
    em.base=core->base;
    em.seed=core->seed;
    em.oracle=core->oracle && m.oracle;
    em.modules.push_back(core->library);
    if (m.kind==Manifest::Fragment && m.library!=core->library)
        em.modules.push_back(m.library);

    // inheritance chain, bases first
    std::vector<const Manifest*> chain;
    std::set<std::string> visiting;
    std::function<void(const Manifest&)> collect = [&](const Manifest& cm)
    {
        for (const auto& in: cm.inherits)
        {
            const auto* am=repo.abstractManifest(in);
            if (!am)
            {
                diag.error(SourceLocation{cm.file, 0}, "inherited manifest \""+in+"\" not found (\"abstract "+in+"\")");
                continue;
            }
            if (visiting.count(in))
            {
                diag.error(SourceLocation{cm.file, 0}, "cyclic inheritance of \""+in+"\"");
                continue;
            }
            visiting.insert(in);
            collect(*am);
            visiting.erase(in);
            if (std::find(chain.begin(), chain.end(), am)==chain.end())
                chain.push_back(am);
        }
    };
    collect(*core);
    chain.push_back(core);

    for (const auto* cm: chain)
    {
        mergeInheritedEntries(em.entries, *cm);
        for (const auto& ig: cm->ignores)
            em.ignores.push_back(&ig);
        em.rules.insert(em.rules.end(), cm->rules.begin(), cm->rules.end());
        em.checks.insert(em.checks.end(), cm->checks.begin(), cm->checks.end());
        em.requirements.insert(em.requirements.end(), cm->requirements.begin(), cm->requirements.end());
        for (const auto& o: cm->smokeOverrides) // derived manifests override
        {
            auto i=std::find_if(em.smokeOverrides.begin(), em.smokeOverrides.end(),
                                [&](const std::pair<std::string,std::string>& x) { return x.first==o.first; });
            if (i!=em.smokeOverrides.end()) i->second=o.second;
            else em.smokeOverrides.push_back(o);
        }
        em.references.insert(em.references.end(), cm->references.begin(), cm->references.end());
        em.alternatives.insert(em.alternatives.end(), cm->alternatives.begin(), cm->alternatives.end());
        em.expectations.insert(em.expectations.end(), cm->expectations.begin(), cm->expectations.end());
    }

    // fragment of another module
    if (m.kind==Manifest::Fragment)
    {
        for (const auto& e: m.entries)
        {
            auto i=em.entries.find(e.path);
            if (e.type!=Entry::Feature || i==em.entries.end() || !i->second.open)
            {
                diag.error(e.loc, "a fragment may only add values to an open feature of the extended analysis");
                continue;
            }
            for (const auto& v: e.values)
            {
                if (std::find(i->second.values.begin(), i->second.values.end(), v)==i->second.values.end())
                {
                    i->second.values.push_back(v);
                    em.fragmentValues[e.path].insert(v);
                }
                else
                    diag.warning(e.loc, "value \""+v+"\" of \""+e.path+"\" is already listed in the manifest of the analysis");
            }
        }
        for (auto r: m.rules)
        {
            r.fromFragment=true;
            em.rules.push_back(r);
        }
        em.checks.insert(em.checks.end(), m.checks.begin(), m.checks.end());
        em.requirements.insert(em.requirements.end(), m.requirements.begin(), m.requirements.end());
        em.alternatives.insert(em.alternatives.end(), m.alternatives.begin(), m.alternatives.end());
    }

    // required modules have to be loaded as well (they end up in the module
    // filter of the tests; if one is not built, the requirement skips the test)
    for (const auto& r: em.requirements)
    {
        if (r.key=="module"
            && std::find(em.modules.begin(), em.modules.end(), r.value)==em.modules.end())
            em.modules.push_back(r.value);
    }

    try
    {
        em.baseParameters=loadBaseParameters(em.analysis, em.base, em.alternatives, &diag);
        em.extraction=analysisfeatures::extractFeatures(*em.baseParameters);
        em.isOpenFOAMAnalysis = em.extraction.leaf("run/OFEname")!=nullptr;
    }
    catch (const std::exception& e)
    {
        diag.error(core->base.empty() ? SourceLocation{core->file, 0} : core->baseLoc,
                   std::string("could not create the parameter set: ")+e.what());
    }

    return em;
}




// ============================================================
// manifest checks
// ============================================================

namespace {


class Reachability
{
    const EffectiveManifest& em_;
    std::map<std::string, bool> memo_;

    std::vector<analysisfeatures::Condition> activation(const std::string& path) const
    {
        if (auto* f=em_.extraction.feature(path)) return f->activation;
        if (auto* l=em_.extraction.leaf(path)) return l->activation;
        return {};
    }

public:
    Reachability(const EffectiveManifest& em) : em_(em) {}

    /**
     * values of a manifest feature, which are available
     */
    std::set<std::string> listedValues(const std::string& path) const
    {
        std::set<std::string> r;
        auto i=em_.entries.find(path);
        if (i==em_.entries.end() || i->second.type!=Entry::Feature) return r;
        auto* ef=em_.extraction.feature(path);
        for (const auto& v: i->second.values)
            if (ef && std::find(ef->values.begin(), ef->values.end(), v)!=ef->values.end())
                r.insert(v);
        return r;
    }

    bool isFactor(const std::string& path) const
    {
        auto i=em_.entries.find(path);
        return i!=em_.entries.end() && i->second.type==Entry::Feature;
    }

    bool reachable(const std::string& path)
    {
        auto mi=memo_.find(path);
        if (mi!=memo_.end()) return mi->second;
        memo_[path]=false; // cycle guard

        bool r=true;
        for (const auto& c: activation(path))
        {
            if (isFactor(c.featurePath))
            {
                if (!reachable(c.featurePath)) { r=false; break; }
                auto lv=listedValues(c.featurePath);
                bool any=false;
                for (const auto& v: lv) if (c.values.count(v)) any=true;
                if (!any) { r=false; break; }
            }
            else
            {
                const auto& base=*em_.baseParameters;
                if (!analysisfeatures::isFeaturePathActive(base, c.featurePath)
                    || !c.values.count(analysisfeatures::currentFeatureValue(base, c.featurePath)) )
                { r=false; break; }
            }
        }
        memo_[path]=r;
        return r;
    }
};


bool isIgnored(const EffectiveManifest& em, const std::string& path, const Ignore** by=nullptr)
{
    for (const auto* ig: em.ignores)
    {
        if (ig->matches(path))
        {
            ig->used=true;
            if (by) *by=ig;
            return true;
        }
    }
    return false;
}


bool necessaryInputMissing(const hierarchicalData::Element& e)
{
    if (auto* fc=dynamic_cast<const FileContainer*>(&e))
        return !fc->isValid();
    if (e.type()=="cadgeometry")
    {
        auto s=e.plainTextRepresentation(0);
        boost::trim(s);
        return s.empty() || s=="\"\"";
    }
    return false;
}


} // anonymous namespace




namespace {
// array cardinality "#<n>", if the value is one
boost::optional<int> arrayCardinality(const std::string& v)
{
    std::smatch m;
    static const std::regex re("^#([0-9]+)$");
    if (std::regex_match(v, m, re))
        return std::stoi(m[1]);
    return boost::none;
}
}


std::vector<std::string> checkManifest(
    const EffectiveManifest& em,
    Diagnostics& diag )
{
    std::vector<std::string> unclassified;
    if (!em.baseParameters) return unclassified;

    const auto& ex=em.extraction;
    const auto& base=*em.baseParameters;
    const fs::path mf=em.manifest->file;
    Reachability reach(em);

    for (const auto* ig: em.ignores) ig->used=false;

    // entries
    for (const auto& ep: em.entries)
    {
        const auto& e=ep.second;
        if (e.type==Entry::Feature)
        {
            auto* f=ex.feature(e.path);
            if (!f)
            {
                if (ex.leaf(e.path))
                    diag.error(e.loc, "\""+e.path+"\" is not a switch: use \"value\" instead of \"feature\"");
                else
                    diag.error(e.loc, "\""+e.path+"\" does not exist (any more) in the parameters of \""+em.analysis+"\"");
                continue;
            }
            std::set<std::string> listed;
            for (const auto& v: e.values)
            {
                if (!listed.insert(v).second)
                    diag.error(e.loc, "value \""+v+"\" of \""+e.path+"\" is listed twice");
                if (std::find(f->values.begin(), f->values.end(), v)==f->values.end())
                {
                    if (e.open)
                        diag.warning(e.loc, "value \""+v+"\" of open feature \""+e.path+"\" is not available (module not loaded?): skipped");
                    else
                        diag.error(e.loc, "\""+v+"\" is not a value of \""+e.path+"\" (values: "+boost::join(f->values, " ")+")");
                }
            }
            if (!e.open && e.restrictReason.empty())
            {
                std::vector<std::string> missing;
                for (const auto& v: f->values)
                    if (!listed.count(v)) missing.push_back(v);
                if (!missing.empty())
                    diag.error(e.loc, "values of \""+e.path+"\" not listed: "+boost::join(missing, " ")
                               +" (list them, or mark the feature \"open\" or add restrict=\"<reason>\")");
            }
            if (reach.listedValues(e.path).empty())
                diag.error(e.loc, "feature \""+e.path+"\" has no available value");

            // arrays: the elements of the tested sizes have to be provided by
            // the base parameter set (added elements get default values,
            // identical elements would mostly be nonsense input)
            if (f->kind==analysisfeatures::FeatureKind::Array
                || f->kind==analysisfeatures::FeatureKind::LabeledArray)
            {
                int nMax=0;
                for (const auto& v: e.values)
                    if (auto n=arrayCardinality(v)) nMax=std::max(nMax, *n);
                if (nMax>=2)
                {
                    try
                    {
                        auto ps=base.cloneAs<ParameterSet>();
                        analysisfeatures::resolveFeaturePath(*ps, e.path, true);
                        auto nBase=arrayCardinality(
                            analysisfeatures::currentFeatureValue(*ps, e.path) );
                        if (nBase && *nBase<nMax)
                        {
                            // below an alternative, which the base does not select:
                            // has to come from an alternatives parameter set
                            std::string where =
                                analysisfeatures::isFeaturePathActive(base, e.path)
                                ? (em.base.empty() ? std::string("a base parameter set")
                                                   : em.base.filename().string())
                                : std::string("an alternatives parameter set (\"alternatives <file>.ist\","
                                              " saved with this alternative selected)");
                            diag.error(e.loc, str(boost::format(
                                "the base parameter set provides only %d element(s) of \"%s\","
                                " but #%d is tested: add meaningful elements to %s"
                                " (missing elements would get default values)")
                                % *nBase % e.path % nMax % where ) );
                        }
                    }
                    catch (const std::exception& exc)
                    {
                        diag.warning(e.loc, "cannot check the number of elements of \""
                                     +e.path+"\" in the base parameter set: "+exc.what());
                    }
                }
            }
        }
        else
        {
            if (!ex.leaf(e.path))
            {
                if (ex.feature(e.path))
                    diag.error(e.loc, "\""+e.path+"\" is a switch: use \"feature\" instead of \"value\"");
                else
                    diag.error(e.loc, "\""+e.path+"\" does not exist (any more) in the parameters of \""+em.analysis+"\"");
                continue;
            }
            for (const auto& v: e.values)
            {
                try
                {
                    auto ps=base.cloneAs<ParameterSet>();
                    analysisfeatures::applyFeatureValue(*ps, e.path, v);
                }
                catch (const std::exception& exc)
                {
                    diag.error(e.loc, "value \""+v+"\" cannot be applied to \""+e.path+"\": "+exc.what());
                }
            }
        }

        if (!reach.reachable(e.path))
            diag.warning(e.loc, "\""+e.path+"\" can never be active with the listed parent values and the base parameters");

        const Ignore* ig=nullptr;
        if (isIgnored(em, e.path, &ig) && ig->loc.file==e.loc.file)
            diag.error(e.loc, "\""+e.path+"\" is also ignored in line "+std::to_string(ig->loc.line));
    }

    // classification of all reachable features
    for (const auto& f: ex.features)
    {
        bool classified = em.entries.count(f.path)>0;
        if (isIgnored(em, f.path)) classified=true;
        if (!classified && reach.reachable(f.path))
        {
            unclassified.push_back(f.path);
            diag.error(SourceLocation{mf, 0},
                       "feature \""+f.path+"\" ("+analysisfeatures::featureKindName(f.kind)
                       +", values: "+boost::join(f.values, " ")+") is not classified:\n"
                       "    feature "+f.path+" "+boost::join(f.values, " ")+"\n"
                       "  or\n"
                       "    ignore "+f.path+" reason=\"...\"\n"
                       "  (isAnalysisFeatureManifest update adds it)" );
        }
    }
    for (const auto& l: ex.leaves) isIgnored(em, l.path);

    for (const auto* ig: em.ignores)
        if (!ig->used && ig->loc.file==mf)
            diag.warning(ig->loc, "ignore pattern \""+ig->pattern+"\" matches nothing");

    // rules
    for (const auto& r: em.rules)
    {
        if (r.kind==Rule::Interact)
        {
            for (const auto& p: r.paths)
                if (!em.entries.count(p))
                    diag.error(r.loc, "interact: \""+p+"\" is not a feature or value of this manifest");
        }
        else
        {
            for (const auto& c: r.conditions)
            {
                auto i=em.entries.find(c.path);
                if (i==em.entries.end())
                {
                    diag.error(r.loc, "\""+c.path+"\" is not a feature or value of this manifest");
                    continue;
                }
                for (const auto& v: c.values)
                    if (std::find(i->second.values.begin(), i->second.values.end(), v)==i->second.values.end())
                        diag.error(r.loc, "\""+v+"\" is not a listed value of \""+c.path+"\"");
            }
        }
    }

    // necessary inputs
    for (const auto& l: ex.leaves)
    {
        if (!l.necessary) continue;
        if (!analysisfeatures::isFeaturePathActive(base, l.path)) continue;
        auto& e=analysisfeatures::resolveFeaturePath(
            const_cast<ParameterSet&>(base), l.path, false );
        if (necessaryInputMissing(e))
            diag.error(em.base.empty() ? SourceLocation{em.analysisManifest->file, 0} : em.analysisManifest->baseLoc,
                       "necessary input \""+l.path+"\" is not set: provide a base parameter set (\"base <file>.ist\")");
    }

    for (const auto& c: em.checks)
        if (!fs::exists(c.script))
            diag.error(c.loc, "check script "+c.script.string()+" does not exist");

    for (int l: em.manifest->markerLines)
        diag.error(SourceLocation{mf, l}, "unresolved NEW/STALE marker: review the line and remove the marker");

    if (em.base.empty()==false && !fs::exists(em.base))
        diag.error(em.analysisManifest->baseLoc, "base parameter set "+em.base.string()+" does not exist");

    // smoke overrides and references: the assignments have to be applicable
    if (!em.smokeOverrides.empty())
    {
        auto ps=base.cloneAs<ParameterSet>();
        for (const auto& o: em.smokeOverrides)
        {
            try
            {
                analysisfeatures::applyFeatureValue(*ps, o.first, o.second);
            }
            catch (const std::exception& e)
            {
                diag.error(SourceLocation{mf, 0},
                           "smoke override "+o.first+"="+o.second+" cannot be applied: "+e.what());
            }
        }
    }
    for (const auto& r: em.references)
    {
        if (!r.base.empty() && !fs::exists(r.base))
        {
            diag.error(r.loc, "base parameter set "+r.base.string()+" of reference \""+r.name+"\" does not exist");
            continue;
        }
        try
        {
            auto ps = r.base.empty()
                    ? base.cloneAs<ParameterSet>()
                    : loadBaseParameters(em.analysis, r.base, em.alternatives);
            for (const auto& a: r.assignments)
                analysisfeatures::applyFeatureValue(*ps, a.first, a.second);
        }
        catch (const std::exception& e)
        {
            diag.error(r.loc, "reference \""+r.name+"\": "+e.what());
        }
    }

    return unclassified;
}




// ============================================================
// configurations
// ============================================================

std::string Configuration::assignmentString() const
{
    std::vector<std::string> a;
    for (const auto& p: assignments)
        a.push_back(quoteIfNeeded(p.first+"="+p.second));
    return boost::join(a, " ");
}


std::string Configuration::str() const
{
    std::string s="config "+id+" "+kind+" "+quoteIfNeeded(label);
    if (!assignments.empty()) s+=" "+assignmentString();
    return s;
}


std::string ConfigurationSet::text(const fs::path& manifestFile) const
{
    std::ostringstream os;
    os << "# Test configurations of analysis \"" << analysis << "\"\n"
       << "# generated from " << manifestFile.filename().string()
       << " by \"isAnalysisFeatureManifest configs --write\". Do not edit.\n"
       << "# factors: " << nFactors << ", required tuples: " << nRequiredTuples
       << ", configurations: " << configurations.size() << "\n";
    for (const auto& w: warnings)
        os << "# warning: " << w << "\n";
    os << "analysis " << quoteIfNeeded(analysis) << "\n"
       << "openfoam " << (openfoam ? "yes" : "no") << "\n"
       << "modules " << boost::join(modules, " ") << "\n";
    for (const auto& l: learned)
        os << l.str() << "\n";
    for (const auto& l: dropped)
        os << "# dropped (no longer violated): " << l.id << " " << l.tupleString() << "\n";
    for (const auto& c: configurations)
    {
        os << c.str() << "\n";
        if (!c.issue.empty())
            os << "issue " << c.id << " " << quoteIfNeeded(c.issue)
               << (c.semanticIssue ? " semantic" : " technical") << "\n";
    }
    return os.str();
}


std::string LearnedConstraint::tupleString() const
{
    std::vector<std::string> a;
    for (const auto& p: tuple)
        a.push_back(quoteIfNeeded(p.first+"="+p.second));
    return boost::join(a, " ");
}


std::string LearnedConstraint::str() const
{
    std::string s="learned "+quoteIfNeeded(id)
        +(approved ? " approved" : " NEW")
        +(semantic ? " semantic " : " technical ")
        +quoteIfNeeded(message);
    if (!tuple.empty()) s+=" "+tupleString();
    return s;
}


size_t ConfigurationSet::nNewConstraints() const
{
    size_t n=0;
    for (const auto& l: learned) if (!l.approved) ++n;
    return n;
}


const LearnedConstraint* ConfigurationSet::learnedConstraint(
    const std::string& id, const Assignments& tuple) const
{
    for (const auto& l: learned)
        if (l.id==id && l.tuple==tuple) return &l;
    return nullptr;
}


ConfigurationSet ConfigurationSet::read(const fs::path& file)
{
    ConfigurationSet cs;
    std::istringstream is(readFile(file));
    std::string l;
    while (std::getline(is, l))
    {
        auto t=tokenize(l);
        if (t.empty()) continue;
        if (t[0]=="analysis" && t.size()>1) cs.analysis=t[1];
        else if (t[0]=="openfoam" && t.size()>1) cs.openfoam = t[1]=="yes";
        else if (t[0]=="modules") cs.modules.assign(t.begin()+1, t.end());
        else if (t[0]=="learned" && t.size()>=5)
        {
            LearnedConstraint lc;
            lc.id=t[1];
            lc.approved= t[2]=="approved";
            lc.semantic= t[3]=="semantic";
            lc.message=t[4];
            for (size_t i=5; i<t.size(); ++i)
            {
                auto p=t[i].find('=');
                if (p==std::string::npos)
                    throw insight::Exception("invalid assignment \"%s\" in %s", t[i].c_str(), file.string().c_str());
                lc.tuple.push_back({t[i].substr(0,p), t[i].substr(p+1)});
            }
            cs.learned.push_back(lc);
        }
        else if (t[0]=="issue" && t.size()>=3)
        {
            for (auto& c: cs.configurations)
                if (c.id==t[1])
                {
                    c.issue=t[2];
                    c.semanticIssue= t.size()>3 && t[3]=="semantic";
                }
        }
        else if (t[0]=="config" && t.size()>=4)
        {
            Configuration c;
            c.id=t[1];
            c.kind=t[2];
            c.label=t[3];
            for (size_t i=4; i<t.size(); ++i)
            {
                auto p=t[i].find('=');
                if (p==std::string::npos)
                    throw insight::Exception("invalid assignment \"%s\" in %s", t[i].c_str(), file.string().c_str());
                c.assignments.push_back({t[i].substr(0,p), t[i].substr(p+1)});
            }
            cs.configurations.push_back(c);
        }
    }
    return cs;
}


namespace {

/**
 * configurations for the given learned constraints (excluded from the
 * positive configurations, one negative configuration each).
 * closed[k]: assignments of the negative configuration of learned[k]
 * (empty, if the constraint can not be expressed by the factors)
 */
ConfigurationSet generateCore(
    const EffectiveManifest& em,
    Diagnostics& diag,
    const std::vector<LearnedConstraint>& learned,
    std::vector<Assignments>* closed,
    std::vector<coveringarray::Factor>* factorsOut = nullptr )
{
    ConfigurationSet cs;
    cs.analysis=em.analysis;
    cs.openfoam=em.isOpenFOAMAnalysis;
    cs.modules=em.modules;
    if (!em.baseParameters) return cs;
    const bool isFragment = em.manifest->kind==Manifest::Fragment;

    const auto& ex=em.extraction;
    Reachability reach(em);

    // factors in path order (parents first)
    std::vector<coveringarray::Factor> factors;
    std::vector<const Entry*> factorEntries;
    std::map<std::string, int> factorIndex;

    for (const auto& ep: em.entries) // std::map: sorted by path
    {
        const auto& e=ep.second;
        if (e.scope=="eval") continue;
        if (!reach.reachable(e.path)) continue;

        coveringarray::Factor f;
        f.name=e.path;
        if (e.type==Entry::Feature)
        {
            auto* xf=ex.feature(e.path);
            if (!xf) continue;
            for (const auto& v: e.values)
                if (std::find(xf->values.begin(), xf->values.end(), v)!=xf->values.end())
                    f.values.push_back(v);
        }
        else
        {
            if (!ex.leaf(e.path)) continue;
            f.values=e.values;
        }
        if (f.values.empty()) continue;

        std::vector<analysisfeatures::Condition> act;
        if (auto* xf=ex.feature(e.path)) act=xf->activation;
        else if (auto* xl=ex.leaf(e.path)) act=xl->activation;

        bool ok=true;
        for (const auto& c: act)
        {
            auto pi=factorIndex.find(c.featurePath);
            if (pi==factorIndex.end()) continue; // fixed by base, reachable
            coveringarray::Factor::Condition fc;
            fc.parent=pi->second;
            const auto& pv=factors[pi->second].values;
            for (size_t k=0; k<pv.size(); ++k)
                if (c.values.count(pv[k])) fc.values.insert(k);
            if (fc.values.empty()) { ok=false; break; }
            f.conditions.push_back(fc);
        }
        if (!ok) continue;

        factorIndex[e.path]=factors.size();
        factors.push_back(f);
        factorEntries.push_back(&e);
    }

    // first listed value of each condition
    auto toTuple = [&](const std::vector<Condition>& conds, coveringarray::Tuple& t) -> bool
    {
        for (const auto& c: conds)
        {
            auto fi=factorIndex.find(c.path);
            if (fi==factorIndex.end()) return false;
            const auto& vals=factors[fi->second].values;
            int vi=-1;
            for (size_t k=0; k<vals.size(); ++k)
                if (c.values.count(vals[k])) { vi=k; break; }
            if (vi<0) return false;
            t[fi->second]=vi;
        }
        return true;
    };

    std::vector<coveringarray::Exclusion> exclusions;
    std::vector<coveringarray::Interaction> interactions;
    std::vector<bool> interactionFromFragment;
    for (const auto& r: em.rules)
    {
        if (r.kind==Rule::Exclude)
        {
            coveringarray::Exclusion x;
            bool ok=true;
            for (const auto& c: r.conditions)
            {
                auto fi=factorIndex.find(c.path);
                if (fi==factorIndex.end()) { ok=false; break; }
                std::set<int> vs;
                const auto& vals=factors[fi->second].values;
                for (size_t k=0; k<vals.size(); ++k)
                    if (c.values.count(vals[k])) vs.insert(k);
                x.conditions.push_back({fi->second, vs});
            }
            if (ok) exclusions.push_back(x);
            else cs.warnings.push_back("exclude in line "+std::to_string(r.loc.line)+" refers to a path, which is not varied in the configuration tests");
        }
        else if (r.kind==Rule::Interact)
        {
            coveringarray::Interaction ia;
            for (const auto& p: r.paths)
            {
                auto fi=factorIndex.find(p);
                if (fi!=factorIndex.end()) ia.factors.push_back(fi->second);
            }
            std::sort(ia.factors.begin(), ia.factors.end());
            if (ia.factors.size()>=2)
            {
                interactions.push_back(ia);
                interactionFromFragment.push_back(r.fromFragment);
            }
        }
    }

    // learned constraints (input data validation of the analysis)
    std::vector<int> learnedValid(learned.size(), 0);
    std::vector<coveringarray::Tuple> learnedTuples(learned.size());
    for (size_t k=0; k<learned.size(); ++k)
    {
        const auto& l=learned[k];
        coveringarray::Exclusion x;
        coveringarray::Tuple t;
        bool ok=!l.tuple.empty();
        for (const auto& a: l.tuple)
        {
            auto fi=factorIndex.find(a.first);
            if (fi==factorIndex.end()) { ok=false; break; }
            const auto& vals=factors[fi->second].values;
            std::vector<std::string> alts;
            boost::split(alts, a.second, boost::is_any_of("|"));
            std::set<int> vs;
            for (const auto& v: alts)
            {
                auto vi=std::find(vals.begin(), vals.end(), v);
                if (vi!=vals.end()) vs.insert(int(vi-vals.begin()));
            }
            if (vs.empty()) { ok=false; break; }
            x.conditions.push_back({fi->second, vs});
            t[fi->second]=*vs.begin();
        }
        if (!ok)
        {
            cs.warnings.push_back("learned constraint "+l.id+" ("+l.tupleString()
                                  +") refers to values, which are not varied");
            continue;
        }
        exclusions.push_back(x);
        learnedValid[k]=1;
        learnedTuples[k]=t;
    }

    // fragments: only the tuples with a value added by the fragment
    // (all other pairs are covered by the configurations of the analysis)
    // and the higher-order combinations of the fragment's interact rules
    coveringarray::TupleFilter filter;
    if (isFragment)
    {
        auto containsFragmentValue = [&](const coveringarray::Tuple& t)
        {
            for (const auto& e: t)
            {
                auto i=em.fragmentValues.find(factors[e.first].name);
                if (i!=em.fragmentValues.end() && i->second.count(factors[e.first].values[e.second]))
                    return true;
            }
            return false;
        };
        filter = containsFragmentValue;
        for (size_t k=0; k<interactions.size(); ++k)
        {
            if (interactionFromFragment[k])
            {
                interactions[k].filter = [containsFragmentValue](const coveringarray::Tuple& t)
                {
                    return t.size()>2 || containsFragmentValue(t);
                };
            }
        }
    }

    auto res=coveringarray::generate(factors, exclusions, interactions, em.seed, 64, filter);
    cs.nFactors=factors.size();
    cs.nRequiredTuples=res.nRequiredTuples;

    for (const auto& t: res.uncoverable)
    {
        std::vector<std::string> a;
        for (const auto& e: t)
            a.push_back(factors[e.first].name+"="+factors[e.first].values[e.second]);
        cs.warnings.push_back("combination cannot be covered (constraints): "+boost::join(a, " "));
    }

    auto assignmentsOf = [&](const std::map<int,int>& vals)
    {
        std::vector<std::pair<std::string,std::string> > a;
        for (const auto& e: vals) // factor index order = path order
            a.push_back({factors[e.first].name, factors[e.first].values[e.second]});
        return a;
    };

    int n=0;
    for (const auto& c: res.configurations)
    {
        Configuration cfg;
        cfg.id=str(boost::format("cfg%02d")%(++n));
        cfg.kind="positive";
        std::map<int,int> vals;
        for (size_t f=0; f<c.size(); ++f)
            if (c[f]>=0) vals[f]=c[f];
        cfg.assignments=assignmentsOf(vals);
        cs.configurations.push_back(cfg);
    }

    n=0;
    for (const auto& r: em.rules)
    {
        if (r.kind!=Rule::Exclude || r.fromFragment!=isFragment) continue;
        coveringarray::Tuple t;
        if (!toTuple(r.conditions, t)) continue;
        if (!coveringarray::closeActivation(factors, t))
        {
            cs.warnings.push_back("exclude in line "+std::to_string(r.loc.line)+" can never be active");
            continue;
        }
        Configuration cfg;
        cfg.id=str(boost::format("neg%02d")%(++n));
        cfg.kind="negative";
        cfg.label=r.label;
        cfg.assignments=assignmentsOf(t);
        cs.configurations.push_back(cfg);
    }

    if (closed) closed->assign(learned.size(), Assignments());
    n=0;
    for (size_t k=0; k<learned.size(); ++k)
    {
        if (!learnedValid[k]) continue;
        auto t=learnedTuples[k];
        if (!coveringarray::closeActivation(factors, t))
        {
            cs.warnings.push_back("learned constraint "+learned[k].id+" ("+learned[k].tupleString()
                                  +") can never be active");
            continue;
        }
        Configuration cfg;
        cfg.id=str(boost::format("vio%02d")%(++n));
        cfg.kind="negative";
        cfg.label=learned[k].message;
        cfg.issue=learned[k].id;
        cfg.semanticIssue=learned[k].semantic;
        cfg.assignments=assignmentsOf(t);
        if (closed) (*closed)[k]=cfg.assignments;
        cs.configurations.push_back(cfg);
    }

    n=0;
    for (const auto& r: em.rules)
    {
        if (r.kind!=Rule::Regression || r.fromFragment!=isFragment) continue;
        coveringarray::Tuple t;
        if (!toTuple(r.conditions, t))
        {
            cs.warnings.push_back("regression \""+r.label+"\" refers to a path, which is not varied in the configuration tests");
            continue;
        }
        if (!coveringarray::closeActivation(factors, t))
        {
            cs.warnings.push_back("regression \""+r.label+"\" is inconsistent (parent selections)");
            continue;
        }
        Configuration cfg;
        cfg.id=str(boost::format("reg%02d")%(++n));
        cfg.kind="regression";
        cfg.label=r.label;
        cfg.assignments=assignmentsOf(t);
        cs.configurations.push_back(cfg);
    }

    // ---------- full runs (Layer 3 and 4) ----------

    int nSmoke=0;
    auto addSmoke = [&](const std::string& label, const Assignments& a)
    {
        for (const auto& c: cs.configurations)
            if (c.kind=="smoke" && c.assignments==a) return; // duplicate
        Configuration cfg;
        cfg.id=str(boost::format("smk%02d")%(++nSmoke));
        cfg.kind="smoke";
        cfg.label=label;
        cfg.assignments=a;
        cs.configurations.push_back(cfg);
    };

    if (isFragment)
    {
        // one full run per value added by the fragment
        for (const auto& fv: em.fragmentValues)
        {
            auto fi=factorIndex.find(fv.first);
            if (fi==factorIndex.end()) continue;
            for (const auto& v: fv.second)
            {
                const auto& vals=factors[fi->second].values;
                auto vi=std::find(vals.begin(), vals.end(), v);
                if (vi==vals.end()) continue;
                coveringarray::Tuple t{ {fi->second, int(vi-vals.begin())} };
                if (!coveringarray::closeActivation(factors, t)) continue;
                addSmoke(fv.first+"="+v, assignmentsOf(t));
            }
        }
    }
    else
    {
        // the analysis as configured by the base parameter set
        addSmoke("default", {});

        // "all on": all bools true, all arrays at their largest listed size,
        // selections as in the base (if listed)
        {
            const auto& base=*em.baseParameters;
            auto allOnValue = [&](int f) -> int
            {
                const auto& vals=factors[f].values;
                auto* xf=ex.feature(factors[f].name);
                if (xf && xf->kind==analysisfeatures::FeatureKind::Bool)
                {
                    auto i=std::find(vals.begin(), vals.end(), "true");
                    if (i!=vals.end()) return i-vals.begin();
                }
                else if (xf && (xf->kind==analysisfeatures::FeatureKind::Array
                                || xf->kind==analysisfeatures::FeatureKind::LabeledArray))
                {
                    int best=0, bestN=-1;
                    for (size_t k=0; k<vals.size(); ++k)
                    {
                        int n=-1;
                        try { n=std::stoi(vals[k].substr(1)); } catch (...) {}
                        if (n>bestN) { bestN=n; best=k; }
                    }
                    return best;
                }
                // selections, values: keep the base value, if listed
                try
                {
                    if (analysisfeatures::isFeaturePathActive(base, factors[f].name))
                    {
                        auto cv=analysisfeatures::currentFeatureValue(base, factors[f].name);
                        auto i=std::find(vals.begin(), vals.end(), cv);
                        if (i!=vals.end()) return i-vals.begin();
                    }
                }
                catch (...) {}
                return 0;
            };

            coveringarray::Configuration c(factors.size(), -1);
            std::vector<int> forced(factors.size(), -1); // value forced by exclusion resolution
            auto propagate = [&]()
            {
                for (size_t f=0; f<factors.size(); ++f)
                {
                    c[f]=-1;
                    if (coveringarray::isActive(factors, c, f))
                        c[f] = forced[f]>=0 ? forced[f] : allOnValue(f);
                }
            };
            auto violated = [&]() -> const coveringarray::Exclusion*
            {
                for (const auto& x: exclusions)
                {
                    bool all=true;
                    for (const auto& xc: x.conditions)
                        if (c[xc.first]<0 || !xc.second.count(c[xc.first])) { all=false; break; }
                    if (all) return &x;
                }
                return nullptr;
            };

            propagate();
            bool modified=false;
            for (int iter=0; iter<100; ++iter)
            {
                auto* x=violated();
                if (!x) break;
                modified=true;
                // change the last factor of the exclusion to a value outside of it
                const auto& xc=x->conditions.back();
                int nv=-1;
                for (size_t k=0; k<factors[xc.first].values.size(); ++k)
                    if (!xc.second.count(k)) { nv=k; break; }
                if (nv<0) break;
                forced[xc.first]=nv;
                propagate();
            }
            if (violated())
                cs.warnings.push_back("no \"all on\" smoke configuration: the exclusions cannot be resolved");
            else
            {
                if (modified)
                    cs.warnings.push_back("\"all on\" smoke configuration: values were changed to avoid excluded combinations");
                std::map<int,int> vals;
                for (size_t f=0; f<c.size(); ++f)
                    if (c[f]>=0) vals[f]=c[f];
                // only the deviations from the base
                Assignments a;
                for (const auto& as: assignmentsOf(vals))
                {
                    bool same=false;
                    try
                    {
                        if (analysisfeatures::isFeaturePathActive(base, as.first))
                            same = analysisfeatures::currentFeatureValue(base, as.first)==as.second;
                    }
                    catch (...) {}
                    if (!same) a.push_back(as);
                }
                addSmoke("all on", a);
            }
        }

        // regressions as full runs
        for (const auto& cfg: std::vector<Configuration>(cs.configurations))
            if (cfg.kind=="regression")
                addSmoke("regression: "+cfg.label, cfg.assignments);

        // evaluation features: pairwise, evaluated on the case of smk01
        {
            const auto& base=*em.baseParameters;
            std::vector<coveringarray::Factor> evf;
            std::map<std::string,int> evIndex;
            for (const auto& ep: em.entries)
            {
                const auto& e=ep.second;
                if (e.scope!="eval") continue;
                coveringarray::Factor f;
                f.name=e.path;
                if (e.type==Entry::Feature)
                {
                    auto* xf=ex.feature(e.path);
                    if (!xf) continue;
                    for (const auto& v: e.values)
                        if (std::find(xf->values.begin(), xf->values.end(), v)!=xf->values.end())
                            f.values.push_back(v);
                }
                else
                {
                    if (!ex.leaf(e.path)) continue;
                    f.values=e.values;
                }
                if (f.values.empty()) continue;

                std::vector<analysisfeatures::Condition> act;
                if (auto* xf=ex.feature(e.path)) act=xf->activation;
                else if (auto* xl=ex.leaf(e.path)) act=xl->activation;
                bool ok=true;
                for (const auto& ac: act)
                {
                    auto pi=evIndex.find(ac.featurePath);
                    if (pi!=evIndex.end())
                    {
                        coveringarray::Factor::Condition fc;
                        fc.parent=pi->second;
                        for (size_t k=0; k<evf[pi->second].values.size(); ++k)
                            if (ac.values.count(evf[pi->second].values[k])) fc.values.insert(k);
                        if (fc.values.empty()) { ok=false; break; }
                        f.conditions.push_back(fc);
                    }
                    else
                    {
                        // parent is fixed by the case of smk01 (= base)
                        if (!analysisfeatures::isFeaturePathActive(base, ac.featurePath)
                            || !ac.values.count(analysisfeatures::currentFeatureValue(base, ac.featurePath)))
                        { ok=false; break; }
                    }
                }
                if (!ok) continue;
                evIndex[e.path]=evf.size();
                evf.push_back(f);
            }

            if (!evf.empty())
            {
                auto er=coveringarray::generate(evf, {}, {}, em.seed);
                int ne=0;
                for (const auto& c: er.configurations)
                {
                    Configuration cfg;
                    cfg.id=str(boost::format("evl%02d")%(++ne));
                    cfg.kind="eval";
                    for (size_t f=0; f<c.size(); ++f)
                        if (c[f]>=0)
                            cfg.assignments.push_back({evf[f].name, evf[f].values[c[f]]});
                    cs.configurations.push_back(cfg);
                }
            }
        }

        // references
        int nr=0;
        for (const auto& r: em.references)
        {
            Configuration cfg;
            cfg.id=str(boost::format("ref%02d")%(++nr));
            cfg.kind="reference";
            cfg.label=r.name;
            cfg.assignments=r.assignments;
            cs.configurations.push_back(cfg);
        }
    }

    for (const auto& w: cs.warnings)
        diag.warning(SourceLocation{em.manifest->file, 0}, w);

    if (factorsOut) *factorsOut=factors;
    return cs;
}


std::string assignmentKey(const Assignments& a)
{
    std::string k;
    for (const auto& p: a) k+=p.first+"="+p.second+"\n";
    return k;
}


bool related(const std::string& path, const std::string& blamed)
{
    return path==blamed
           || boost::starts_with(blamed, path+"/")
           || boost::starts_with(path, blamed+"/");
}


/**
 * a contains the (learned) tuple, whose values may be alternatives "v1|v2"
 */
bool contains(const Assignments& a, const Assignments& tuple)
{
    for (const auto& p: tuple)
    {
        std::vector<std::string> alts;
        boost::split(alts, p.second, boost::is_any_of("|"));
        bool found=false;
        for (const auto& x: a)
            if (x.first==p.first && std::find(alts.begin(), alts.end(), x.second)!=alts.end())
                found=true;
        if (!found) return false;
    }
    return true;
}


/**
 * smallest sub-combination of a rejected configuration, which is still
 * rejected with the same constraint id (starting with the blamed paths)
 */
Assignments deriveTuple(
    const Assignments& cfg,
    const OracleVerdict& v,
    const Oracle& oracle )
{
    auto sameRejection=[&](const Assignments& a)
    {
        auto w=oracle(a);
        return w.violates(v.id);
    };

    Assignments start=cfg;
    if (!v.blame.empty())
    {
        Assignments k;
        for (const auto& a: cfg)
            for (const auto& b: v.blame)
                if (related(a.first, b)) { k.push_back(a); break; }
        if (k.size()<cfg.size() && sameRejection(k))
            start=k;
    }

    // shrink: drop assignments (last first) as long as the rejection persists
    Assignments t=start;
    for (int i=int(t.size())-1; i>=0; --i)
    {
        Assignments u=t;
        u.erase(u.begin()+i);
        if (sameRejection(u)) t=u;
    }
    return t;
}


/**
 * The tuple from deriveTuple is minimal relative to the base parameters:
 * a factor, whose base value contributes to the violation, is missing.
 * For each other factor: if one of its values lifts the violation,
 * the factor is added with the values, which keep it.
 */
Assignments generalizeTuple(
    Assignments t,
    const std::string& id,
    const std::vector<coveringarray::Factor>& factors,
    const Oracle& oracle )
{
    auto sameRejection=[&](const Assignments& a)
    {
        auto w=oracle(a);
        return w.violates(id);
    };
    Assignments added;
    for (const auto& f: factors)
    {
        bool inTuple=false;
        for (const auto& a: t) if (a.first==f.name) inTuple=true;
        if (inTuple || f.values.size()<2) continue;
        std::vector<std::string> keep;
        for (const auto& v: f.values)
        {
            auto u=t;
            u.push_back({f.name, v});
            if (sameRejection(u)) keep.push_back(v);
        }
        if (!keep.empty() && keep.size()<f.values.size())
            added.push_back({f.name, boost::join(keep, "|")});
    }
    t.insert(t.end(), added.begin(), added.end());
    std::sort(t.begin(), t.end());
    return t;
}

} // anonymous namespace




ConfigurationSet generateConfigurations(
    const EffectiveManifest& em,
    Diagnostics& diag,
    const GenerationOptions& opts )
{
    if (!opts.oracle)
    {
        auto cs=generateCore(em, diag, opts.previous, nullptr);
        cs.learned=opts.previous;
        return cs;
    }
    const auto& oracle=*opts.oracle;
    SourceLocation loc{em.manifest->file, 0};

    auto isApproved=[&](const LearnedConstraint& l)
    {
        for (const auto& p: opts.previous)
            if (p.sameAs(l)) return p.approved;
        return false;
    };

    std::vector<LearnedConstraint> learned=opts.previous;
    std::vector<bool> verified(learned.size(), false);
    std::vector<LearnedConstraint> dropped;

    for (int round=0; round<opts.maxRounds; ++round)
    {
        Diagnostics dr;
        std::vector<Assignments> closed;
        std::vector<coveringarray::Factor> factors;
        auto cs=generateCore(em, dr, learned, &closed, &factors);

        // 1. the learned constraints must (still) be violated by their negative configuration
        bool changed=false;
        std::vector<LearnedConstraint> keep;
        std::vector<bool> keepVerified;
        for (size_t k=0; k<learned.size(); ++k)
        {
            if (!verified[k])
            {
                OracleVerdict v;
                if (!closed[k].empty()) v=oracle(closed[k]);
                if (closed[k].empty() || !v.violates(learned[k].id))
                {
                    dropped.push_back(learned[k]);
                    changed=true;
                    continue;
                }
                if (v.id==learned[k].id)
                {
                    learned[k].message=v.message;
                    learned[k].semantic=v.semantic;
                }
            }
            keep.push_back(learned[k]);
            keepVerified.push_back(true);
        }
        learned=keep;
        verified=keepVerified;
        if (changed) continue;

        // 2. positive configurations: learn the rejected combinations
        std::vector<std::string> failures, rejectedOthers;
        std::map<std::string, std::string> failureByAssignments;
        std::vector<LearnedConstraint> added;
        bool baseInvalid=false;
        for (const auto& c: cs.configurations)
        {
            if (c.kind=="negative" || c.kind=="eval") continue;
            auto v=oracle(c.assignments);
            if (v.result==OracleVerdict::Failed)
            {
                failures.push_back(c.id+" ("+c.assignmentString()+"): "+v.error);
                failureByAssignments[c.assignmentString()]=v.error;
            }
            else if (v.result==OracleVerdict::Rejected)
            {
                if (c.kind!="positive")
                {
                    rejectedOthers.push_back(c.kind+" configuration "+c.id+" ("+c.assignmentString()
                                             +") violates constraint "+v.id+": "+v.message);
                    continue;
                }
                bool explained=false;
                for (const auto& a: added)
                    if (a.id==v.id && contains(c.assignments, a.tuple)) explained=true;
                if (explained) continue;

                LearnedConstraint l;
                l.id=v.id;
                l.message=v.message;
                l.semantic=v.semantic;
                l.tuple=deriveTuple(c.assignments, v, oracle);
                if (l.tuple.empty())
                {
                    diag.error(loc, "the base parameter set violates constraint "+v.id+": "+v.message);
                    baseInvalid=true;
                    break;
                }
                l.tuple=generalizeTuple(l.tuple, v.id, factors, oracle);
                bool known=false;
                for (const auto& o: learned) if (o.sameAs(l)) known=true;
                for (const auto& o: added) if (o.sameAs(l)) known=true;
                if (known)
                {
                    diag.error(loc, "configuration "+c.id+" is rejected by constraint "+v.id
                               +", although the learned combination is excluded");
                    continue;
                }
                l.approved=isApproved(l);
                added.push_back(l);
            }
        }

        if (!added.empty() && !baseInvalid)
        {
            for (const auto& a: added)
            {
                learned.push_back(a);
                verified.push_back(true); // derived by the oracle
            }
            continue;
        }

        // final round
        cs=generateCore(em, diag, learned, nullptr);
        cs.learned=learned;
        cs.dropped=dropped;
        cs.inputDataFailures=failureByAssignments;
        for (const auto& d: dropped)
            diag.warning(loc, "learned constraint "+d.id+" ("+d.tupleString()
                              +") is no longer violated and was dropped");
        for (const auto& f: failures)
            diag.error(loc, "input data computation failed for configuration "+f);
        for (const auto& r: rejectedOthers)
            diag.error(loc, r);
        return cs;
    }

    diag.error(loc, "the learning of constraints did not converge in "
                    +std::to_string(opts.maxRounds)+" rounds");
    auto cs=generateCore(em, diag, learned, nullptr);
    cs.learned=learned;
    cs.dropped=dropped;
    return cs;
}




std::unique_ptr<ParameterSet> configurationParameters(
    const EffectiveManifest& em,
    const Configuration& cfg,
    const std::string& ofe )
{
    const Reference* ref=nullptr;
    if (cfg.kind=="reference")
    {
        ref=em.reference(cfg.label);
        if (!ref)
            throw insight::Exception("reference \"%s\" is not defined in the manifest", cfg.label.c_str());
    }

    auto params = (ref && !ref->base.empty())
                  ? loadBaseParameters(em.analysis, ref->base, em.alternatives)
                  : em.baseParameters->cloneAs<ParameterSet>();

    std::set<std::string> assigned;
    if (cfg.kind=="smoke" || cfg.kind=="eval")
    {
        // shorten the run (e.g. run/limitTimeSteps)
        for (const auto& o: em.smokeOverrides)
            analysisfeatures::applyFeatureValue(*params, o.first, o.second);
    }
    for (const auto& a: cfg.assignments)
    {
        analysisfeatures::applyFeatureValue(*params, a.first, a.second);
        assigned.insert(a.first);
    }
    if (em.isOpenFOAMAnalysis)
    {
        if (!ofe.empty())
            params->setString("run/OFEname", ofe);
        if (params->hasPath("run/preprocessonly"))
            params->setBool("run/preprocessonly", !cfg.isFullRun());
        if (!assigned.count("run/np") && params->hasPath("run/np") && params->getInt("run/np")<1)
            params->setInt("run/np", 1);
    }
    return params;
}




namespace {

class SilentProgressDisplayer : public ProgressDisplayer
{
public:
    void setActionProgressValue(const std::string&, double) override {}
    void setMessageText(const std::string&, const std::string&) override {}
    void finishActionProgress(const std::string&) override {}
    void reset() override {}
    void update(const ProgressState&) override {}
    void logMessage(const std::string&) override {}
};


void firstViolation(const InputDataIssueList& vs, OracleVerdict& v)
{
    const InputDataIssue* first=nullptr;
    for (const auto& i: vs)
    {
        if (!first || i.id<first->id) first=&i;
        v.violated.insert(i.id);
    }
    if (first)
    {
        v.result=OracleVerdict::Rejected;
        v.id=first->id;
        v.message=first->message;
        v.blame=first->blame;
        v.semantic=first->semantic;
    }
}

}


OracleVerdict checkInputData(
    const EffectiveManifest& em,
    const Configuration& cfg,
    const std::string& ofe,
    double timeoutSeconds )
{
    OracleVerdict v;

    std::unique_ptr<ParameterSet> params;
    try
    {
        params=configurationParameters(em, cfg, ofe);
    }
    catch (const std::exception& e)
    {
        v.result=OracleVerdict::Failed;
        v.error=std::string("the assignments could not be applied: ")+e.what();
        return v;
    }

    auto dir=fs::temp_directory_path()/fs::unique_path("isafm-oracle-%%%%%%%%");
    fs::create_directories(dir);

    // declaration order: the progress objects have to outlive the input data
    SilentProgressDisplayer pd;
    auto ap=pd.forkNewAction(1, "input data");
    std::shared_ptr<supplementedInputDataBase> sid;
    try
    {
        sid = Analysis::supplementedInputDatas()(
            em.analysis, ParameterSetInput(*params), dir, *ap );
    }
    catch (const ConstraintViolation& cv)
    {
        firstViolation(cv.violations(), v);
    }
    catch (const std::exception& e)
    {
        v.result=OracleVerdict::Failed;
        v.error=e.what();
    }
    catch (...)
    {
        v.result=OracleVerdict::Failed;
        v.error="(unknown exception)";
    }

    if (sid)
    {
        boost::thread t([&sid]() { sid->computeAll(); });
        if (timeoutSeconds>0
            && !t.try_join_for(boost::chrono::milliseconds(int64_t(timeoutSeconds*1000.))))
        {
            sid->cancelDeferredComputations();
            t.join();
            v.timedOut=true;
        }
        else if (timeoutSeconds<=0)
            t.join();

        firstViolation(sid->constraintViolations(), v);
        if (v.result==OracleVerdict::Accepted && !v.timedOut)
        {
            for (const auto& e: sid->rootErrors())
            {
                v.result=OracleVerdict::Failed;
                if (!v.error.empty()) v.error+="; ";
                v.error+=e.first+": "+describeException(e.second);
            }
        }
        sid.reset();
    }

    boost::system::error_code ec;
    fs::remove_all(dir, ec);
    return v;
}


Oracle inputDataOracle(
    const EffectiveManifest& em,
    const std::string& ofe,
    double timeoutSeconds )
{
    auto cache=std::make_shared<std::map<std::string, OracleVerdict> >();
    const EffectiveManifest* emp=&em;
    return [emp, ofe, timeoutSeconds, cache](const Assignments& a)
    {
        auto k=assignmentKey(a);
        auto i=cache->find(k);
        if (i!=cache->end()) return i->second;
        Configuration c;
        c.kind="positive";
        c.assignments=a;
        auto v=checkInputData(*emp, c, ofe, timeoutSeconds);
        (*cache)[k]=v;
        return v;
    };
}


int acceptConstraints(const fs::path& configsFile, const std::set<std::string>& ids)
{
    std::istringstream is(readFile(configsFile));
    std::ostringstream os;
    std::string l;
    int n=0;
    while (std::getline(is, l))
    {
        auto t=tokenize(l);
        if (t.size()>=3 && t[0]=="learned" && t[2]=="NEW" && (ids.empty() || ids.count(t[1])))
        {
            auto p=l.find(" NEW ");
            if (p!=std::string::npos)
            {
                l.replace(p, 5, " approved ");
                ++n;
            }
        }
        os << l << "\n";
    }
    std::ofstream f(configsFile.string());
    f << os.str();
    return n;
}


std::vector<LearnedConstraint> previousLearnedConstraints(const Manifest& m)
{
    auto cf=m.configsFile();
    if (!fs::exists(cf)) return {};
    try
    {
        return ConfigurationSet::read(cf).learned;
    }
    catch (...)
    {
        return {};
    }
}




// ============================================================
// serialization of directives
// ============================================================

std::string attributeToken(const std::string& key, const std::string& value)
{
    auto q=quoteIfNeeded(value);
    if (q==value) return key+"="+value;
    return key+"="+q;
}


namespace {

std::string relativeFileName(const fs::path& f, const fs::path& dir)
{
    if (dir.empty()) return f.string();
    auto r=f.lexically_normal().lexically_relative(fs::absolute(dir).lexically_normal());
    return r.empty() ? f.string() : r.string();
}

// shortest representation, which reads back to the same value
std::string numberString(double v)
{
    for (int prec=6; prec<=17; ++prec)
    {
        std::ostringstream os;
        os.precision(prec);
        os << v;
        if (std::stod(os.str())==v) return os.str();
    }
    return boost::lexical_cast<std::string>(v);
}

std::string assignmentTokens(const Assignments& a)
{
    std::vector<std::string> t;
    for (const auto& p: a) t.push_back(quoteIfNeeded(p.first+"="+p.second));
    return boost::join(t, " ");
}

} // anonymous namespace


std::string entryLine(const Entry& e)
{
    std::vector<std::string> t;
    t.push_back(e.type==Entry::Feature ? "feature" : "value  ");
    t.push_back(e.path);
    for (const auto& v: e.values) t.push_back(quoteIfNeeded(v));
    if (e.open) t.push_back("open");
    if (!e.restrictReason.empty()) t.push_back(attributeToken("restrict", e.restrictReason));
    if (e.scope!="case") t.push_back(attributeToken("scope", e.scope));
    if (!e.reason.empty()) t.push_back(attributeToken("reason", e.reason));
    return boost::join(t, " ");
}


std::string ignoreLine(const std::vector<std::string>& patterns, const std::string& reason)
{
    std::vector<std::string> t{"ignore "};
    for (const auto& p: patterns) t.push_back(quoteIfNeeded(p));
    if (!reason.empty()) t.push_back(attributeToken("reason", reason));
    return boost::join(t, " ");
}


std::string ruleLine(const Rule& r)
{
    std::vector<std::string> t;
    if (r.kind==Rule::Interact)
    {
        t.push_back("interact");
        for (const auto& p: r.paths) t.push_back(quoteIfNeeded(p));
    }
    else
    {
        t.push_back(r.kind==Rule::Exclude ? "exclude " : "regression");
        if (r.kind==Rule::Regression) t.push_back(quoteIfNeeded(r.label));
        for (const auto& c: r.conditions) t.push_back(quoteIfNeeded(c.str()));
        if (r.kind==Rule::Exclude) t.push_back(attributeToken("reason", r.label));
    }
    return boost::join(t, " ");
}


std::string requirementsLine(const std::vector<Requirement>& reqs)
{
    std::vector<std::string> t{"requires"};
    for (const auto& r: reqs) t.push_back(quoteIfNeeded(r.str()));
    return boost::join(t, " ");
}


std::string smokeLine(const Assignments& a)
{
    return "smoke   "+assignmentTokens(a);
}


std::string referenceLine(const Reference& r, const fs::path& manifestDir)
{
    std::string s="reference "+quoteIfNeeded(r.name);
    if (!r.base.empty()) s+=" "+attributeToken("base", relativeFileName(r.base, manifestDir));
    if (!r.assignments.empty()) s+=" "+assignmentTokens(r.assignments);
    return s;
}


std::string expectLine(const Expectation& x)
{
    std::string s="expect    "+quoteIfNeeded(x.reference)+" "+quoteIfNeeded(x.resultPath)
                  +" "+numberString(x.value);
    if (x.relTol>=0) s+=" tol="+numberString(x.relTol);
    if (x.absTol>=0) s+=" abs="+numberString(x.absTol);
    return s;
}


std::string checkLine(const Check& c, const fs::path& manifestDir)
{
    std::string s="check "+attributeToken("script", relativeFileName(c.script, manifestDir));
    if (c.scope!="case") s+=" "+attributeToken("scope", c.scope);
    return s;
}




// ============================================================
// line based editing
// ============================================================

ManifestText::ManifestText(const std::string& text)
{
    std::istringstream is(text);
    std::string l;
    while (std::getline(is, l)) lines.push_back(l);
}


std::string ManifestText::text() const
{
    return boost::join(lines, "\n")+"\n";
}


void ManifestText::splitComment(const std::string& line, std::string& directive, std::string& comment)
{
    // same rules as tokenize: "#" at the start of a token, followed by
    // white space or the line end, outside quotes
    bool quoted=false, tokenStart=true;
    size_t n=line.size();
    for (size_t i=0; i<n; ++i)
    {
        char c=line[i];
        if (quoted)
        {
            if (c=='\\') ++i;
            else if (c=='"') quoted=false;
            continue;
        }
        if (isspace(c)) { tokenStart=true; continue; }
        if (c=='#' && tokenStart && (i+1>=n || isspace(line[i+1])))
        {
            directive=boost::trim_right_copy(line.substr(0, i));
            comment=boost::trim_copy(line.substr(i+1));
            return;
        }
        if (c=='"') quoted=true;
        tokenStart=false;
    }
    directive=boost::trim_right_copy(line);
    comment.clear();
}


bool ManifestText::isMarkerComment(const std::string& comment)
{
    return boost::starts_with(comment, "NEW") || boost::starts_with(comment, "STALE")
           || comment.find("# STALE")!=std::string::npos;
}


std::string ManifestText::withoutMarkers(const std::string& comment)
{
    std::string c=comment;
    boost::replace_all(c, "# STALE", "");
    boost::trim(c);
    for (const std::string m: {"NEW", "STALE"})
    {
        if (boost::starts_with(c, m)
            && (c.size()==m.size() || isspace(c[m.size()])))
        {
            c=boost::trim_copy(c.substr(m.size()));
        }
    }
    return c;
}


ManifestText::Section ManifestText::sectionOf(const std::string& d)
{
    static const std::map<std::string, Section> s = {
        {"analysis", Header}, {"abstract", Header}, {"extend", Header},
        {"library", Header}, {"inherits", Header}, {"base", Header},
        {"alternatives", Header}, {"requires", Header}, {"seed", Header}, {"oracle", Header},
        {"feature", Classification}, {"value", Classification}, {"ignore", Classification},
        {"exclude", Rules}, {"interact", Rules}, {"regression", Rules},
        {"check", Runs}, {"smoke", Runs},
        {"reference", References}, {"expect", References}
    };
    auto i=s.find(d);
    return i==s.end() ? Classification : i->second;
}


void ManifestText::replaceDirective(int n, const std::string& directive, bool dropMarkers)
{
    if (n<1 || n>int(lines.size()))
        throw insight::Exception("line %d does not exist", n);
    auto& l=lines[n-1];
    std::string d, c;
    splitComment(l, d, c);
    if (dropMarkers) c=withoutMarkers(c);
    if (c.empty())
    {
        l=directive;
        return;
    }
    // keep the column of the comment, if possible
    auto col=l.find('#', d.size());
    std::string nl=directive;
    if (col!=std::string::npos && col>nl.size()+1)
        nl+=std::string(col-nl.size(), ' ');
    else
        nl+="   ";
    l=nl+"# "+c;
}


void ManifestText::removeLine(int n)
{
    if (n<1 || n>int(lines.size()))
        throw insight::Exception("line %d does not exist", n);
    lines.erase(lines.begin()+(n-1));
}


int ManifestText::insertLine(int after, const std::string& line)
{
    after=std::max(0, std::min(after, int(lines.size())));
    lines.insert(lines.begin()+after, line);
    return after+1;
}


int ManifestText::addDirective(const std::string& line)
{
    auto t=tokenize(line);
    Section sec = t.empty() ? Classification : sectionOf(t[0]);

    int lastSame=0, lastEarlier=0;
    for (int i=0; i<int(lines.size()); ++i)
    {
        std::vector<std::string> lt;
        try { lt=tokenize(lines[i]); } catch (...) { continue; }
        if (lt.empty()) continue;
        auto ls=sectionOf(lt[0]);
        if (ls==sec) lastSame=i+1;
        else if (ls<sec) lastEarlier=i+1;
    }
    if (lastSame>0)
        return insertLine(lastSame, line);
    if (lastEarlier>0)
    {
        insertLine(lastEarlier, "");
        return insertLine(lastEarlier+1, line);
    }
    while (!lines.empty() && boost::trim_copy(lines.back()).empty()) lines.pop_back();
    if (!lines.empty()) lines.push_back("");
    lines.push_back(line);
    return int(lines.size());
}


bool ManifestText::removeMarker(int n)
{
    if (n<1 || n>int(lines.size())) return false;
    std::string d, c;
    splitComment(lines[n-1], d, c);
    if (!isMarkerComment(c)) return false;
    replaceDirective(n, d, true);
    return true;
}


int ManifestText::removeAllMarkers()
{
    int count=0;
    for (int i=1; i<=int(lines.size()); ++i)
        if (removeMarker(i)) ++count;
    // the header line added by "update"
    for (int i=int(lines.size()); i>=1; --i)
        if (boost::starts_with(lines[i-1], "# ---- added by \"isAnalysisFeatureManifest update\""))
            removeLine(i);
    return count;
}




std::vector<int> staleLines(const Manifest& m, const EffectiveManifest& em)
{
    std::set<int> r;
    for (const auto& e: m.entries)
    {
        bool exists = e.type==Entry::Feature
                          ? em.extraction.feature(e.path)!=nullptr
                          : em.extraction.leaf(e.path)!=nullptr;
        if (!exists && e.loc.line>0) r.insert(e.loc.line);
    }
    for (const auto& ig: m.ignores)
        if (!ig.used && ig.loc.line>0) r.insert(ig.loc.line);
    return std::vector<int>(r.begin(), r.end());
}




// ============================================================
// skeleton and update
// ============================================================

std::string featureLine(const ExtractedFeature& f, const std::string& marker)
{
    std::ostringstream os;
    std::string comment="["+analysisfeatures::featureKindName(f.kind)+"] default="+f.defaultValue;
    if (f.hidden)
    {
        os << "ignore  " << f.path << " reason=hidden";
    }
    else
    {
        std::vector<std::string> qv;
        for (const auto& v: f.values) qv.push_back(quoteIfNeeded(v));
        os << "feature " << f.path << " " << boost::join(qv, " ");
    }
    os << "   # " << marker << (marker.empty() ? "" : " ") << comment;
    return os.str();
}


std::string generateSkeleton(
    const std::string& analysis,
    const std::string& library,
    const std::vector<std::string>& inherits,
    const Repository& repo,
    const ModuleInfo& mi )
{
    std::string baseName;
    {
        bool up=true;
        for (char c: analysis)
        {
            if (isalnum(c)) { baseName+= up ? toupper(c) : c; up=false; }
            else up=true;
        }
        baseName+=".base.ist";
    }

    Manifest m;
    m.kind=Manifest::Analysis;
    m.name=analysis;
    m.library=library;
    m.inherits=inherits;
    m.file=fs::absolute(analysis+".features");

    Diagnostics diag;
    auto em=resolve(repo, m, mi, diag);
    if (!em.baseParameters)
        throw insight::Exception("could not create parameters of analysis \"%s\"", analysis.c_str());

    std::ostringstream os;
    os << "# Feature manifest of analysis \"" << analysis << "\"\n"
       << "# Skeleton generated by \"isAnalysisFeatureManifest generate\":\n"
       << "#  - every switch is listed with all its values; remove values only with\n"
       << "#    restrict=\"<reason>\", or mark factory-backed selections \"open\"\n"
       << "#  - array values are element counts: #0 = empty, #1 = one element,\n"
       << "#    #2 = two elements (more are not tested); a configuration uses the\n"
       << "#    first n elements of the base parameter set, which therefore has to\n"
       << "#    provide meaningful elements for #2 (added elements get default values)\n"
       << "#  - arrays below alternatives, which the base does not select, get their\n"
       << "#    elements from \"alternatives <file>.ist\" (saved with them selected)\n"
       << "#  - add scope=eval to features, which only affect the evaluation\n"
       << "#  - add exclude/interact/regression rules, see doc/docs/api/insightcae-api.md\n"
       << "analysis " << quoteIfNeeded(analysis) << "\n"
       << "library  " << library << "\n";
    for (const auto& i: inherits)
        os << "inherits " << i << "\n";

    std::vector<std::string> necessary;
    for (const auto& l: em.extraction.leaves)
    {
        if (!l.necessary) continue;
        auto ps=em.baseParameters->cloneAs<ParameterSet>();
        auto& e=analysisfeatures::resolveFeaturePath(*ps, l.path, true);
        if (necessaryInputMissing(e))
            necessary.push_back(l.path+" ["+l.typeName+"]");
    }
    if (!necessary.empty())
    {
        os << "\n# necessary inputs without a usable default: provide them in a base parameter set\n";
        for (const auto& n: necessary) os << "#   " << n << "\n";
        os << "# base " << baseName << "\n";
    }

    os << "\n";
    for (const auto& f: em.extraction.features)
    {
        if (em.entries.count(f.path) || isIgnored(em, f.path)) continue;
        os << featureLine(f, "") << "\n";
    }
    return os.str();
}


std::string updateManifest(
    const Repository& repo,
    const Manifest& m,
    const ModuleInfo& mi,
    Diagnostics& diag )
{
    if (m.kind!=Manifest::Analysis)
        throw insight::Exception("update is only supported for analysis manifests");

    std::vector<std::string> lines=m.rawLines;

    // STALE markers for own entries and ignores, which refer to unknown paths
    {
        Diagnostics d;
        auto em=resolve(repo, m, mi, d);
        if (!em.baseParameters)
        {
            diag.append(d);
            throw insight::Exception("could not resolve manifest %s", m.file.string().c_str());
        }
        checkManifest(em, d);
        for (int line: staleLines(m, em))
        {
            auto& l=lines[line-1];
            if (l.find("# STALE")==std::string::npos)
                l+="   # STALE";
        }
    }

    // add unclassified features until there are no more
    bool header=false;
    for (int iter=0; iter<20; ++iter)
    {
        std::string text=boost::join(lines, "\n")+"\n";
        Diagnostics d;
        auto cm=parseManifestText(text, m.file, d);
        cm.module=m.module;
        auto em=resolve(repo, cm, mi, d);
        Diagnostics d2;
        auto unclassified=checkManifest(em, d2);
        if (unclassified.empty()) break;

        if (!header)
        {
            lines.push_back("");
            lines.push_back("# ---- added by \"isAnalysisFeatureManifest update\": review and remove the NEW markers");
            header=true;
        }
        for (const auto& p: unclassified)
        {
            diag.info(SourceLocation{m.file, 0}, "added "+p);
            lines.push_back(featureLine(*em.extraction.feature(p), "NEW"));
        }
    }

    return boost::join(lines, "\n")+"\n";
}




// ============================================================
// NOT_YET_COVERED generation
// ============================================================

std::string addNotYetCovered(
    const Repository& repo,
    const ModuleInfo& mi,
    const std::string& module,
    const fs::path& file,
    const std::string& reason,
    std::vector<std::string>* added )
{
    if (reason.empty())
        throw insight::Exception("NOT_YET_COVERED entries need a reason");

    auto ai=mi.analysesOfModule.find(module);
    if (ai==mi.analysesOfModule.end())
        throw insight::Exception("module \"%s\" is not loaded or provides no analyses", module.c_str());

    std::vector<std::string> lines;
    if (!file.empty() && fs::exists(file))
    {
        std::ifstream is(file.string());
        std::string l;
        while (std::getline(is, l)) lines.push_back(l);
        while (!lines.empty() && boost::trim_copy(lines.back()).empty()) lines.pop_back();
    }
    else
        lines.push_back("# Analyses of this module without a feature manifest yet: <analysis> <reason>");

    // existing entries (also those in files of other modules)
    std::set<std::string> listed;
    std::size_t width=0;
    for (const auto& n: repo.notYetCovered) listed.insert(n.analysis);
    for (const auto& l: lines)
    {
        auto t=tokenize(l);
        if (t.empty()) continue;
        listed.insert(t[0]);
        // column of the reason in existing entries
        auto q=quoteIfNeeded(t[0]);
        auto p=l.find(t.size()>1 ? t[1] : std::string(), q.size());
        if (t.size()>1 && p!=std::string::npos) width=std::max(width, p);
    }

    std::vector<std::string> todo;
    for (const auto& a: ai->second)
        if (!repo.analysisManifest(a) && listed.insert(a).second)
            todo.push_back(a);
    std::sort(todo.begin(), todo.end());

    for (const auto& a: todo)
        width=std::max(width, quoteIfNeeded(a).size()+2);
    for (const auto& a: todo)
    {
        auto q=quoteIfNeeded(a);
        lines.push_back(q+std::string(width-q.size(), ' ')+reason);
        if (added) added->push_back(a);
    }

    return boost::join(lines, "\n")+"\n";
}




// ============================================================
// repository check
// ============================================================

ConfigsState configsState(
    const Manifest& m,
    const EffectiveManifest& em,
    std::string* expectedText,
    Diagnostics* diag,
    const Oracle* oracle,
    const std::vector<LearnedConstraint>* learned )
{
    if (!em.baseParameters) return ConfigsState::Unknown;
    Diagnostics dc;
    GenerationOptions opts;
    opts.previous= learned ? *learned : previousLearnedConstraints(m);
    if (em.oracle) opts.oracle=oracle;
    auto cs=generateConfigurations(em, diag ? *diag : dc, opts);
    auto expected=cs.text(m.file);
    if (expectedText) *expectedText=expected;
    auto cf=m.configsFile();
    if (!fs::exists(cf)) return ConfigsState::Missing;
    if (readFile(cf)!=expected) return ConfigsState::Outdated;
    return cs.nNewConstraints()>0 ? ConfigsState::Unapproved : ConfigsState::UpToDate;
}


namespace {

void reportConfigsState(const Manifest& m, ConfigsState st, Diagnostics& d)
{
    SourceLocation loc{m.file, 0};
    auto cf=m.configsFile();
    if (st==ConfigsState::Missing)
        d.error(loc, "configuration file "+cf.filename().string()+" is missing"
                     " (isAnalysisFeatureManifest configs --write "+m.file.filename().string()+")");
    else if (st==ConfigsState::Outdated)
        d.error(loc, "configuration file "+cf.filename().string()+" is not up to date"
                     " (isAnalysisFeatureManifest configs --write "+m.file.filename().string()+")");
    else if (st==ConfigsState::Unapproved)
        d.error(loc, "configuration file "+cf.filename().string()+" contains learned constraints,"
                     " which are not yet approved"
                     " (review them and run isAnalysisFeatureManifest accept-constraints "
                     +m.file.filename().string()+")");
}

} // anonymous namespace


void checkRepository(
    const Repository& repo,
    const ModuleInfo& mi,
    const fs::path& treeRoot,
    bool checkConfigs,
    Diagnostics& diag,
    double oracleTimeout )
{
    std::set<std::string> registeredModules;
    for (const auto& r: repo.registrations) registeredModules.insert(r.module);

    auto underTree=[&](const fs::path& p)
    {
        if (treeRoot.empty() || p.empty()) return false;
        auto rel=fs::absolute(p).lexically_relative(fs::absolute(treeRoot));
        return !rel.empty() && *rel.begin()!="..";
    };

    // 1. coverage of the analyses of all loaded modules
    for (const auto& ma: mi.analysesOfModule)
    {
        const auto& mod=ma.first;
        if (!registeredModules.count(mod))
        {
            auto cf=mi.moduleConfigFile.count(mod) ? mi.moduleConfigFile.at(mod) : fs::path();
            std::string msg="module \""+mod+"\" provides analyses ("+boost::join(ma.second, ", ")
                            +") but registered no feature manifest directory"
                              " (insight_register_analysis_manifests in its CMakeLists.txt)";
            if (underTree(cf) || treeRoot.empty()) diag.error(msg);
            else diag.info(msg+"; it is not part of this build tree: ignored");
            continue;
        }
        for (const auto& a: ma.second)
        {
            const auto* m=repo.analysisManifest(a);
            const NotYetCovered* nyc=nullptr;
            for (const auto& n: repo.notYetCovered)
                if (n.analysis==a) nyc=&n;

            if (m && nyc)
                diag.error(nyc->loc, "\""+a+"\" has a manifest ("+m->file.string()+"): remove it from NOT_YET_COVERED");
            else if (!m && nyc)
                diag.info(nyc->loc, "\""+a+"\" not yet covered: "+nyc->reason);
            else if (!m)
                diag.error("analysis \""+a+"\" of module \""+mod+"\" has no feature manifest and is not listed in NOT_YET_COVERED"
                           " (create one with: isAnalysisFeatureManifest generate \""+a+"\")");
        }
    }

    for (const auto& n: repo.notYetCovered)
        if (!mi.providerOfAnalysis.count(n.analysis))
            diag.info(n.loc, "\""+n.analysis+"\" is not available (module not loaded?)");

    // 2. manifests
    std::map<std::string, const Manifest*> seen;
    for (const auto& m: repo.manifests)
    {
        SourceLocation loc{m.file, 0};
        if (m.kind==Manifest::Analysis)
        {
            if (seen.count(m.name))
                diag.error(loc, "second manifest of \""+m.name+"\" (first: "+seen[m.name]->file.string()+")");
            seen[m.name]=&m;

            if (m.library!=m.module)
                diag.error(loc, "manifest is registered for module \""+m.module+"\" but says \"library "+m.library+"\"");

            auto pi=mi.providerOfAnalysis.find(m.name);
            if (pi==mi.providerOfAnalysis.end())
            {
                if (mi.isLoaded(m.library))
                    diag.error(loc, "analysis \""+m.name+"\" does not exist in module \""+m.library+"\"");
                else
                    diag.info(loc, "skipped: module \""+m.library+"\" is not loaded");
                continue;
            }
            if (pi->second!=m.library)
                diag.error(loc, "analysis \""+m.name+"\" is provided by module \""+pi->second+"\", not \""+m.library+"\"");

            Diagnostics d;
            auto em=resolve(repo, m, mi, d);
            checkManifest(em, d);

            if (checkConfigs && em.baseParameters && d.errors.empty())
            {
                Diagnostics dc;
                auto o=inputDataOracle(em, "", oracleTimeout);
                reportConfigsState(m, configsState(m, em, nullptr, &dc,
                                                   oracleTimeout>=0 ? &o : nullptr), d);
                d.append(dc);
            }
            diag.append(d);
        }
        else if (m.kind==Manifest::Fragment)
        {
            if (!mi.isLoaded(m.library))
            {
                diag.info(loc, "fragment skipped: module \""+m.library+"\" is not loaded");
                continue;
            }
            if (m.library!=m.module)
                diag.error(loc, "fragment is registered for module \""+m.module+"\" but says \"library "+m.library+"\"");
            const auto* core=repo.analysisManifest(m.name);
            if (!core)
            {
                if (mi.providerOfAnalysis.count(m.name))
                    diag.error(loc, "fragment extends \""+m.name+"\", which has no manifest");
                else
                    diag.info(loc, "fragment skipped: analysis \""+m.name+"\" is not available");
                continue;
            }

            // errors of the analysis manifest itself are reported there:
            // report only the additional ones
            Diagnostics dcore;
            {
                auto emc=resolve(repo, *core, mi, dcore);
                checkManifest(emc, dcore);
            }
            std::set<std::string> coreErrors(dcore.errors.begin(), dcore.errors.end());

            Diagnostics d, dall;
            auto em=resolve(repo, m, mi, d);
            checkManifest(em, dall);
            for (const auto& it: dall.items)
                if (it.severity==Diagnostics::Item::Error
                    && !coreErrors.count(it.loc.str()+it.message))
                    d.error(it.loc, it.message);

            if (checkConfigs && em.baseParameters && d.errors.empty() && dcore.errors.empty())
            {
                Diagnostics dc;
                auto o=inputDataOracle(em, "", oracleTimeout);
                reportConfigsState(m, configsState(m, em, nullptr, &dc,
                                                   oracleTimeout>=0 ? &o : nullptr), d);
            }
            diag.append(d);
        }
        else
        {
            bool used=false;
            for (const auto& o: repo.manifests)
                if (std::find(o.inherits.begin(), o.inherits.end(), m.name)!=o.inherits.end())
                    used=true;
            if (!used)
                diag.info(loc, "abstract manifest \""+m.name+"\" is not inherited by any manifest");
        }
    }
}


} // namespace featuremanifest
} // namespace insight
