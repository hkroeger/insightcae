#include "iqgraphprogresschart.h"
#include "base/exception.h"
#include "base/translations.h"

#include "base/tools.h"
#include "qtextensions.h"

#include <cmath>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>


#include <QTimer>
#include <QtCharts/QLogValueAxis>
#include <QtCharts/QValueAxis>
#include <fstream>




IQGraphProgressChart::IQGraphProgressChart(
    bool logscale,
    QWidget* parent
    )
  : QWidget(parent),

    legend_(new IQChartInteractiveLegend),
    chartView_(new QChartView),
    chartData_(new QChart),

    maxCnt_(8000),
    needsRedraw_(true),
    logscale_(logscale)
{
    auto *graphLayout = new QVBoxLayout;
    auto *toplayout=new QHBoxLayout;

    auto clearbtn=new QPushButton(_("Clear"));
    connect(
        clearbtn, &QPushButton::clicked,
        this, &IQGraphProgressChart::reset );

    auto exportbtn=new QPushButton(_("Export..."));
    connect(
        exportbtn, &QPushButton::clicked,
        this, &IQGraphProgressChart::exportToCSV );

    auto logycb=new QCheckBox(_("Log Y"));
    logycb->setChecked(logscale_);
    connect(
        logycb, &QCheckBox::toggled,
        this, &IQGraphProgressChart::setLogScale );

    toplayout->addWidget(clearbtn);
    toplayout->addWidget(exportbtn);
    toplayout->addWidget(logycb);
    fromx=new QLineEdit("");
    fromx->setPlaceholderText("(minimum)");
    fromx->setClearButtonEnabled(true);
    connect(
        fromx, &QLineEdit::editingFinished,
        this, &IQGraphProgressChart::redrawNow );
    tox=new QLineEdit("");
    tox->setPlaceholderText("(maximum)");
    tox->setClearButtonEnabled(true);
    connect(
        tox, &QLineEdit::editingFinished,
        this, &IQGraphProgressChart::redrawNow );
    toplayout->addWidget(new QLabel(_("X from:")));
    toplayout->addWidget(fromx);
    toplayout->addWidget(new QLabel(_("to:")));
    toplayout->addWidget(tox);
    toplayout->addItem(
        new QSpacerItem(
            10,10,
            QSizePolicy::Expanding,
            QSizePolicy::Minimum ));

    graphLayout->addLayout(toplayout);
    graphLayout->addWidget(chartView_, 1);
    graphLayout->addWidget(legend_);
    setLayout(graphLayout);

    chartView_->setChart(chartData_);

    chartView_->setBackgroundBrush( Qt::white );

    setupYAxis();
    chartData_->addAxis(new QValueAxis, Qt::AlignBottom);
    chartData_->legend()->hide();

    auto hax=chartData_->axes(Qt::Horizontal);
    hax[0]->setGridLineVisible(true);

    QTimer *timer=new QTimer;
    connect(timer, &QTimer::timeout, this, &IQGraphProgressChart::checkForUpdate);
    timer->setInterval(1000);
    timer->start();
}




IQGraphProgressChart::~IQGraphProgressChart()
{}




void IQGraphProgressChart::setupYAxis()
{
    QAbstractAxis *ax;
    if (logscale_)
    {
        auto *ly = new QLogValueAxis();
        ly->setBase(10);
        ly->setMinorTickCount(-1); // ticks at every decade
        ax=ly;
    }
    else
    {
        ax=new QValueAxis;
    }
    ax->setGridLineVisible(true);
    chartData_->addAxis(ax, Qt::AlignLeft);
}




void IQGraphProgressChart::setLogScale(bool logscale)
{
    mutex_.lock();

    if (logscale!=logscale_)
    {
        logscale_=logscale;

        auto vax=chartData_->axes(Qt::Vertical);
        for (auto* oldAx: vax)
        {
            for (auto& c: curve_)
            {
                c.second->series()->detachAxis(oldAx);
            }
            chartData_->removeAxis(oldAx);
            oldAx->deleteLater();
        }

        setupYAxis();

        auto *newAx=chartData_->axes(Qt::Vertical)[0];
        for (auto& c: curve_)
        {
            c.second->series()->attachAxis(newAx);
        }

        needsRedraw_=true;
    }

    mutex_.unlock();

    checkForUpdate();
}




void IQGraphProgressChart::redrawNow()
{
    mutex_.lock();
    needsRedraw_=true;
    mutex_.unlock();

    checkForUpdate();
}




