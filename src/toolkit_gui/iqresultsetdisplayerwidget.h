#ifndef IQRESULTSETDISPLAYERWIDGET_H
#define IQRESULTSETDISPLAYERWIDGET_H

#include <QWidget>

#include <memory>
#include <vector>

#include "boost/filesystem/path.hpp"

#include "iqfilteredresultsetmodel.h"
#include "iqresultsetfiltermodel.h"

class QStackedWidget;
class QLabel;

namespace insight {
class IQResultSetComparisonWidget;
}


/**
 * @brief The ReferenceResultSet struct
 * a result set from file, which is compared to the current results
 */
struct ReferenceResultSet
{
    boost::filesystem::path file;
    QString label;

    /**
     * null, if not loaded yet or if loading failed
     */
    std::shared_ptr<const insight::ResultSet> results;

    /**
     * message of the last load failure (empty if none)
     */
    QString error;

    /**
     * load the file, if not done yet.
     * @return true, if the results are available
     */
    bool ensureLoaded();
};

typedef std::vector<ReferenceResultSet> ReferenceResultSetList;


namespace Ui {
class IQResultSetDisplayerWidget;
}

class IQResultSetDisplayerWidget : public QWidget
{
    Q_OBJECT


    insight::IQResultSetModel *resultsModel_;
    insight::IQFilteredResultSetModel *filteredResultsModel_;
    IQResultSetFilterModel *filterModel_;
    bool tocWidthAdjustPending_;

    // comparison with reference results
    QStackedWidget *stack_;
    QWidget *singleView_;
    QWidget *comparisonPage_;
    QLabel *comparisonInfo_;
    insight::IQResultSetComparisonWidget *comparisonView_;
    ReferenceResultSetList references_;
    QString currentResultsLabel_;
    bool comparisonMode_;
    bool comparisonDirty_;

    void adjustToCWidth();

    void markComparisonDirty();
    void updateComparisonIfNeeded();

protected:
    void showEvent(QShowEvent *event) override;

public:
    explicit IQResultSetDisplayerWidget(QWidget *parent = nullptr);
    ~IQResultSetDisplayerWidget();

    void clear();
    void loadResults(std::unique_ptr<insight::ResultSet> results);

    bool hasResults() const;

    /**
     * the reference result sets, which are displayed besides
     * the current results in comparison mode
     */
    void setReferenceResults(const ReferenceResultSetList& refs);
    const ReferenceResultSetList& referenceResults() const;
    bool hasReferenceResults() const;

    /**
     * label of the current results in the comparison view
     */
    void setCurrentResultsLabel(const QString& label);
    const QString& currentResultsLabel() const;

    bool comparisonMode() const;

    /**
     * the comparison widget (for tests), null if never shown
     */
    const insight::IQResultSetComparisonWidget* comparisonView() const;

    /**
     * @brief setFilter
     * replace the current result filter
     */
    void setFilter(const insight::hierarchicalData::Filter& filter);

Q_SIGNALS:
    void comparisonModeChanged(bool on);
    void referenceResultsChanged();

public Q_SLOTS:
    /**
     * switch between the display of the current results only
     * and the side-by-side comparison with the reference results
     */
    void setComparisonMode(bool on);

    void loadResultSet();
    void saveResultSetAs();
    void renderReport(insight::ProgressDisplayer *pd = nullptr);
    void loadFilter();
    void saveFilter();

private:
    Ui::IQResultSetDisplayerWidget *ui;
};

#endif // IQRESULTSETDISPLAYERWIDGET_H
