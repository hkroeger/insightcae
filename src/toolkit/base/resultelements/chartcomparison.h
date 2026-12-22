#ifndef INSIGHT_CHARTCOMPARISON_H
#define INSIGHT_CHARTCOMPARISON_H

#include "toolkit_export.h"

#include "base/resultelements/chart.h"

#include <memory>
#include <string>
#include <vector>

namespace insight {
namespace chartcomparison {


/**
 * @brief The CurveAppearance struct
 * colour and line/point style of a plot curve,
 * as far as they can be determined from its plot command or style.
 */
struct TOOLKIT_EXPORT CurveAppearance
{
    /**
     * colour specification, "auto" if gnuplot chooses it
     */
    std::string color;

    /**
     * canonical style: with-type (l/p/lp/...) plus dash and point type
     */
    std::string style;

    bool withLines = true;
    bool withPoints = false;
};

TOOLKIT_EXPORT CurveAppearance appearance(const PlotCurve& pc);


/**
 * tokenize a gnuplot plot specification. Quoted strings are kept as one token (including quotes).
 */
TOOLKIT_EXPORT std::vector<std::string> tokenizePlotCommand(const std::string& cmd);


enum class Mode { Combined, SideBySide };

/**
 * how curves of different sets are told apart in a combined chart
 */
enum class Distinguish { ByColor, ByDashType };


struct TOOLKIT_EXPORT Classification
{
    size_t maxCurves = 0;

    /**
     * every chart has at most one colour
     */
    bool singleColor = true;

    /**
     * every chart has only one line style
     */
    bool singleStyle = true;

    Mode defaultMode = Mode::Combined;
    Distinguish distinguish = Distinguish::ByColor;
};


/**
 * @brief classify
 * @param charts
 * the compared charts, null for absent ones
 * @param sideBySideThreshold
 * above this number of curves per chart, side by side is the default
 */
TOOLKIT_EXPORT Classification classify(
    const std::vector<const ChartData*>& charts,
    size_t sideBySideThreshold = 6 );


/**
 * remove characters which would break the legend in gnuplot (incl. LaTeX terminal) or matplotlib
 */
TOOLKIT_EXPORT std::string legendSafeLabel(const std::string& label);


/**
 * @brief restyledCurve
 * the curve from compared set setIndex for a combined chart:
 * coloured or dashed according to the set and with the set label appended to its legend title.
 */
TOOLKIT_EXPORT PlotCurve restyledCurve(
    const PlotCurve& pc,
    size_t setIndex,
    Distinguish d,
    const std::string& setLabel );


/**
 * @brief combinedChart
 * all curves of all charts in one chart
 * @param charts
 * null for absent charts
 * @param labels
 * one label per chart
 */
TOOLKIT_EXPORT std::unique_ptr<Chart> combinedChart(
    const std::vector<const Chart*>& charts,
    const std::vector<std::string>& labels,
    Distinguish d );


/**
 * @brief alignedCharts
 * copies of the charts, all with the same x- and y-range
 * (from the data of all curves, or from an explicit range statement in the
 * addinit of the first chart which has one).
 * Null entries stay null.
 */
TOOLKIT_EXPORT std::vector<std::unique_ptr<Chart> > alignedCharts(
    const std::vector<const Chart*>& charts );


} // namespace chartcomparison
} // namespace insight

#endif // INSIGHT_CHARTCOMPARISON_H
