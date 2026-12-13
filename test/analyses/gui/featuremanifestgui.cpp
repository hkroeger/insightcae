#include "featuremanifestgui.h"
#include "manifestsession.h"
#include "iqfeaturemanifestwindow.h"
#include "iqmanifesteditor.h"
#include "iqconfigurationspanel.h"
#include "iqmanifestdialogs.h"

#include "insightcaeapplication.h"

#include "base/exception.h"

#include "boost/filesystem.hpp"
#include "boost/algorithm/string.hpp"

#include <iostream>

#include <QTimer>
#include <QApplication>

namespace fs = boost::filesystem;

namespace insight {
namespace featuremanifest {

namespace {


int errorCount(const ManifestSession& s)
{
    int n=0;
    for (const auto& i: s.diagnostics().items)
        if (i.severity==Diagnostics::Item::Error) ++n;
    return n;
}


void printErrors(const ManifestSession& s)
{
    for (const auto& i: s.diagnostics().items)
        if (i.severity==Diagnostics::Item::Error)
            std::cout << "  error: " << i.loc.str() << i.message << std::endl;
}


/**
 * curation steps through the editor functions on a copy of the manifest
 */
int selftest(IQFeatureManifestWindow& w, const fs::path& manifest)
{
    int failures=0;
    auto check=[&](bool ok, const std::string& what)
    {
        std::cout << (ok ? "ok:     " : "FAILED: ") << what << std::endl;
        if (!ok) ++failures;
        return ok;
    };

    // work on a copy: the edits are saved and the configurations written
    auto tmp=fs::temp_directory_path()/fs::unique_path("featuremanifest-guitest-%%%%%%");
    fs::create_directories(tmp);
    for (fs::directory_iterator i(manifest.parent_path()), e; i!=e; ++i)
        if (fs::is_regular_file(i->status()))
            fs::copy_file(i->path(), tmp/i->path().filename());
    auto copy=tmp/manifest.filename();
    std::cout << "selftest on " << copy.string() << std::endl;

    auto* ed=w.openManifest(copy);
    if (!check(ed!=nullptr, "manifest opened")) return 1;
    auto& s=ed->session();
    if (!check(s.effective()!=nullptr, "manifest resolved")) { printErrors(s); return 1; }
    int e0=errorCount(s);
    if (!check(e0==0, "manifest without errors")) { printErrors(s); return 1; }

    // 1. a classified switch: remove its line, classify it again
    std::string path;
    std::vector<std::string> available;
    for (const auto& r: s.rows())
    {
        if (r.status==FeatureRow::Classified && r.isSwitch && r.entry->type==Entry::Feature
            && !r.entry->open && r.entry->restrictReason.empty()
            && r.availableValues.size()>=2 && r.parent.empty() && !r.marked)
        {
            path=r.path;
            available=r.availableValues;
            break;
        }
    }
    if (!check(!path.empty(), "found a classified switch")) return 1;
    std::cout << "        using " << path << std::endl;

    ed->removeLineOf(path);
    {
        auto* r=s.row(path);
        check(r && r->status==FeatureRow::Unclassified, "line removed: switch is unclassified");
        check(errorCount(s)==e0+1, "unclassified switch is an error");
    }
    ed->classifyAsFeature(path);
    {
        auto* r=s.row(path);
        check(r && r->status==FeatureRow::Classified && r->entry && r->entry->values==available,
              "classified again with all values");
        check(errorCount(s)==e0, "no errors after classification");
    }

    // 2. a rule
    size_t nRules=s.manifest()->rules.size();
    Rule rule;
    rule.kind=Rule::Exclude;
    rule.label="selftest exclusion";
    Condition c;
    c.path=path;
    c.values={available.back()};
    rule.conditions={c};
    auto line=ruleLine(rule);
    ed->modify([&](ManifestText& mt) { mt.addDirective(line); });
    check(s.manifest()->rules.size()==nRules+1, "exclude rule added");
    check(errorCount(s)==e0, "no errors after adding the rule");
    if (failures) printErrors(s);

    // 3. markers
    ed->modify([&](ManifestText& mt)
    {
        for (int i=1; i<=int(mt.lines.size()); ++i)
        {
            std::string d, cm;
            ManifestText::splitComment(mt.lines[i-1], d, cm);
            if (boost::starts_with(d, "feature "+path+" "))
            {
                // as "update" writes it
                mt.lines[i-1]=d+"   # NEW "+cm;
                break;
            }
        }
    });
    check(s.manifest()->markerLines.size()==1 && errorCount(s)==e0+1, "NEW marker is an error");
    ed->modify([](ManifestText& mt) { mt.removeAllMarkers(); });
    check(s.manifest()->markerLines.empty() && errorCount(s)==e0, "markers removed");

    // 4. dialogs: their default output for existing lines
    {
        auto* r=s.row(path);
        IQFeatureEntryDialog fd(*r, IQFeatureEntryDialog::AsFeature);
        check(fd.mode()==IQFeatureEntryDialog::AsFeature && fd.directive()==entryLine(*r->entry),
              "feature dialog reproduces the line: "+fd.directive());
        IQFeatureEntryDialog id(*r, IQFeatureEntryDialog::AsIgnore);
        check(id.directive()==ignoreLine({path}, ""), "feature dialog, ignore mode: "+id.directive());

        const Rule* added=nullptr;
        for (const auto& rr: s.manifest()->rules)
            if (rr.label==rule.label) added=&rr;
        if (check(added!=nullptr, "added rule parsed"))
        {
            IQRuleDialog rd(Rule::Exclude, *s.effective(), added);
            check(ruleLine(rd.rule())==ruleLine(*added), "rule dialog reproduces the rule: "+ruleLine(rd.rule()));
        }

        IQNewManifestDialog nd(s.context(), "Dummy Parameter Study");
        check(nd.analysis()=="Dummy Parameter Study" && nd.library()=="dummies"
              && nd.file().filename()=="DummyParameterStudy.features",
              "new manifest dialog defaults: "+nd.library()+" "+nd.file().string());
        auto text=generateSkeleton(nd.analysis(), nd.library(), nd.inherits(), s.context().repo, s.context().mi);
        Diagnostics d;
        parseManifestText(text, tmp/"DummyParameterStudy.features", d);
        check(d.errors.empty(), "generated skeleton parses");
    }

    // parameter sets for the workbench
    {
        auto files=ed->parameterSetFiles();
        bool base=false, alt=false;
        for (const auto& f: files)
        {
            if (f.role=="base" && fs::exists(f.file) && f.line>0) base=true;
            if (f.role=="alternatives" && fs::exists(f.file) && f.line>0) alt=true;
        }
        check(base && alt, "base and alternatives parameter sets found ("+std::to_string(files.size())+" files)");
    }

    // 5. configurations
    auto* cp=ed->configurationsPanel();
    cp->regenerate();
    const Configuration* neg=nullptr;
    for (const auto& cfg: cp->configurations().configurations)
        if (cfg.kind=="negative" && cfg.label==rule.label) neg=&cfg;
    check(neg!=nullptr, "negative configuration of the rule generated");
    check(ed->save(), "manifest saved");
    check(!s.isModified(), "no modification after saving");
    check(cp->writeConfigs(), ".configs written");
    check(s.configsState()==ConfigsState::UpToDate, ".configs up to date");
    {
        Diagnostics d;
        auto m=parseManifest(copy, d);
        check(d.errors.empty() && m.rules.size()==nRules+1, "saved manifest parses");
    }

    // 6. run the first positive configuration and the original negative ones
    std::vector<std::string> ids;
    for (const auto& cfg: cp->configurations().configurations)
    {
        if (cfg.kind=="positive" && ids.empty()) ids.push_back(cfg.id);
        if (cfg.kind=="negative" && cfg.label!=rule.label) ids.push_back(cfg.id);
    }
    if (check(!ids.empty(), "configurations to run"))
    {
        auto bad=cp->runAndWait(ids, 1200);
        check(bad.empty(), "runs passed: "+boost::join(ids, " ")
                           +(bad.empty() ? std::string() : " (failed: "+boost::join(bad, " ")+")"));
    }

    if (failures==0)
    {
        w.close();
        fs::remove_all(tmp);
        std::cout << "PASSED" << std::endl;
        return 0;
    }
    std::cout << failures << " failures, files kept in " << tmp.string() << std::endl;
    return 1;
}


} // anonymous namespace




int runFeatureManifestGui(int argc, char* argv[], const GuiOptions& opts)
{
    InsightCAEApplication app(argc, argv, "isAnalysisFeatureManifest");

    ManifestContext ctx;
    ctx.registrations=opts.registrations;
    ctx.verbose=opts.verbose;
    ctx.mi=ModuleInfo::fromLoader();
    ctx.reload();

    IQFeatureManifestWindow w(ctx);

    if (opts.selftest)
    {
        if (opts.manifests.empty())
            throw insight::Exception("--selftest needs a manifest");
        return selftest(w, opts.manifests.front());
    }

    for (const auto& m: opts.manifests)
        w.openManifest(m);
    w.show();
    if (!opts.screenshot.empty())
    {
        if (opts.screenshotSetup.find("check")!=std::string::npos)
            w.checkAll();
        if (opts.screenshotSetup.find("configs")!=std::string::npos && w.editorCount())
            w.editor(0)->showConfigurations();
        QTimer::singleShot(1500, &w, [&w, &opts]()
        {
            w.grab().save(QString::fromStdString(opts.screenshot.string()));
            if (opts.screenshotSetup.find("configs")!=std::string::npos && w.editorCount())
            {
                // the panel alone, at a usable size
                auto* cp=w.editor(0)->configurationsPanel();
                auto* p=cp->parentWidget();
                cp->setParent(nullptr);
                cp->resize(1300, 600);
                cp->show();
                QApplication::processEvents();
                auto f=opts.screenshot;
                f.replace_extension();
                cp->grab().save(QString::fromStdString(f.string()+"-configs.png"));
                cp->setParent(p);
            }
            QApplication::exit(0);
        });
    }
    return app.exec();
}


} // namespace featuremanifest
} // namespace insight
