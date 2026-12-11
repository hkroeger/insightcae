#ifndef GNUPLOTRENDERER_H
#define GNUPLOTRENDERER_H


#include "base/resultelements/chartrenderer.h"
#include "base/resultelements/latexgnuplotrenderer.h"


#include "base/resultelements/chart.h"
#include "base/resultelements/chartrenderer.h"

#include "gnuplot-iostream.h"


namespace insight
{

template<class Base>
class GnuplotRenderer
    : public Base
{
  const ChartData* chartData_;

  void gnuplotCommand(gnuplotio::Gnuplot& gp) const override
  {
   gp<<this->chartData_->addinit_<<";";
   gp<<"set xlabel '"<<this->chartData_->xlabel_
    <<"'; set ylabel '"<<this->chartData_->ylabel_<<"'; set grid; ";
   // only curves with a plot command are drawn (curves defined by a
   // PlotCurveStyle only are not supported by this renderer); their data
   // blocks are sent in the same order as they appear in the plot command
   std::vector<const PlotCurve*> plotted;
   for ( const PlotCurve& pc: this->chartData_->plc_ )
   {
     if ( !pc.plotcmd_.empty() )
       plotted.push_back(&pc);
   }

   if ( plotted.size()>0 || (this->chartData_->plc_.size()>0 && this->chartData_->plc_.include_zero) )
   {
    gp<<"plot ";
    bool is_first=true;

    if (this->chartData_->plc_.include_zero)
    {
     gp<<"0 not lt -1";
     is_first=false;
    }

    for ( const PlotCurve* pc: plotted )
    {
     if (!is_first) gp << ",";
     is_first=false;
     if ( pc->xy_.n_rows>0 )
     {
      gp<<"'-' "<<pc->plotcmd_;
     } else
     {
      gp<<pc->plotcmd_;
     }
    }

    gp<<endl;

    for ( const PlotCurve* pc: plotted )
    {
     if ( pc->xy_.n_rows>0 )
     {
      gp.send1d ( pc->xy_ );
     }
    }

   }
  }

public:
  GnuplotRenderer(const ChartData* data)
  : Base(),
    chartData_(data)
  {}
};



}


#endif // GNUPLOTRENDERER_H
