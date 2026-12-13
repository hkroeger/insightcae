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

    /**
     * the same messages with their source location, in the order of
     * reporting (for the GUI: grouping by file, jump to line)
     */
    struct Item
    {
        enum Severity { Info, Warning, Error } severity;
        SourceLocation loc;
        std::string message;
    };
    std::vector<Item> items;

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


/**
 * additional parameter set file, which provides the content of
 * selectable subset alternatives, that the base parameter set does not select
 * (a parameter set file contains only the selected alternatives)
 */
struct AlternativesFile
{
    boost::filesystem::path file; // absolute
    SourceLocation loc;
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
    std::vector<AlternativesFile> alternatives;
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

/**
 * parse manifest text (e.g. an unsaved editor buffer);
 * file is used for relative paths and source locations
 */
Manifest parseManifestText(
    const std::string& text,
    const boost::filesystem::path& file,
    Diagnostics& diag );

std::string readFile(const boost::filesystem::path& file);




// ------------------------------------------------------------
// serialization of single directives (without comment)
// ------------------------------------------------------------

/**
 * key=value attribute, value quoted if needed (restrict="...")
 */
std::string attributeToken(const std::string& key, const std::string& value);

std::string entryLine(const Entry& e);
std::string ignoreLine(const std::vector<std::string>& patterns, const std::string& reason);
std::string ruleLine(const Rule& r);
std::string requirementsLine(const std::vector<Requirement>& reqs);
std::string smokeLine(const Assignments& a);
/**
 * file names are written relative to manifestDir
 */
std::string referenceLine(const Reference& r, const boost::filesystem::path& manifestDir);
std::string expectLine(const Expectation& x);
std::string checkLine(const Check& c, const boost::filesystem::path& manifestDir);

/**
 * a feature line with all values of an extracted feature (ignore line for
 * hidden features) and a comment with kind and default, prefixed by marker
 */
std::string featureLine(const analysisfeatures::ExtractedFeature& f, const std::string& marker);




/**
 * Line based editing of manifest text, which keeps the comments.
 * Line numbers are 1-based, like SourceLocation::line.
 */
class ManifestText
{
public:
    std::vector<std::string> lines;

    enum Section
    {
        Header,         // analysis, library, inherits, base, alternatives, requires, seed
        Classification, // feature, value, ignore
        Rules,          // exclude, interact, regression
        Runs,           // check, smoke
        References      // reference, expect
    };

    explicit ManifestText(const std::string& text);
    std::string text() const;

    /**
     * splits a line into the directive part (trailing white space removed)
     * and the comment (without "#", trimmed)
     */
    static void splitComment(const std::string& line, std::string& directive, std::string& comment);
    static bool isMarkerComment(const std::string& comment);
    static std::string withoutMarkers(const std::string& comment);
    static Section sectionOf(const std::string& directive);

    /**
     * replaces the directive of line n, keeps the comment (at its column, if
     * possible); removes NEW/STALE markers, if dropMarkers is set
     */
    void replaceDirective(int n, const std::string& directive, bool dropMarkers=true);
    void removeLine(int n);
    /**
     * inserts after line "after" (0: before the first line), returns the new line number
     */
    int insertLine(int after, const std::string& line);
    /**
     * inserts the line after the last directive of its section; if there is
     * none, after the last directive of an earlier section (separated by an
     * empty line), otherwise at the end. Returns the new line number.
     */
    int addDirective(const std::string& line);
    bool removeMarker(int n);
    int removeAllMarkers();
};




struct EffectiveManifest;

/**
 * lines of own entries and ignores, which refer to features or parameters,
 * which don't exist (any more). checkManifest has to be run on em first.
 */
std::vector<int> staleLines(const Manifest& m, const EffectiveManifest& em);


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
    std::vector<AlternativesFile> alternatives; // along the inheritance chain + fragment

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
 * parameters (base or defaults), with the unselected selectable subset
 * alternatives filled from the alternatives files (if given)
 * Problems with the alternatives files are reported to diag, if given.
 */
std::unique_ptr<ParameterSet> loadBaseParameters(
    const std::string& analysis,
    const boost::filesystem::path& base,
    const std::vector<AlternativesFile>& alternatives = {},
    Diagnostics* diag = nullptr );

/**
 * copies the alternatives of the selectable subsets in alt, which are
 * not selected in base, into the (unselected) alternatives of base.
 * Recurses into the alternatives, which are selected in both,
 * and into common array elements.
 * provided: the paths ("<subset path>/<key>") already provided (by earlier files),
 * duplicates: paths in alt, which were already provided.
 * Returns the number of copied alternatives.
 */
int mergeAlternatives(
    ParameterSet& base,
    const ParameterSet& alt,
    std::set<std::string>& provided,
    std::vector<std::string>& duplicates );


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


enum class ConfigsState { UpToDate, Outdated, Missing, Unknown };

/**
 * compares the .configs file of manifest m with the configurations
 * generated from em. expectedText receives the generated file contents.
 */
ConfigsState configsState(
    const Manifest& m,
    const EffectiveManifest& em,
    std::string* expectedText=nullptr,
    Diagnostics* diag=nullptr );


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