void IQGraphProgressChart::update(double iter, const std::string& name, double y_value)
{
    mutex_.lock();
    setUpdatesEnabled(false);


    std::shared_ptr<IQLineSeriesData> crv;
    auto i = curve_.find(name);
    if (i!=curve_.end())
    {
        crv=i->second;
    }
    else
    {
        crv=std::make_shared<IQLineSeriesData>(QString::fromStdString(name), chartData_, legend_);
        connect(
            crv.get(), &IQLineSeriesData::visibilityChanged,
            this, &IQGraphProgressChart::redrawNow,
            Qt::QueuedConnection );
        curve_[name]=crv;
    }

    // nan/inf cannot be plotted and would break the axis ranges.
    // Values y<=0 are stored but not displayed in log scale
    if ( std::isfinite(iter) && std::isfinite(y_value) )
    {
        crv->append(iter, y_value);
    }

    //  setAxisAutoScale(QwtPlot::yLeft);
    needsRedraw_=true;

    setUpdatesEnabled(true);
    mutex_.unlock();
}




void IQGraphProgressChart::reset()
{
    for ( CurveList::value_type& i: curve_)
    {
        i.second.reset();
    }
    curve_.clear();
    needsRedraw_=true;
}




void IQGraphProgressChart::exportToCSV()
{
    if (auto fn = getFileName(
            nullptr, "Save curves to file",
            GetFileMode::Save,
            {{ "csv", "Comma separated values" }} ) )
    {
        auto file = insight::ensureFileExtension(fn, "csv");

        for ( auto& i: curve_)
        {
            boost::filesystem::path thisfn =
                file.parent_path() /
                (file.filename().stem().string()
                    +"_"+insight::sanitizeStringForFileName(i.first).string()
                    +file.filename().extension().string());

            std::ofstream f(thisfn.string());
            insight::assertion(
                f.good(),
                _("Failed to open file %s for writing"),
                thisfn.c_str() );

            i.second->exportToCSV(f);
        }
    }
}




void IQGraphProgressChart::checkForUpdate()
{
    mutex_.lock();

    if (needsRedraw_)
    {
        needsRedraw_=false;

        ChartBounds b;
        for (auto& sd: curve_)
        {
            sd.second->updateLineSeries(width(), logscale_);

            if (sd.second->isVisible())
            {
                b.update(sd.second->bounds(logscale_));
            }
        }

        if (fabs(b.xmax-b.xmin)<1e-20) { b.xmax=b.xmin+1e-4; } // all values the same
        if (b.xmin>b.xmax) { b.xmin=0; b.xmax=1.; } // no values

        b.xmax*=1.05;

        if (logscale_)
        {
            if (b.ymin>b.ymax) { b.ymin=0.1; b.ymax=1.; } // no values
            if (b.ymax/b.ymin < 1.+1e-10) { b.ymin/=2.; b.ymax*=2.; } // all values the same
            b.ymax*=1.5;
        }
        else
        {
            if (fabs(b.ymax-b.ymin)<1e-20) { b.ymax=b.ymin+1e-4; }
            if (b.ymin>b.ymax) { b.ymin=0; b.ymax=1.; }

            double delta=fabs(b.ymax-b.ymin);
            b.ymin=b.ymin-0.05*delta;
            b.ymax=b.ymax+0.05*delta;
        }

        {
            auto t=fromx->text();
            if (!t.isEmpty())
            {
                bool ok=false;
                double v=t.toDouble(&ok);
                if (ok) b.xmin=v;
            }
        }
        {
            auto t=tox->text();
            if (!t.isEmpty())
            {
                bool ok=false;
                double v=t.toDouble(&ok);
                if (ok) b.xmax=v;
            }
        }

        auto hax=chartData_->axes(Qt::Horizontal);
        hax[0]->setRange(b.xmin, b.xmax);

        auto vax=chartData_->axes(Qt::Vertical);
        vax[0]->setRange(b.ymin, b.ymax);

        repaint();
    }

    mutex_.unlock();
}




QColor IQLineSeriesData::color() const
{
    return crv->color();
}




bool IQLineSeriesData::isVisible() const
{
    return crv->isVisible();
}




void IQLineSeriesData::exportToCSV(std::ostream &os) const
{
    for (int i=0; i<crv->count(); ++i)
    {
        os<<crv->at(i).x()<<" "<<crv->at(i).y()<<"\n";
    }
}




void IQLineSeriesData::setVisibility(bool visible)
{
    crv->setVisible(visible);
    Q_EMIT visibilityChanged(visible);
}


