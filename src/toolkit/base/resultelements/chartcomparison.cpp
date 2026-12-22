#include "chartcomparison.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

#include "boost/algorithm/string.hpp"
#include "boost/format.hpp"
#include "boost/regex.hpp"

namespace insight {
namespace chartcomparison {


namespace {


const std::vector<std::string> setColors = {
    "#e6194b", "#0082c8", "#3cb44b", "#f58231", "#911eb4",
    "#008080", "#aa6e28", "#800000", "#000080", "#808080"
};

const std::vector<int> setPointTypes = { 7, 5, 9, 11, 13, 4, 6, 8, 10, 12 };


bool isAbbrev(const std::string& tok, const std::string& full, size_t minLen)
{
    return tok.size()>=minLen
           && tok.size()<=full.size()
           && full.compare(0, tok.size(), tok)==0;
}

bool isQuoted(const std::string& tok)
{
    return tok.size()>=2
           && (tok.front()=='\'' || tok.front()=='"')
           && tok.back()==tok.front();
}


struct TokenRange
{
    size_t begin = std::string::npos, end = std::string::npos;
    bool found() const { return begin!=std::string::npos; }
};


/**
 * positions of the style-relevant parts of a gnuplot plot specification
 */
struct ParsedPlotCommand
{
    std::vector<std::string> tok;

    TokenRange with, lc, lt, dt, pt, title;
    bool notitle = false;
    std::string withType;

    ParsedPlotCommand(const std::string& cmd)
        : tok(tokenizePlotCommand(cmd))
    {
        for (size_t i=0; i<tok.size(); ++i)
        {
            const auto& t=tok[i];
            auto argRange = [&](TokenRange& r, size_t nArgs=1)
            {
                r.begin=i;
                r.end=std::min(tok.size(), i+1+nArgs);
                i=r.end-1;
            };

            if (isAbbrev(t, "with", 1))
            {
                argRange(with);
                if (with.end>with.begin+1) withType=tok[with.begin+1];
            }
            else if (t=="lc" || isAbbrev(t, "linecolor", 5))
            {
                size_t n=1;
                if (i+1<tok.size())
                {
                    const auto& a=tok[i+1];
                    if (isAbbrev(a, "rgbcolor", 3)) n=2;
                    else if (isAbbrev(a, "palette", 3))
                    {
                        n=1;
                        if (i+2<tok.size() && (tok[i+2]=="frac" || tok[i+2]=="cb")) n=3;
                        else if (i+2<tok.size() && tok[i+2]=="z") n=2;
                    }
                }
                argRange(lc, n);
            }
            else if (t=="lt" || isAbbrev(t, "linetype", 5)) argRange(lt);
            else if (t=="dt" || isAbbrev(t, "dashtype", 5)) argRange(dt);
            else if (t=="pt" || isAbbrev(t, "pointtype", 6)) argRange(pt);
            else if (t=="not" || isAbbrev(t, "notitle", 4))
            {
                notitle=true;
                title.begin=i; title.end=i+1;
            }
            else if (isAbbrev(t, "title", 1)) argRange(title);
            else if ( t=="lw" || isAbbrev(t, "linewidth", 5)
                     || t=="ps" || isAbbrev(t, "pointsize", 6)
                     || isAbbrev(t, "using", 1) || isAbbrev(t, "axes", 4)
                     || isAbbrev(t, "smooth", 1) || isAbbrev(t, "index", 1)
                     || isAbbrev(t, "every", 2) )
            {
                TokenRange dummy;
                argRange(dummy);
            }
        }
    }

    std::string lineType() const
    {
        if (!withType.empty())
        {
            if (isAbbrev(withType, "lines", 1)) return "l";
            if (isAbbrev(withType, "points", 1)) return "p";
            if (withType=="lp" || isAbbrev(withType, "linespoints", 6)) return "lp";
            return withType;
        }
        return "p"; // gnuplot default for data
    }

    std::string arg(const TokenRange& r) const
    {
        std::string a;
        if (r.found())
            for (size_t i=r.begin+1; i<r.end; ++i)
                a += (a.empty()?"":" ")+tok[i];
        return a;
    }

