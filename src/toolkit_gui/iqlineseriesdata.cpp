#include "iqlineseriesdata.h"

#include <cfloat>

#include <QRandomGenerator>
#include <QToolTip>



auto* globalRanGen = QRandomGenerator::system();




ChartBounds::ChartBounds()
    : xmin(DBL_MAX), ymin(DBL_MAX),
    xmax(-DBL_MAX), ymax(-DBL_MAX)
{}




void ChartBounds::update(double x, double y)
{
    xmin=std::min(xmin, x);
    ymin=std::min(ymin, y);
    xmax=std::max(xmax, x);
    ymax=std::max(ymax, y);
}




void ChartBounds::update(const ChartBounds &o)
{
    xmin=std::min(xmin, o.xmin);
    ymin=std::min(ymin, o.ymin);
    xmax=std::max(xmax, o.xmax);
    ymax=std::max(ymax, o.ymax);
}




IQLineSeriesData::IQLineSeriesData(
    const QString& name,
    QChart* chart,
    IQChartInteractiveLegend *legend
    )
    : legend_(legend)
{
    crv=new QLineSeries(this);

    crv->setName(name);
    QColor c(
        globalRanGen->generateDouble()*255.0,
        globalRanGen->generateDouble()*255.0,
        globalRanGen->generateDouble()*255.0 );
    crv->setPen(QPen(c, 2.0));
    chart->addSeries(crv);
    auto vax=chart->axes(Qt::Vertical);
    crv->attachAxis(vax[0]);
    auto hax=chart->axes(Qt::Horizontal);
    crv->attachAxis(hax[0]);

    legend_->addEntry(name, this);

    QString n(name);
    connect(crv, &QLineSeries::hovered, this,
        [this,n](const QPointF &point, bool state)
        {
            if (state)
            {
                QString label = QString("%1(%2)=%3").arg(n).arg(point.x()).arg(point.y());
                QToolTip::showText(QCursor::pos(), label);
            }
            else
            {
                QToolTip::hideText();
            }
        }
    );
}




void IQLineSeriesData::append(double x, double y)
{
    values.append(QPointF(x,y));
    b_.update(x, y);
    if (y>0.0)
        bPos_.update(x, y);
}




void IQLineSeriesData::updateLineSeries(int maxResolution, bool positiveOnly)
{
    QList<QPointF> ptDisplay;

    auto add = [&](const QPointF& p)
    {
        if (!positiveOnly || (p.y()>0.0)) // log axis cannot display y<=0
            ptDisplay.append(p);
    };

    int nv=values.size();
    int i=0;
    if (nv>maxRecent)
    {
        int nx = nv-1-maxRecent;
        int spc = std::max<int>(1, floor(double(nx)/double(std::max(1, maxResolution-maxRecent))));
        for (;i<nx;i+=spc)
            add(values.at(i));
    }
    for(;i<nv;++i)
        add(values.at(i));

    crv->replace(ptDisplay);
}
