#ifndef IQLINESERIESDATA_H
#define IQLINESERIESDATA_H

#include "base/boost_include.h"
#include "iqchartinteractivelegend.h"
#include <QtCharts/QChart>
#include <QtCharts/QLineSeries>

struct ChartBounds
{
    double xmin, ymin, xmax, ymax;

    ChartBounds();

    void update(double x, double y);
    void update(const ChartBounds& o);
};




class IQLineSeriesData
    : public QObject
{
    Q_OBJECT

    const int maxRecent=100;

    QLineSeries* crv;

    QList<QPointF> values;

    IQChartInteractiveLegend *legend_;

    ChartBounds b_, bPos_;

public:
    IQLineSeriesData(
        const QString& name,
        QChart* chartData,
        IQChartInteractiveLegend *legend );

    void append(double x, double y);
    void updateLineSeries(int maxResolution=1000, bool positiveOnly=false);

    QColor color() const;
    bool isVisible() const;

    inline const ChartBounds& bounds(bool positiveOnly=false) const
    { return positiveOnly ? bPos_ : b_; }

    inline QLineSeries* series() const { return crv; }

    void exportToCSV(std::ostream& os) const;

public Q_SLOTS:
    void setVisibility(bool visible);

Q_SIGNALS:
    void visibilityChanged(bool visible);
};



#endif // IQLINESERIESDATA_H
