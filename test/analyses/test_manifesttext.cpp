/*
 * unit test of the line based manifest editing (ManifestText) and the
 * directive serializers, which are used by the GUI of isAnalysisFeatureManifest
 */

#include "featuremanifest.h"

#include "boost/filesystem.hpp"

#include <iostream>

using namespace insight::featuremanifest;
namespace fs = boost::filesystem;

namespace {

int failures=0;

void expect(bool ok, const std::string& what)
{
    if (!ok)
    {
        std::cerr << "FAILED: " << what << std::endl;
        ++failures;
    }
}

void expectEq(const std::string& a, const std::string& b, const std::string& what)
{
    if (a!=b)
    {
        std::cerr << "FAILED: " << what << "\n  got:      [" << a << "]\n  expected: [" << b << "]" << std::endl;
        ++failures;
    }
}

Manifest parse(const std::string& text, Diagnostics& d)
{
    return parseManifestText(text, fs::path("/tmp/x/Test.features"), d);
}

}


int main()
{
    const std::string text =
        "# header comment\n"
        "analysis \"Dummy Analysis\"\n"
        "library  dummies\n"
        "base     DummyAnalysis.base.ist   # coarse\n"
        "\n"
        "feature anArray          \"#0\" \"#1\" \"#2\"\n"
        "feature selsubset        one two   # NEW [selectablesubset] default=one\n"
        "feature emitError        false true\n"
        "ignore  some/* other/path  reason=\"not relevant\"   # STALE\n"
        "\n"
        "exclude  emitError=true  reason=\"throws by design\"\n"
        "\n"
        "reference \"pi\" executionTime=2\n"
        "expect    \"pi\" geometry/pi  3.14159265  abs=1e-6\n";

    // comment splitting
    {
        std::string d, c;
        ManifestText::splitComment("feature a \"#1\" #2   # NEW x", d, c);
        expectEq(d, "feature a \"#1\" #2", "splitComment directive");
        expectEq(c, "NEW x", "splitComment comment");
        ManifestText::splitComment("value x \"a # b\"", d, c);
        expectEq(d, "value x \"a # b\"", "splitComment: # inside quotes");
        expectEq(c, "", "splitComment: no comment");
        expectEq(ManifestText::withoutMarkers("NEW [bool] default=false"), "[bool] default=false", "withoutMarkers NEW");
        expectEq(ManifestText::withoutMarkers("old comment   # STALE"), "old comment", "withoutMarkers appended STALE");
        expectEq(ManifestText::withoutMarkers("STALE"), "", "withoutMarkers STALE only");
        expectEq(ManifestText::withoutMarkers("NEWS of the day"), "NEWS of the day", "withoutMarkers keeps other words");
    }

    Diagnostics d0;
    auto m=parse(text, d0);
    expect(m.markerLines.size()==2, "two marker lines");

    // edit a feature line: restrict the values, keep the comment
    {
        ManifestText mt(text);
        const Entry* sel=nullptr;
        for (const auto& e: m.entries) if (e.path=="selsubset") sel=&e;
        expect(sel!=nullptr, "selsubset entry");
        Entry e=*sel;
        e.values={"two"};
        e.restrictReason="one is the default and tested everywhere";
        mt.replaceDirective(e.loc.line, entryLine(e));
        auto l=mt.lines[e.loc.line-1];
        expectEq(l, "feature selsubset two restrict=\"one is the default and tested everywhere\"   # [selectablesubset] default=one",
                 "replaced feature line");

        Diagnostics d;
        auto m2=parse(mt.text(), d);
        expect(d.errors.empty(), "edited text parses");
        bool found=false;
        for (const auto& x: m2.entries)
            if (x.path=="selsubset")
            {
                found=true;
                expect(x.values==std::vector<std::string>{"two"}, "edited values");
                expectEq(x.restrictReason, "one is the default and tested everywhere", "restrict reason");
            }
        expect(found, "edited entry present");
        expect(m2.markerLines.size()==1, "NEW marker removed by the edit");
        expectEq(mt.lines[3], "base     DummyAnalysis.base.ist   # coarse", "other lines unchanged");
    }

    // remove all markers
    {
        ManifestText mt(text);
        int n=mt.removeAllMarkers();
        expect(n==2, "two markers removed");
        Diagnostics d;
        auto m2=parse(mt.text(), d);
        expect(m2.markerLines.empty(), "no marker lines left");
        expectEq(mt.lines[8], "ignore  some/* other/path  reason=\"not relevant\"", "STALE-only comment dropped");
    }

    // add directives into their sections
    {
        ManifestText mt(text);
        Rule r;
        r.kind=Rule::Interact;
        r.paths={"anArray", "selsubset"};
        int ln=mt.addDirective(ruleLine(r));
        expect(ln==12, "interact after the last rule (line "+std::to_string(ln)+")");

        Entry e;
        e.type=Entry::Value;
        e.path="mesh/nlayer";
        e.values={"0", "2"};
        ln=mt.addDirective(entryLine(e));
        expect(ln==10, "value after the last classification line (line "+std::to_string(ln)+")");

        Rule reg;
        reg.kind=Rule::Regression;
        reg.label="broke once";
        Condition c; c.path="anArray"; c.values={"#2"};
        reg.conditions={c};
        mt.addDirective(ruleLine(reg));

        Check chk;
        chk.script="/tmp/x/checks/foo.sh";
        chk.scope="eval";
        ln=mt.addDirective(checkLine(chk, "/tmp/x"));
        expectEq(mt.lines[ln-1], "check script=checks/foo.sh scope=eval", "check line, relative script");
        expect(mt.lines[ln-2].empty(), "empty line before a new section");

        Diagnostics d;
        auto m2=parse(mt.text(), d);
        for (const auto& er: d.errors) std::cerr << "  " << er << std::endl;
        expect(d.errors.empty(), "text with added directives parses");
        int nInteract=0, nReg=0;
        for (const auto& rr: m2.rules)
        {
            if (rr.kind==Rule::Interact) ++nInteract;
            if (rr.kind==Rule::Regression)
            {
                ++nReg;
                expectEq(rr.label, "broke once", "regression name");
            }
        }
        expect(nInteract==1 && nReg==1, "added rules parsed");
        expect(m2.checks.size()==1 && m2.checks[0].scope=="eval", "added check parsed");
    }

    // round trip of the serializers
    {
        Diagnostics d;
        auto mt=ManifestText(text);
        for (const auto& r: m.rules) mt.replaceDirective(r.loc.line, ruleLine(r));
        for (const auto& r: m.references) mt.replaceDirective(r.loc.line, referenceLine(r, "/tmp/x"));
        for (const auto& x: m.expectations) mt.replaceDirective(x.loc.line, expectLine(x));
        for (const auto& e: m.entries) mt.replaceDirective(e.loc.line, entryLine(e), false);
        auto m2=parse(mt.text(), d);
        expect(d.errors.empty(), "round trip parses");
        expect(m2.entries.size()==m.entries.size(), "round trip entries");
        for (size_t i=0; i<m.entries.size() && i<m2.entries.size(); ++i)
            expect(m.entries[i].values==m2.entries[i].values, "round trip values of "+m.entries[i].path);
        expect(m2.rules.size()==1 && m2.rules[0].label=="throws by design", "round trip exclude");
        expect(m2.expectations.size()==1 && m2.expectations[0].value==3.14159265
               && m2.expectations[0].absTol==1e-6, "round trip expect");
        expectEq(mt.lines[13], "expect    pi geometry/pi 3.14159265 abs=1e-06", "expect line");
        expect(m2.markerLines.size()==2, "markers kept with dropMarkers=false");
    }

    // remove a line
    {
        ManifestText mt(text);
        mt.removeLine(8);
        Diagnostics d;
        auto m2=parse(mt.text(), d);
        expect(m2.entries.size()==m.entries.size()-1, "line removed");
    }

    // structured diagnostics
    {
        Diagnostics d;
        parse("analysis X\nlibrary y\nfoo bar\n", d);
        expect(d.items.size()==1 && d.items[0].loc.line==3
               && d.items[0].severity==Diagnostics::Item::Error, "diagnostic item with line");
    }

    // inheritance: derived ignore lines and entries override inherited entries
    {
        Diagnostics d;
        auto base=parse(
            "abstract Base\n"
            "feature run/potentialinit false true\n"
            "feature eval/a false true\n"
            "feature eval/b false true\n"
            "feature keep x y\n", d);
        auto derived=parse(
            "analysis X\nlibrary y\ninherits Base\n"
            "ignore run/potentialinit reason=hidden\n"
            "ignore eval/* reason=hidden\n"
            "feature eval/b true\n"
            "feature keep x\n", d);
        expect(d.errors.empty(), "inheritance manifests parse");
        std::map<std::string, Entry> entries;
        mergeInheritedEntries(entries, base);
        expect(entries.size()==4, "base entries merged");
        mergeInheritedEntries(entries, derived);
        expect(!entries.count("run/potentialinit"), "derived ignore removes inherited entry");
        expect(!entries.count("eval/a"), "derived glob ignore removes inherited entry");
        expect(entries.count("eval/b") && entries["eval/b"].values.size()==1, "own entry kept despite own glob ignore");
        expect(entries.count("keep") && entries["keep"].values.size()==1, "derived entry overrides inherited one");
    }

    if (failures)
    {
        std::cerr << failures << " failures" << std::endl;
        return 1;
    }
    std::cout << "PASSED" << std::endl;
    return 0;
}
