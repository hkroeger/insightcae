#ifndef INSIGHT_FEATUREMANIFEST_H
#define INSIGHT_FEATUREMANIFEST_H

#include <string>
#include <vector>
#include <map>
#include <set>
#include <memory>

#include "boost/filesystem/path.hpp"

#include "base/analysisfeatures.h"
#include "coveringarray.h"

namespace insight {

class ParameterSet;

/**
 * Feature manifests: description of the switchable features of an analysis
 * and of the combinations, which have to be tested.
 * The format is documented in doc/docs/api/insightcae-api.md (section "Testing").
 */
namespace featuremanifest {


struct SourceLocation
{
    boost::filesystem::path file;
    int line = 0;

    std::string str() const;
};


struct Diagnostics
{
    std::vector<std::string> errors, warnings, infos;

    void error(const SourceLocation& l, const std::string& msg);
    void warning(const SourceLocation& l, const std::string& msg);
    void info(const SourceLocation& l, const std::string& msg);
    void error(const std::string& msg);
    void warning(const std::string& msg);
    void info(const std::string& msg);

    void append(const Diagnostics& o);
    void print(std::ostream& os, bool verbose) const;
};


/**
 * one line of a manifest, split into tokens
 * (double quoted tokens may contain white space; a comment starts with a
 * "#" which is followed by white space or at the line end)
 */
struct Line
{
    std::vector<std::string> tokens;
    std::string comment;
    int number = 0;
};

std::vector<std::string> tokenize(const std::string& line, std::string* comment=nullptr);
std::string quoteIfNeeded(const std::string& s);


struct Condition
{
    std::string path;
    std::set<std::string> values;

    std::string str() const;
};


struct Entry
{
    enum Type { Feature, Value } type;
    std::string path;
    std::vector<std::string> values;
    std::string scope = "case"; // mesh, case, eval
    bool open = false;
    std::string restrictReason;
    std::string reason;
    SourceLocation loc;
};


struct Ignore
{
    std::string pattern;
    std::string reason;
    SourceLocation loc;
    mutable bool used = false;

    bool matches(const std::string& path) const;
};


struct Rule
{
    enum Kind { Exclude, Interact, Regression } kind;
    std::string label; // regression name / exclude reason
    std::vector<Condition> conditions; // exclude, regression
    std::vector<std::string> paths; // interact
    SourceLocation loc;
    bool fromFragment = false;
};


struct Check
{
    boost::filesystem::path script; // absolute
    std::string scope = "case"; // case: after the case setup, eval: after a full run
    SourceLocation loc;
};


typedef std::vector<std::pair<std::string, std::string> > Assignments;


/**
 * a validated configuration (Layer 4): own base parameter set,
 * optional assignments and expected results
 */
struct Reference
{
    std::string name;
    boost::filesystem::path base; // absolute, empty: base of the manifest
    Assignments assignments;
    SourceLocation loc;
};


struct Expectation
{
    std::string reference;
    std::string resultPath;
    double value = 0.;
    double relTol = -1.; // <0: not given
    double absTol = -1.;
    SourceLocation loc;

    std::string str() const;
};


struct Requirement
{
    std::string key, op, value;
    SourceLocation loc;

    std::string str() const;
};


struct Manifest
{
    enum Kind { Analysis, Abstract, Fragment } kind = Analysis;

    std::string name; // analysis name (also for fragments) or name of abstract manifest
    std::string library;
    std::vector<std::string> inherits;
    boost::filesystem::path file;
    boost::filesystem::path base; // absolute, empty if none
    SourceLocation baseLoc;
    uint32_t seed = 1;

    std::vector<Requirement> requirements;
    std::vector<Entry> entries;
    std::vector<Ignore> ignores;
    std::vector<Rule> rules;
    std::vector<Check> checks;
    Assignments smokeOverrides; // applied in full runs (smoke, eval, reference)
    std::vector<Reference> references;
    std::vector<Expectation> expectations;

    std::vector<std::string> rawLines;
    std::vector<int> markerLines; // lines with NEW / STALE markers

    // registration info
    std::string module;
    std::string addon;

    boost::filesystem::path configsFile() const;
};


Manifest parseManifest(const boost::filesystem::path& file, Diagnostics& diag);


struct Registration
{
    std::string module;
    boost::filesystem::path dir;
};


struct NotYetCovered
{
    std::string analysis;
    std::string reason;
    SourceLocation loc;
};


class Repository
{
public:
    std::vector<Registration> registrations;
    std::vector<Manifest> manifests;
    std::vector<NotYetCovered> notYetCovered;

    void load(const std::vector<Registration>& regs, Diagnostics& diag);
    void addFile(const boost::filesystem::path& file, const std::string& module, Diagnostics& diag);

