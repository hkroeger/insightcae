#include "manifestsession.h"

#include "base/exception.h"

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"

#include <fstream>
#include <algorithm>

namespace fs = boost::filesystem;

namespace insight {
namespace featuremanifest {




void ManifestContext::reload()
{
    repo=Repository();
    repoDiag=Diagnostics();
    repo.load(registrations, repoDiag);
}


std::string ManifestContext::moduleOfFile(const fs::path& file) const
{
    auto f=fs::absolute(file).lexically_normal();
    for (const auto& r: registrations)
    {
        auto rel=f.lexically_relative(fs::absolute(r.dir).lexically_normal());
        if (!rel.empty() && *rel.begin()!="..") return r.module;
    }
    return std::string();
}


fs::path ManifestContext::registeredDir(const std::string& module) const
{
    for (const auto& r: registrations)
        if (r.module==module) return r.dir;
    return fs::path();
}




std::string FeatureRow::statusName(Status s)
{
    switch (s)
    {
    case Classified: return "classified";
    case Inherited: return "inherited";
    case Ignored: return "ignored";
    case Unclassified: return "UNCLASSIFIED";
    case Unreachable: return "unreachable";
    case NotVaried: return "";
    case Stale: return "STALE";
    }
    return "";
}




ManifestSession::ManifestSession(ManifestContext& ctx, const fs::path& file)
    : ctx_(ctx), file_(fs::absolute(file).lexically_normal())
{
    revert();
}


void ManifestSession::revert()
{
    text_ = fs::exists(file_) ? readFile(file_) : std::string();
    savedText_=text_;
}


void ManifestSession::save()
{
    std::ofstream f(file_.string());
    if (!f)
        throw insight::Exception("could not write %s", file_.string().c_str());
    f << text_;
    f.close();
    if (!f)
        throw insight::Exception("error while writing %s", file_.string().c_str());
    savedText_=text_;
}


void ManifestSession::analyze()
{
    diag_=Diagnostics();
    em_.reset();
    resolved_=false;
    unclassified_.clear();
    staleLines_.clear();
    rows_.clear();

    manifest_=std::make_unique<Manifest>(parseManifestText(text_, file_, diag_));
    if (auto* rm=ctx_.repo.byFile(file_))
        manifest_->module=rm->module;
    else
        manifest_->module=ctx_.moduleOfFile(file_);

    if (manifest_->kind==Manifest::Abstract)
    {
        diag_.info(SourceLocation{file_, 0},
                   "abstract manifest: its features are checked in the manifests, which inherit it");
        return;
    }
    if (manifest_->kind==Manifest::Analysis && !ctx_.mi.providerOfAnalysis.count(manifest_->name))
    {
        diag_.error(SourceLocation{file_, 0},
                    "analysis \""+manifest_->name+"\" is not available (module \""
                    +manifest_->library+"\" not loaded?)");
        return;
    }

    try
    {
        em_=std::make_unique<EffectiveManifest>(resolve(ctx_.repo, *manifest_, ctx_.mi, diag_));
        if (em_->baseParameters)
        {
            unclassified_=checkManifest(*em_, diag_);
            staleLines_=featuremanifest::staleLines(*manifest_, *em_);
            resolved_=true;
        }
    }
    catch (const std::exception& e)
    {
        diag_.error(SourceLocation{file_, 0}, e.what());
    }
    if (resolved_) buildRows();
}


void ManifestSession::buildRows()
{
    const auto& em=*em_;
    const auto& ex=em.extraction;
    std::set<std::string> uncl(unclassified_.begin(), unclassified_.end());
    std::set<int> markers(manifest_->markerLines.begin(), manifest_->markerLines.end());

    auto ownEntry=[&](const std::string& p) -> const Entry*
    {
        for (const auto& e: manifest_->entries)
            if (e.path==p) return &e;
        return nullptr;
    };

    auto classify=[&](FeatureRow& r)
    {
        if (auto* e=ownEntry(r.path))
        {
            r.entry=e;
            r.ownEntry=true;
            r.line=e->loc.line;
            r.status=FeatureRow::Classified;
        }
        else
        {
            auto i=em.entries.find(r.path);
            if (i!=em.entries.end())
            {
                r.entry=&i->second;
                r.status=FeatureRow::Inherited;
            }
        }
        if (!r.entry)
        {
            for (const auto* ig: em.ignores)
            {
                if (ig->matches(r.path))
                {
                    r.ignoredBy=ig;
                    r.ownIgnore= ig->loc.file==file_;
                    if (r.ownIgnore) r.line=ig->loc.line;
                    r.status=FeatureRow::Ignored;
                    break;
                }
            }
        }
        if (!r.entry && !r.ignoredBy)
        {
            if (r.isSwitch)
                r.status = uncl.count(r.path) ? FeatureRow::Unclassified : FeatureRow::Unreachable;
            else
                r.status = FeatureRow::NotVaried;
        }
        r.marked = r.line>0 && markers.count(r.line);
    };

    for (const auto& f: ex.features)
    {
        FeatureRow r;
        r.path=f.path;
        r.parent= f.activation.empty() ? std::string() : f.activation.back().featurePath;
        r.isSwitch=true;
        r.kind=analysisfeatures::featureKindName(f.kind);
        r.availableValues=f.values;
        r.defaultValue=f.defaultValue;
        r.hidden=f.hidden;
        classify(r);
        rows_.push_back(r);
    }
    for (const auto& l: ex.leaves)
    {
        FeatureRow r;
        r.path=l.path;
        r.parent= l.activation.empty() ? std::string() : l.activation.back().featurePath;
        r.isSwitch=false;
        r.kind=l.typeName;
        r.hidden=l.hidden;
        try
        {
            if (analysisfeatures::isFeaturePathActive(*em.baseParameters, l.path))
                r.defaultValue=analysisfeatures::currentFeatureValue(*em.baseParameters, l.path);
        }
        catch (...) {}
        classify(r);
        rows_.push_back(r);
    }

    // lines, which refer to nothing
    for (const auto& e: manifest_->entries)
    {
        bool exists = e.type==Entry::Feature ? ex.feature(e.path)!=nullptr : ex.leaf(e.path)!=nullptr;
        if (!exists)
        {
            FeatureRow r;
            r.path=e.path;
            r.kind = ex.feature(e.path) || ex.leaf(e.path) ? "wrong directive" : "unknown path";
            r.entry=&e;
            r.ownEntry=true;
            r.line=e.loc.line;
            r.status=FeatureRow::Stale;
            r.marked=markers.count(r.line);
            rows_.push_back(r);
        }
    }
    for (const auto& ig: manifest_->ignores)
    {
        if (!ig.used)
        {
            FeatureRow r;
            r.path=ig.pattern;
            r.kind="ignore pattern matching nothing";
            r.ignoredBy=&ig;
            r.ownIgnore=true;
            r.line=ig.loc.line;
            r.status=FeatureRow::Stale;
            r.marked=markers.count(r.line);
            rows_.push_back(r);
        }
    }
}


const FeatureRow* ManifestSession::row(const std::string& path) const
{
    for (const auto& r: rows_)
        if (r.path==path) return &r;
    return nullptr;
}


bool ManifestSession::canGenerateConfigurations() const
{
    return resolved_ && manifest_ && manifest_->kind!=Manifest::Abstract;
}


std::vector<LearnedConstraint> ManifestSession::learnedConstraints() const
{
    if (validated_) return validatedLearned_;
    if (!manifest_) return {};
    return previousLearnedConstraints(*manifest_);
}


ConfigurationSet ManifestSession::generate(Diagnostics& d) const
{
    if (!canGenerateConfigurations())
        throw insight::Exception("the manifest could not be resolved");
    GenerationOptions opts;
    opts.previous=learnedConstraints();
    return generateConfigurations(*em_, d, opts);
}


ConfigsState ManifestSession::configsState(std::string* expected) const
{
    if (!canGenerateConfigurations()) return ConfigsState::Unknown;
    auto l=learnedConstraints();
    return featuremanifest::configsState(*manifest_, *em_, expected, nullptr, nullptr, &l);
}


ConfigurationSet ManifestSession::validate(Diagnostics& d, const std::string& ofe, double timeoutSeconds)
{
    if (!canGenerateConfigurations())
        throw insight::Exception("the manifest could not be resolved");
    if (!em_->oracle)
        throw insight::Exception("the input data validation is switched off in the manifest (oracle off)");
    auto oracle=inputDataOracle(*em_, ofe, timeoutSeconds);
    GenerationOptions opts;
    opts.previous=learnedConstraints();
    opts.oracle=&oracle;
    auto cs=generateConfigurations(*em_, d, opts);
    validatedLearned_=cs.learned;
    inputDataFailures_=cs.inputDataFailures;
    validated_=true;
    return cs;
}


int ManifestSession::acceptConstraints(const std::set<std::string>& ids)
{
    int n=0;
    if (validated_)
    {
        for (auto& l: validatedLearned_)
            if (!l.approved && (ids.empty() || ids.count(l.id))) { l.approved=true; ++n; }
    }
    if (manifest_)
    {
        auto cf=manifest_->configsFile();
        if (fs::exists(cf))
        {
            int nf=featuremanifest::acceptConstraints(cf, ids);
            if (!validated_) n=nf;
        }
    }
    return n;
}


std::string ManifestSession::inputDataFailure(const Configuration& c) const
{
    auto i=inputDataFailures_.find(c.assignmentString());
    return i==inputDataFailures_.end() ? std::string() : i->second;
}


std::string ManifestSession::updatedText(Diagnostics& d) const
{
    if (!manifest_)
        throw insight::Exception("the manifest is not parsed");
    return updateManifest(ctx_.repo, *manifest_, ctx_.mi, d);
}


std::string ManifestSession::edited(const std::function<void(ManifestText&)>& f) const
{
    ManifestText mt(text_);
    f(mt);
    return mt.text();
}


void ManifestSession::setEntry(ManifestText& mt, const FeatureRow& r, const std::string& line) const
{
    if (r.ownEntry && r.line>0)
    {
        mt.replaceDirective(r.line, line);
    }
    else if (r.ownIgnore && r.ignoredBy && r.ignoredBy->pattern==r.path)
    {
        // replace the ignore of exactly this path
        int n=r.ignoredBy->loc.line;
        int count=0;
        for (const auto& ig: manifest_->ignores) if (ig.loc.line==n) ++count;
        if (count==1)
            mt.replaceDirective(n, line);
        else
        {
            removeIgnorePattern(mt, *r.ignoredBy);
            mt.addDirective(line);
        }
    }
    else
    {
        mt.addDirective(line);
    }
}


void ManifestSession::removeIgnorePattern(ManifestText& mt, const Ignore& ig) const
{
    std::vector<std::string> rest;
    for (const auto& o: manifest_->ignores)
        if (o.loc.line==ig.loc.line && o.pattern!=ig.pattern)
            rest.push_back(o.pattern);
    if (rest.empty())
        mt.removeLine(ig.loc.line);
    else
        mt.replaceDirective(ig.loc.line, ignoreLine(rest, ig.reason), false);
}


} // namespace featuremanifest
} // namespace insight
