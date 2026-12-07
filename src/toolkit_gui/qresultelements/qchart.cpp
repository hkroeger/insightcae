#include "qchart.h"

#include <QApplication>
#include <QFontDatabase>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

namespace insight {


defineType(QChart);
addToFactoryTable(IQResultElement, QChart);


namespace
{

std::unique_ptr<QPixmap> renderErrorPlaceholder()
{
    auto pm = std::make_unique<QPixmap>(600, 400);
    pm->fill(Qt::white);
    QPainter p(pm.get());
    p.setPen(Qt::red);
    auto f = QApplication::font();
    f.setPointSizeF(f.pointSizeF()*1.5);
    p.setFont(f);
    p.drawRect(pm->rect().adjusted(0, 0, -1, -1));
    p.drawText(pm->rect(), Qt::AlignCenter, "Chart could not be rendered");
    return pm;
}

}


QChart::QChart(
    QObject* parent,
    IQHierarchicalDataModel* hdmodel,
    insight::hierarchicalData::Element* element )
  : QImage(parent, hdmodel, element)
{
    auto &im = elementAs<insight::Chart>();

    auto chart_file =
        boost::filesystem::unique_path(boost::filesystem::temp_directory_path()/"%%%%-%%%%-%%%%-%%%%.png");

    try
    {
        im.generatePlotImage(chart_file);

        auto pm = std::make_unique<QPixmap>(QString::fromStdString(chart_file.string()));
        if (pm->isNull())
            throw insight::Exception(
                "could not load rendered chart image %s", chart_file.string().c_str() );

        setImage( std::move(pm) );
    }
    catch (const insight::Exception& ex)
    {
        std::string msg = ex.message();
        auto desc = ex.description();
        if (desc && !desc->errorDetails_.empty())
            msg += "\n\n" + desc->errorDetails_;
        renderError_ = QString::fromStdString(msg);
    }
    catch (const std::exception& ex)
    {
        renderError_ = QString::fromStdString(ex.what());
    }
    catch (...)
    {
        renderError_ = "unknown error";
    }

    if (!renderError_.isEmpty())
    {
        // report once on the console, no modal dialog (would trigger repaints)
        std::cerr << "Chart \"" << element->path() << "\" could not be rendered: "
                  << renderError_.toStdString() << std::endl;
        setImage( renderErrorPlaceholder() );
    }

    boost::system::error_code ec;
    boost::filesystem::remove(chart_file, ec);
}


QVariant QChart::previewInformation(int role) const
{
    if (role==Qt::ToolTipRole && !renderError_.isEmpty())
    {
        return "Chart could not be rendered:\n"+renderError_;
    }
    return QImage::previewInformation(role);
}


void QChart::createFullDisplay(QVBoxLayout *layout)
{
    QImage::createFullDisplay(layout);

    if (!renderError_.isEmpty())
    {
        auto *lbl = new QLabel("Chart could not be rendered:\n\n"+renderError_);
        lbl->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        lbl->setWordWrap(true);
        layout->addWidget(lbl);
    }
}


} // namespace insight
