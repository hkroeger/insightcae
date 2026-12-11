#include "base/resultset.h"
#include "base/resultsetcomparison.h"
#include "base/resultelements/chartcomparison.h"
#include "base/resultelements/resultsection.h"
#include "base/resultelements/scalarresult.h"

#include <iostream>

using namespace insight;
using namespace insight::chartcomparison;

namespace {

int nFailed=0;

void check(bool ok, const std::string& what)
{
    std::cout<<(ok?"ok:     ":"FAILED: ")<<what<<std::endl;
    if (!ok) ++nFailed;
}

template<class T>
void checkEqual(const T& actual, const T& expected, const std::string& what)
{
    bool ok = (actual==expected);
    if (!ok)
        std::cout<<"  expected \""<<expected<<"\", got \""<<actual<<"\""<<std::endl;
    check(ok, what);
}

PlotCurve curve(const std::string& label, const std::string& cmd)
{
    return PlotCurve(std::vector<double>{0., 1., 2.}, {1., 2., 4.}, label, cmd);
}

std::string childNames(const ComparisonNode& n)
{
    std::string s;
    for (const auto& c: n.children) s += (s.empty()?"":",")+c->name;
    return s;
}

}


int main(int, char*[])
{
    // ------------------------------------------------------------ appearance
    {
        auto a = appearance(curve("c", "w l lt 1 lc 4 lw 2 t '$\\delta_3$'"));
        checkEqual<std::string>(a.color, "4", "lc colour");
        check(a.withLines && !a.withPoints, "lines style");

        auto b = appearance(curve("c", "w p lt 2 t 'x'"));
        checkEqual<std::string>(b.color, "lt 2", "colour from lt");
        check(!b.withLines && b.withPoints, "points style");

        checkEqual<std::string>(appearance(curve("c", "w l")).color, "auto", "auto colour");
        checkEqual<std::string>(
            appearance(curve("c", "w l lc rgb '#ff0000' t 'a b'")).color,
            "rgb '#ff0000'", "rgb colour" );

        auto lp = appearance(curve("c", "w lp lt 1 lc 1 lw 2 pt 7 t 'speed-up'"));
        check(lp.withLines && lp.withPoints, "linespoints style");

        PlotCurve sc(arma::mat({0.,1.}).t(), arma::mat({1.,2.}).t(), "s", PlotCurveStyle().lc(3).wl(true).wp(false));
        auto s = appearance(sc);
        checkEqual<std::string>(s.color, "3", "style-based colour");
        check(s.withLines && !s.withPoints, "style-based lines");
    }

    // ------------------------------------------------------------ classification
    {
        ChartData one{"x", "y", {curve("a", "w l t 'A'")}, ""};
        auto c = classify({&one, &one});
        check(c.singleColor && c.defaultMode==Mode::Combined
              && c.distinguish==Distinguish::ByColor, "single curve: combined by colour");

        ChartData twoColors{"x", "y", {curve("a", "w l lc 1"), curve("b", "w l lc 2")}, ""};
        c = classify({&twoColors, &twoColors});
        check(!c.singleColor && c.singleStyle && c.defaultMode==Mode::Combined
              && c.distinguish==Distinguish::ByDashType, "one style, several colours: combined by dash type");

        ChartData autoColors{"x", "y", {curve("a", "w l"), curve("b", "w l")}, ""};
        c = classify({&autoColors});
        check(!c.singleColor, "automatic colours of several curves count as different");

        ChartData mixed{"x", "y", {curve("a", "w l lc 1"), curve("b", "w p lc 2")}, ""};
        c = classify({&mixed, nullptr});
        check(c.defaultMode==Mode::SideBySide, "several colours and styles: side by side");

        ChartData many{"x", "y", {}, ""};
        for (int i=0; i<7; ++i) many.plc_.push_back(curve("c", "w l lc 1"));
        c = classify({&many, &many});
        check(c.maxCurves==7 && c.defaultMode==Mode::SideBySide, "many curves: side by side");
    }

    // ------------------------------------------------------------ restyling
    {
        auto r = restyledCurve(curve("crv", "w l lt 1 lc 4 lw 2 t 'Axial'"), 1, Distinguish::ByColor, "run_B");
        checkEqual<std::string>(r.plotcmd_, "w l lt 1 lw 2 lc rgb '#0082c8' t 'Axial [run-B]'", "restyle by colour");

        r = restyledCurve(curve("crv", "w l lc 2 dt 1"), 2, Distinguish::ByDashType, "c");
        checkEqual<std::string>(r.plotcmd_, "w l lc 2 dt 3 t 'crv [c]'", "restyle by dash type, title added");

        r = restyledCurve(curve("crv", "w p pt 3 t \"P\""), 0, Distinguish::ByDashType, "a");
        checkEqual<std::string>(r.plotcmd_, "w p pt 7 t \"P [a]\"", "points get point type");

        r = restyledCurve(curve("crv", "w l not"), 0, Distinguish::ByColor, "a");
        checkEqual<std::string>(r.plotcmd_, "w l not lc rgb '#e6194b'", "notitle kept");

        r = restyledCurve(curve("crv", "w l notitle"), 0, Distinguish::ByColor, "a");
        checkEqual<std::string>(r.plotcmd_, "w l notitle lc rgb '#e6194b'", "notitle (long) kept");

        PlotCurve sc(arma::mat({0.,1.}).t(), arma::mat({1.,2.}).t(), "s_1", PlotCurveStyle().wl(true).wp(false));
        auto rs = restyledCurve(sc, 1, Distinguish::ByDashType, "b");
        check(rs.style_.dashType_==2 && rs.style_.title_=="s-1 [b]", "style-based restyle");
    }

    // ------------------------------------------------------------ combined / aligned charts
    {
        Chart c1("x", "y", {curve("a", "w l t 'A'")}, "c1", "", "set grid;");
        Chart c2("x", "y", {PlotCurve(std::vector<double>{0., 10.}, {-1., 3.}, "a", "w l t 'A'")}, "c2", "");

        auto cc = combinedChart({&c1, nullptr, &c2}, {"a", "b", "c"}, Distinguish::ByColor);
        check(cc && cc->chartData()->plc_.size()==2, "combined chart has curves of present charts");
        checkEqual<std::string>(cc->chartData()->plc_[1].plotcmd_, "w l lc rgb '#3cb44b' t 'A [c]'", "combined uses set index for colour");

        auto al = alignedCharts({&c1, nullptr, &c2});
        check(al.size()==3 && !al[1], "aligned keeps absent entries");
        // x: 0..10, y: -1..4 (+zero line), 5% margin
        checkEqual<std::string>(al[0]->chartData()->addinit_,
                                "set grid; set xrange [-0.5:10.5]; set yrange [-1.25:4.25]",
                                "common ranges appended");
        checkEqual<std::string>(al[2]->chartData()->addinit_,
                                "set xrange [-0.5:10.5]; set yrange [-1.25:4.25]",
                                "common ranges for empty addinit");

        Chart c3("x", "y", {curve("a", "w l")}, "c3", "", "set yrange [0:100]");
        auto al2 = alignedCharts({&c1, &c3});
        checkEqual<std::string>(al2[0]->chartData()->addinit_,
                                "set grid; set xrange [-0.1:2.1]; set yrange [0:100]",
                                "explicit range taken over");
    }

    // ------------------------------------------------------------ unified ToC
    {
        ResultSet r1(nullptr, "A", ""), r2(nullptr, "B", "");

        auto& s1 = r1.insert<ResultSection>("sec", "Section");
        s1.setOrder(1);
        s1.insert<ScalarResult>("p", 1., "", "", "").setOrder(1);
        s1.insert<ScalarResult>("q", 2., "", "", "").setOrder(2);
        r1.insert<ScalarResult>("onlyA", 3., "", "", "").setOrder(2);

        auto& s2 = r2.insert<ResultSection>("sec", "Section");
        s2.setOrder(1);
        s2.insert<ScalarResult>("p", 1., "", "", "").setOrder(1);
        s2.insert<ScalarResult>("new", 5., "", "", "").setOrder(2);
        s2.insert<ScalarResult>("q", 2., "", "", "").setOrder(3);
        r2.insert<ScalarResult>("onlyB", 4., "", "", "").setOrder(3);

        auto root = buildComparisonTree({&r1, &r2});
        checkEqual<std::string>(childNames(*root), "sec,onlyA,onlyB", "top level merged");
        const auto& sec = *root->children[0];
        check(sec.presentIn(0) && sec.presentIn(1), "section present in both");
        checkEqual<std::string>(childNames(sec), "p,new,q", "new element inserted after its predecessor");
        check(!sec.children[1]->presentIn(0) && sec.children[1]->presentIn(1), "presence flags");
        checkEqual<std::string>(sec.children[2]->path, "sec/q", "path");
        check(root->children[1]->nPresent()==1, "element of single set");
    }

    // ------------------------------------------------------------ labels
    {
        auto l = distinguishingLabels({"/a/run1/result.isr", "/a/run2/result.isr", "/b/other.isr"});
        checkEqual<std::string>(l[0], "run1/result", "label disambiguated 1");
        checkEqual<std::string>(l[1], "run2/result", "label disambiguated 2");
        checkEqual<std::string>(l[2], "other", "unique stem kept");
    }

    std::cout<<(nFailed ? "FAILED" : "PASSED")<<std::endl;
    return nFailed ? 1 : 0;
}
