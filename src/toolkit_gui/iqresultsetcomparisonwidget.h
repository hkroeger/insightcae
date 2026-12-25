#ifndef IQRESULTSETCOMPARISONWIDGET_H
#define IQRESULTSETCOMPARISONWIDGET_H

#include "toolkit_gui_export.h"

#include <memory>
#include <vector>

#include <QWidget>

#include "base/resultset.h"
#include "iqchartcomparisondisplay.h"

class QTreeView;
class QSplitter;
class QVBoxLayout;

namespace insight {

class IQResultSetComparisonModel;
struct ComparisonNode;


/**
 * @brief The IQResultSetComparisonWidget class
 * displays several result sets for comparison:
 * the unified table of contents on the left,
 * the selected element of all sets side by side on the right.
 */
class TOOLKIT_GUI_EXPORT IQResultSetComparisonWidget
    : public QWidget
{
    Q_OBJECT

    IQResultSetComparisonModel* model_;
    QTreeView* toc_;
    QSplitter* splitter_;
    QWidget* content_;

    IQChartComparisonDisplay::PixmapCache chartCache_;
    IQChartComparisonDisplay::ModeMemory chartModes_;

    bool splitterAdjustPending_;
    void adjustSplitter();

    void showNode(const ComparisonNode& node);

    void addDescription(const ComparisonNode& node, QVBoxLayout* layout);
    bool addChartComparison(const ComparisonNode& node, QVBoxLayout* layout);
    bool addTableComparison(const ComparisonNode& node, QVBoxLayout* layout);
    void addSideBySide(const ComparisonNode& node, QVBoxLayout* layout);

protected:
    void showEvent(QShowEvent* event) override;

public:
    explicit IQResultSetComparisonWidget(QWidget* parent = nullptr);

    /**
     * @param labels
     * one short label per result set (column headers)
     */
    void loadResults(
        std::vector<std::unique_ptr<ResultSet> >&& results,
        const QStringList& labels );

    /**
     * the current comparison model, null before the first loadResults
     */
    inline const IQResultSetComparisonModel* model() const { return model_; }
};


} // namespace insight

#endif // IQRESULTSETCOMPARISONWIDGET_H
