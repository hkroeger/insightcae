#include "iqchartcomparisondisplay.h"

#include "iqzoomableimageview.h"
#include "qresultelements/qchart.h"

#include <QApplication>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

#include <functional>

namespace insight {


namespace {

const int minPlotHeight = 450;

IQZoomableImageView* imageView(const QPixmap& pm)
{
    auto *v = new IQZoomableImageView;
    v->setPixmap(pm);
    v->setMinimumHeight(minPlotHeight);
    v->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    return v;
}

}




IQChartComparisonDisplay::IQChartComparisonDisplay(
    const std::string& path,
    const std::vector<const Chart*>& charts,
    const QStringList& labels,
    PixmapCache* cache,
    ModeMemory* modeMemory,
    QWidget* parent )
    : QWidget(parent),
      path_(path),
      charts_(charts),
      labels_(labels),
      cache_(cache),
      modeMemory_(modeMemory)
{
    std::vector<const ChartData*> cds;
    for (const auto* c: charts_)
        cds.push_back(c ? c->chartData() : nullptr);
    classification_ = chartcomparison::classify(cds);

    auto *vl = new QVBoxLayout(this);
    vl->setContentsMargins(0, 0, 0, 0);

    auto *hl = new QHBoxLayout;
    hl->addWidget(new QLabel(tr("Display:")));
    modeSelector_ = new QComboBox;
    modeSelector_->addItem(tr("Combined in one chart"), int(chartcomparison::Mode::Combined));
    modeSelector_->addItem(tr("Side by side, same axis ranges"), int(chartcomparison::Mode::SideBySide));
    hl->addWidget(modeSelector_);
    hint_ = new QLabel;
    hl->addWidget(hint_);
    hl->addStretch();
    vl->addLayout(hl);

    plotArea_ = new QWidget;
    vl->addWidget(plotArea_);

    auto mode = classification_.defaultMode;
    if (modeMemory_)
    {
        auto i=modeMemory_->find(path_);
        if (i!=modeMemory_->end()) mode=i->second;
    }
    modeSelector_->setCurrentIndex(mode==chartcomparison::Mode::Combined ? 0 : 1);

    connect(modeSelector_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int i)
            {
                auto m = chartcomparison::Mode(modeSelector_->itemData(i).toInt());
                if (modeMemory_) (*modeMemory_)[path_]=m;
                render(m);
            } );

    render(mode);
}




void IQChartComparisonDisplay::render(chartcomparison::Mode mode)
{
    qDeleteAll(plotArea_->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly));
    delete plotArea_->layout();

    struct WaitCursor
    {
        WaitCursor() { QApplication::setOverrideCursor(Qt::WaitCursor); }
        ~WaitCursor() { QApplication::restoreOverrideCursor(); }
    } waitCursor;

    auto cached = [this](const QString& key, std::function<QPixmap()> renderFunction)
    {
        if (cache_)
        {
            auto i=cache_->find(key);
            if (i!=cache_->end()) return i->second;
        }
        auto pm=renderFunction();
        if (cache_) (*cache_)[key]=pm;
        return pm;
    };

    auto keyBase = QString::fromStdString(path_);

    if (mode==chartcomparison::Mode::Combined)
    {
        auto d = classification_.distinguish;
        hint_->setText(
            d==chartcomparison::Distinguish::ByColor ?
                tr("(result sets distinguished by colour)") :
                tr("(result sets distinguished by dash/point type)") );

        auto pm = cached(
            keyBase+"|combined",
            [this,d]()
            {
                std::vector<std::string> labels;
                for (const auto& l: labels_) labels.push_back(l.toStdString());
                auto c = chartcomparison::combinedChart(charts_, labels, d);
                return c ? renderChartPixmap(*c) : QPixmap();
            } );

        auto *l = new QVBoxLayout(plotArea_);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(imageView(pm));
    }
    else
    {
        hint_->setText(tr("(common x- and y-range)"));

        std::vector<std::unique_ptr<Chart> > aligned;
        auto *l = new QHBoxLayout(plotArea_);
        l->setContentsMargins(0, 0, 0, 0);

        for (size_t k=0; k<charts_.size(); ++k)
        {
            auto *col = new QVBoxLayout;
            col->addWidget(new QLabel("<b>"+labels_.value(int(k))+"</b>"));

            if (charts_[k])
            {
                auto pm = cached(
                    keyBase+QString("|side|%1").arg(k),
                    [this,k,&aligned]()
                    {
                        if (aligned.empty())
                            aligned = chartcomparison::alignedCharts(charts_);
                        return renderChartPixmap(*aligned[k]);
                    } );
                col->addWidget(imageView(pm));
            }
            else
            {
                auto *na = new QLabel(tr("(not present)"));
                na->setEnabled(false);
                col->addWidget(na);
                col->addStretch();
            }
            l->addLayout(col, 1);
        }
    }

}


} // namespace insight