    std::string join(const std::vector<TokenRange>& skip) const
    {
        std::string res;
        for (size_t i=0; i<tok.size(); ++i)
        {
            bool skipped=false;
            for (const auto& s: skip)
                if (s.found() && i>=s.begin && i<s.end) skipped=true;
            if (!skipped)
                res += (res.empty()?"":" ")+tok[i];
        }
        return res;
    }
};


struct AxisRange
{
    double lo = std::numeric_limits<double>::max();
    double hi = -std::numeric_limits<double>::max();
    void add(double v)
    {
        if (std::isfinite(v)) { lo=std::min(lo, v); hi=std::max(hi, v); }
    }
    bool valid() const { return lo<=hi; }
};


std::string appendTitleSuffix(const std::string& quotedTitle, const std::string& suffix)
{
    auto q=quotedTitle.front();
    return quotedTitle.substr(0, quotedTitle.size()-1) + suffix + q;
}


bool usesSecondYAxis(const PlotCurve& pc)
{
    if (pc.plotcmd_.empty()) return pc.style_.ax_y_==2;
    return boost::icontains(pc.plotcmd_, "x1y2") || boost::icontains(pc.plotcmd_, "x2y2");
}


}




std::vector<std::string> tokenizePlotCommand(const std::string& cmd)
{
    std::vector<std::string> tok;
    std::string cur;
    char quote=0;
    for (char c: cmd)
    {
        if (quote)
        {
            cur+=c;
            if (c==quote) quote=0;
        }
        else if (c=='\'' || c=='"')
        {
            cur+=c;
            quote=c;
        }
        else if (std::isspace(static_cast<unsigned char>(c)))
        {
            if (!cur.empty()) { tok.push_back(cur); cur.clear(); }
        }
        else
            cur+=c;
    }
    if (!cur.empty()) tok.push_back(cur);
    return tok;
}




CurveAppearance appearance(const PlotCurve& pc)
{
    CurveAppearance a;

    if (pc.plotcmd_.empty())
    {
        const auto& st=pc.style_;
        a.color = st.color_<0 ? "auto" : std::to_string(st.color_);
        a.withLines=st.withLines_;
        a.withPoints=st.withPoints_;
        a.style = std::string(st.withLines_?"l":"") + (st.withPoints_?"p":"")
                  + " dt" + std::to_string(st.dashType_);
    }
    else
    {
        ParsedPlotCommand p(pc.plotcmd_);
        if (p.lc.found())
            a.color=p.arg(p.lc);
        else if (p.lt.found())
            a.color="lt "+p.arg(p.lt);
        else
            a.color="auto";

        auto lt=p.lineType();
        a.withLines = (lt!="p");
        a.withPoints = (lt=="p" || lt=="lp");
        a.style = lt + " dt" + p.arg(p.dt) + " pt" + p.arg(p.pt);
    }
    return a;
}




Classification classify(
    const std::vector<const ChartData*>& charts,
    size_t sideBySideThreshold )
{
    Classification c;

    for (const auto* cd: charts)
    {
        if (!cd) continue;

        c.maxCurves=std::max(c.maxCurves, cd->plc_.size());

        std::set<std::string> colors, styles;
        int nAuto=0;
        for (const auto& pc: cd->plc_)
        {
            auto a=appearance(pc);
            if (a.color=="auto") ++nAuto; else colors.insert(a.color);
            styles.insert(a.style);
        }
        // gnuplot assigns a different colour to each curve without explicit colour
        size_t nColors = colors.size() + nAuto;

        if (nColors>1) c.singleColor=false;
        if (styles.size()>1) c.singleStyle=false;
    }

    c.distinguish = c.singleColor ? Distinguish::ByColor : Distinguish::ByDashType;

    if (c.maxCurves>sideBySideThreshold)
        c.defaultMode=Mode::SideBySide;
    else if (c.singleColor || c.singleStyle)
        c.defaultMode=Mode::Combined;
    else
        c.defaultMode=Mode::SideBySide;

    return c;
}




std::string legendSafeLabel(const std::string& label)
{
    std::string r;
    for (char c: label)
    {
        if (std::string("_^%&#$\\{}~'\"`").find(c)!=std::string::npos)
            r+='-';
        else
            r+=c;
    }
    return r;
}




PlotCurve restyledCurve(
    const PlotCurve& pc,
    size_t k,
    Distinguish d,
    const std::string& setLabel )
{
    PlotCurve r(pc);
    std::string suffix = " [" + legendSafeLabel(setLabel) + "]";

    if (pc.plotcmd_.empty())
    {
        auto& st=r.style_;
        if (d==Distinguish::ByColor)
        {
            st.color_ = int(k % 8) + 1;
        }
        else
        {
            if (st.withLines_) st.dashType_ = 1 + int(k % 4);
        }
        st.title_ = (st.title_.empty() ? legendSafeLabel(pc.plaintextlabel()) : st.title_) + suffix;
        return r;
    }

    ParsedPlotCommand p(pc.plotcmd_);

    std::vector<TokenRange> skip;
    std::string add;

    if (d==Distinguish::ByColor)
    {
        skip.push_back(p.lc);
        add += " lc rgb '" + setColors[k % setColors.size()] + "'";
    }
    else
    {
        auto lt=p.lineType();
        bool lines = (lt!="p"), points = (lt=="p" || lt=="lp");
        if (lines)
        {
            skip.push_back(p.dt);
            add += " dt " + std::to_string(1 + k%5);
        }
        if (points)
        {
            skip.push_back(p.pt);
            add += " pt " + std::to_string(setPointTypes[k % setPointTypes.size()]);
        }
    }

    if (!p.notitle)
    {
        skip.push_back(p.title);
        std::string title;
        if (p.title.found() && p.title.end==p.title.begin+2 && isQuoted(p.tok[p.title.begin+1]))
        {
            title = appendTitleSuffix(p.tok[p.title.begin+1], suffix);
        }
        else
        {
            auto l = legendSafeLabel(pc.plaintextlabel());
            title = "'" + (l.empty() ? suffix.substr(1) : l+suffix) + "'";
        }
        add += " t " + title;
    }

    r.plotcmd_ = p.join(skip) + add;
    return r;
}




std::unique_ptr<Chart> combinedChart(
    const std::vector<const Chart*>& charts,
    const std::vector<std::string>& labels,
    Distinguish d )
{
    const Chart* first=nullptr;
    for (const auto* c: charts) if (c) { first=c; break; }
    if (!first) return nullptr;

    PlotCurveList plc;
    plc.include_zero=false;
    for (size_t k=0; k<charts.size(); ++k)
    {
        if (const auto* c = charts[k])
        {
            const auto* cd = c->chartData();
            plc.include_zero = plc.include_zero || cd->plc_.include_zero;
            for (const auto& pc: cd->plc_)
            {
                plc.push_back(restyledCurve(pc, k, d, k<labels.size() ? labels[k] : std::to_string(k)));
            }
        }
    }

    const auto* fcd=first->chartData();
    return std::make_unique<Chart>(
        fcd->xlabel_, fcd->ylabel_, plc,
        first->shortDescription().simpleLatex(),
        first->longDescription().simpleLatex(),
        fcd->addinit_ );
}




std::vector<std::unique_ptr<Chart> > alignedCharts(
    const std::vector<const Chart*>& charts )
{
    // explicit range statements and log axes
    boost::regex reRange(R"(set\s+([xy])r(?:a(?:n(?:g(?:e)?)?)?)?\s*(\[[^\]]*\]))");
    boost::regex reLog(R"(set\s+log\w*\s+([^;]*))");

    std::string explicitRange[2];
    bool logAxis[2]={false, false};
    bool includeZero=false;

    for (const auto* c: charts)
    {
        if (!c) continue;
        const auto& ai=c->chartData()->addinit_;

        for (boost::sregex_iterator i(ai.begin(), ai.end(), reRange), e; i!=e; ++i)
        {
            int ax = ((*i)[1]=="x") ? 0 : 1;
            if (explicitRange[ax].empty())
                explicitRange[ax] = std::string(ax==0?"x":"y")+"range "+(*i)[2];
        }
        for (boost::sregex_iterator i(ai.begin(), ai.end(), reLog), e; i!=e; ++i)
        {
            std::string axes=(*i)[1];
            // "set logscale" without axes means both
            bool noAxisGiven = axes.find_first_of("xy")==std::string::npos;
            if (noAxisGiven || axes.find('x')!=std::string::npos) logAxis[0]=true;
            if (noAxisGiven || axes.find('y')!=std::string::npos) logAxis[1]=true;
        }
        includeZero = includeZero || c->chartData()->plc_.include_zero;
    }

    AxisRange range[2];
    for (const auto* c: charts)
    {
        if (!c) continue;
        for (const auto& pc: c->chartData()->plc_)
        {
            if (pc.xy_.n_rows==0 || pc.xy_.n_cols<2) continue;
            bool y2=usesSecondYAxis(pc);
            for (arma::uword i=0; i<pc.xy_.n_rows; ++i)
            {
                double v[2]={pc.xy_(i,0), pc.xy_(i,1)};
                for (int ax=0; ax<2; ++ax)
                {
                    if (ax==1 && y2) continue;
                    if (logAxis[ax] && !(v[ax]>0.)) continue;
                    range[ax].add(v[ax]);
                }
            }
        }
    }
    if (includeZero && !logAxis[1] && range[1].valid())
        range[1].add(0.);

    std::string statements;
    for (int ax=0; ax<2; ++ax)
    {
        std::string st;
        if (!explicitRange[ax].empty())
        {
            st="set "+explicitRange[ax];
        }
        else if (range[ax].valid())
        {
            double lo=range[ax].lo, hi=range[ax].hi;
            if (logAxis[ax])
            {
                double f = (hi>lo) ? std::pow(hi/lo, 0.05) : 2.;
                lo/=f; hi*=f;
            }
            else
            {
                double m = (hi>lo) ? 0.05*(hi-lo) : (lo!=0. ? 0.05*std::fabs(lo) : 1.);
                lo-=m; hi+=m;
            }
            st=str(boost::format("set %srange [%.10g:%.10g]") % (ax==0?"x":"y") % lo % hi);
        }
        if (!st.empty())
            statements += "; "+st;
    }

    std::vector<std::unique_ptr<Chart> > res;
    for (const auto* c: charts)
    {
        if (!c)
        {
            res.push_back(nullptr);
            continue;
        }
        const auto* cd=c->chartData();
        auto ai=boost::trim_right_copy_if(cd->addinit_, boost::is_any_of("; \t\n"));
        if (ai.empty() && !statements.empty())
            ai=statements.substr(2);
        else
            ai+=statements;

        res.push_back(std::make_unique<Chart>(
            cd->xlabel_, cd->ylabel_, cd->plc_,
            c->shortDescription().simpleLatex(),
            c->longDescription().simpleLatex(),
            ai ));
    }
    return res;
}


} // namespace chartcomparison
} // namespace insight
