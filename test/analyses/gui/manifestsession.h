#ifndef INSIGHT_MANIFESTSESSION_H
#define INSIGHT_MANIFESTSESSION_H

#include "featuremanifest.h"
#include "base/parameterset.h"

#include <memory>
#include <functional>

namespace insight {
namespace featuremanifest {


/**
 * everything the GUI shares between the open manifests:
 * registrations, the loaded repository and the module information
 */
struct ManifestContext
{
    std::vector<Registration> registrations;
    Repository repo;
    Diagnostics repoDiag; // problems while loading the repository
    ModuleInfo mi;
    bool verbose = false;

    void reload();

    /**
     * module, whose registered directory contains the file (empty if none)
     */
    std::string moduleOfFile(const boost::filesystem::path& file) const;
    boost::filesystem::path registeredDir(const std::string& module) const;
};


/**
 * one row of the feature table: a feature or parameter of the analysis,
 * or an entry of the manifest, which refers to nothing (stale)
 */
struct FeatureRow
{
    enum Status
    {
        Classified,   // feature or value line of this manifest
        Inherited,    // feature or value line of an inherited manifest / of the extended analysis
        Ignored,      // matched by an ignore pattern
        Unclassified, // reachable switch without line: error
        Unreachable,  // not classified, but can never be active: needs no line
        NotVaried,    // parameter (no switch) without line
        Stale         // line of this manifest, which refers to an unknown path
    };

    std::string path;
    std::string parent;  // innermost activating feature (tree structure), empty: top level
    bool isSwitch = false;
    std::string kind;    // feature kind name or parameter type
    std::vector<std::string> availableValues; // switches only
    std::string defaultValue;
    bool hidden = false;
    Status status = NotVaried;

    // classification
    const Entry* entry = nullptr;   // own or inherited entry
    bool ownEntry = false;
    const Ignore* ignoredBy = nullptr;
    bool ownIgnore = false;
    int line = 0;                  // line in this manifest (entry or ignore), 0: none
    bool marked = false;           // NEW/STALE marker on the line

    static std::string statusName(Status s);
};


class ManifestSession
{
    bool validated_ = false;
    std::vector<LearnedConstraint> validatedLearned_;
    std::map<std::string, std::string> inputDataFailures_; // by assignment string

    ManifestContext& ctx_;
    boost::filesystem::path file_;
    std::string text_, savedText_;

    std::unique_ptr<Manifest> manifest_;
    std::unique_ptr<EffectiveManifest> em_;
    Diagnostics diag_;
    std::vector<std::string> unclassified_;
    std::vector<int> staleLines_;
    std::vector<FeatureRow> rows_;
    bool resolved_ = false;

    void buildRows();

public:
    ManifestSession(ManifestContext& ctx, const boost::filesystem::path& file);

    const boost::filesystem::path& file() const { return file_; }
    ManifestContext& context() { return ctx_; }

    const std::string& text() const { return text_; }
    bool isModified() const { return text_!=savedText_; }
    void setText(const std::string& t) { text_=t; }
    void revert();
    void save();

    /**
     * parse the buffer, resolve it (inheritance, base parameters) and check it
     */
    void analyze();

    const Manifest* manifest() const { return manifest_.get(); }
    const EffectiveManifest* effective() const { return resolved_ ? em_.get() : nullptr; }
    const Diagnostics& diagnostics() const { return diag_; }
    const std::vector<std::string>& unclassified() const { return unclassified_; }
    const std::vector<int>& staleLines() const { return staleLines_; }
    const std::vector<FeatureRow>& rows() const { return rows_; }
    const FeatureRow* row(const std::string& path) const;

    /**
     * the analysis manifest (not abstract), which could be resolved
     */
    bool canGenerateConfigurations() const;
    /**
     * the configurations with the learned constraints of the last
     * validation (validate) or of the .configs file
     */
    ConfigurationSet generate(Diagnostics& d) const;
    ConfigsState configsState(std::string* expected=nullptr) const;

    /**
     * generation with the input data validation of the analysis as oracle:
     * learns the rejected combinations; the result is used by generate,
     * configsState (and thus written by "Write .configs")
     */
    ConfigurationSet validate(Diagnostics& d, const std::string& ofe, double timeoutSeconds);
    bool isValidated() const { return validated_; }
    /**
     * approve the NEW learned constraints (in the validated set and in the .configs file)
     */
    int acceptConstraints(const std::set<std::string>& ids = {});
    /**
     * error of the input data computation of a configuration
     * (last validation; empty: none or not validated)
     */
    std::string inputDataFailure(const Configuration& c) const;
    std::vector<LearnedConstraint> learnedConstraints() const;

    /**
     * text after "isAnalysisFeatureManifest update" on the buffer
     */
    std::string updatedText(Diagnostics& d) const;

    /**
     * editing: f modifies the lines of the current buffer,
     * returns the new text (the buffer is not changed)
     */
    std::string edited(const std::function<void(ManifestText&)>& f) const;

    /**
     * the line, which classifies path, with an entry (replaced/added)
     */
    void setEntry(ManifestText& mt, const FeatureRow& r, const std::string& line) const;

    /**
     * removes the pattern from its ignore line (the line, if it was the only pattern)
     */
    void removeIgnorePattern(ManifestText& mt, const Ignore& ig) const;
};


} // namespace featuremanifest
} // namespace insight

#endif // INSIGHT_MANIFESTSESSION_H