    const Manifest* analysisManifest(const std::string& analysis) const;
    const Manifest* abstractManifest(const std::string& name) const;
    std::vector<const Manifest*> fragments(const std::string& analysis) const;
    const Manifest* byFile(const boost::filesystem::path& file) const;
};


/**
 * information about the loaded modules
 */
struct ModuleInfo
{
    std::set<std::string> loadedModules;
    std::map<std::string, std::string> providerOfAnalysis; // analysis -> module
    std::map<std::string, boost::filesystem::path> moduleConfigFile;
    std::map<std::string, boost::filesystem::path> moduleLibrary; // module -> library file
    std::map<std::string, std::vector<std::string> > analysesOfModule;

    static ModuleInfo fromLoader();
    bool isLoaded(const std::string& module) const;

    /**
     * module label from a module label or a library name
     * ("libfoo.so", "libfoo" or "foo"); empty if unknown
     */
    std::string findModule(const std::string& moduleOrLibrary) const;
};


/**
 * A manifest with inherited abstract manifests merged.
 * The configurations of an analysis manifest don't depend on add-ons:
 * fragments are resolved and get their own configurations, which cover
 * only the combinations involving the fragment's values and rules.
 */
struct EffectiveManifest
{
    /**
     * the resolved manifest: an analysis manifest (resolved without
     * fragments) or a fragment (resolved together with the manifest of the
     * analysis it extends)
     */
    const Manifest* manifest = nullptr;
    const Manifest* analysisManifest = nullptr;
    std::string analysis;
    std::vector<std::string> modules; // modules, which have to be loaded

    /**
     * fragments: the values added to open features
     */
    std::map<std::string, std::set<std::string> > fragmentValues;

    boost::filesystem::path base;

    std::vector<Requirement> requirements;
    std::map<std::string, Entry> entries; // by path
    std::vector<const Ignore*> ignores;
    std::vector<Rule> rules;
    std::vector<Check> checks;
    Assignments smokeOverrides; // merged along the inheritance chain
    std::vector<Reference> references;
    std::vector<Expectation> expectations;
    uint32_t seed = 1;

    bool isOpenFOAMAnalysis = false;

    const Reference* reference(const std::string& name) const;

    std::unique_ptr<ParameterSet> baseParameters;
    analysisfeatures::Extraction extraction;
};


EffectiveManifest resolve(
    const Repository& repo,
    const Manifest& m,
    const ModuleInfo& mi,
    Diagnostics& diag );


/**
 * parameters (base or defaults)
 */
std::unique_ptr<ParameterSet> loadBaseParameters(
    const std::string& analysis,
    const boost::filesystem::path& base );


/**
 * checks of a single analysis manifest
 * Returns the feature paths, which are reachable but not classified.
 */
std::vector<std::string> checkManifest(
    const EffectiveManifest& em,
    Diagnostics& diag );


struct Configuration
{
    std::string id;
    /**
     * setup tests (preprocess + dry run): positive, negative, regression
     * full runs: smoke (solver, evaluation, report), eval (evaluation of
     * the case of the first smoke configuration with other eval features),
     * reference (validated configuration, results compared with expectations)
     */
    std::string kind;
    std::string label;
    Assignments assignments;

    bool isFullRun() const;

    std::string str() const;
    std::string assignmentString() const;
};


struct ConfigurationSet
{
    std::string analysis;
    bool openfoam = false;
    std::vector<std::string> modules;
    std::vector<Configuration> configurations;
    std::vector<std::string> warnings;
    size_t nFactors = 0, nRequiredTuples = 0;

    std::string text(const boost::filesystem::path& manifestFile) const;
    static ConfigurationSet read(const boost::filesystem::path& file);
};


ConfigurationSet generateConfigurations(
    const EffectiveManifest& em,
    Diagnostics& diag );


/**
 * skeleton of a new manifest
 */
std::string generateSkeleton(
    const std::string& analysis,
    const std::string& library,
    const std::vector<std::string>& inherits,
    const Repository& repo,
    const ModuleInfo& mi );


/**
 * add NEW lines for unclassified features and STALE markers;
 * returns the new file contents
 */
/**
 * contents of the NOT_YET_COVERED file of a module after adding all its
 * analyses, which have neither a manifest nor an entry yet
 * (existing contents of the file are kept)
 */
std::string addNotYetCovered(
    const Repository& repo,
    const ModuleInfo& mi,
    const std::string& module,
    const boost::filesystem::path& file, // existing NOT_YET_COVERED file or empty
    const std::string& reason,
    std::vector<std::string>* added );


std::string updateManifest(
    const Repository& repo,
    const Manifest& m,
    const ModuleInfo& mi,
    Diagnostics& diag );


/**
 * check all registered manifests
 */
void checkRepository(
    const Repository& repo,
    const ModuleInfo& mi,
    const boost::filesystem::path& treeRoot,
    bool checkConfigs,
    Diagnostics& diag );


} // namespace featuremanifest
} // namespace insight

#endif // INSIGHT_FEATUREMANIFEST_H
