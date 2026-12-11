#ifndef IQCHARTCOMPARISONDISPLAY_H
#define IQCHARTCOMPARISONDISPLAY_H

#include "toolkit_gui_export.h"

#include <map>
#include <vector>

#include <QWidget>
#include <QPixmap>
#include <QStringList>

#include "base/resultelements/chartcomparison.h"

class QComboBox;
class QLabel;

namespace insight {


/**
 * @brief The IQChartComparisonDisplay class
 * shows the same chart from several result sets,
 * either combined into one plot or side by side with common axis ranges.
 */
class TOOLKIT_GUI_EXPORT IQChartComparisonDisplay
    : public QWidget
{
    Q_OBJECT

public:
    /**
     * rendered images, shared between displays (rendering is slow)
     */
    typedef std::map<QString, QPixmap> PixmapCache;

    /**
     * mode selected by the user per chart path
     */
    typedef std::map<std::string, chartcomparison::Mode> ModeMemory;

private:
    std::string path_;
    std::vector<const Chart*> charts_;
    QStringList labels_;
    PixmapCache* cache_;
    ModeMemory* modeMemory_;

    chartcomparison::Classification classification_;

    QComboBox* modeSelector_;
    QLabel* hint_;
    QWidget* plotArea_;

    void render(chartcomparison::Mode mode);

public:
    IQChartComparisonDisplay(
        const std::string& path,
        const std::vector<const Chart*>& charts,
        const QStringList& labels,
        PixmapCache* cache,
        ModeMemory* modeMemory,
        QWidget* parent = nullptr );
};


} // namespace insight

#endif // IQCHARTCOMPARISONDISPLAY_H
