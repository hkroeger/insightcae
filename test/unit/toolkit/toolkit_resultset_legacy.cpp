// reading result sets written by older versions (format of 2023):
// the <results> node has no description attributes, the parameter set no analysis name
// (excerpt of a DuctAnalysis result file)

#include "base/resultset.h"
#include "base/resultelements/attributeresulttable.h"
#include "base/resultelements/chart.h"
#include "base/resultelements/scalarresult.h"
#include "base/parameters/simpleparameter.h"
#include "base/exceptionhandling.h"

#include <cmath>
#include <iostream>
#include <sstream>

using namespace insight;

const char* legacyISR = R"ISR(<?xml version="1.0" encoding="utf-8"?>
<root>
<parameters>
		<subset name="eval">
			<bool name="reportdicts" value="0"/>
			<bool name="skipmeshquality" value="0"/>
		</subset>
		<subset name="fluid">
			<double name="nu" value="9.9999999999999995e-07"/>
			<double name="pcav" value="2000"/>
			<double name="rho" value="1025"/>
			<selectableSubset name="turbulenceModel" value="kOmegaSST">
				<selectableSubset name="freeSurfaceProductionDamping" value="none"/>
			</selectableSubset>
		</subset>
		<subset name="geometry">
			<double name="D" value="330"/>
			<double name="Dh" value="0"/>
			<double name="DoutByD" value="15"/>
			<double name="LinByD" value="5"/>
			<double name="LoutByD" value="15"/>
			<double name="LpropByD" value="0.313"/>
			<path name="ductfile" value="home/hannes/SCRATCH/irMACD9p/workdir.5001/duct.stlb"/>
		</subset>
		<subset name="mesh">
			<double name="gradaxin" value="10"/>
			<double name="gradaxout" value="10"/>
			<double name="gradrout" value="10"/>
			<path name="linkmesh" value=""/>
			<int name="lmblade" value="0"/>
			<int name="lxblade" value="4"/>
			<int name="lxedges" value="6"/>
			<double name="mlayer" value="1"/>
			<int name="nlayer" value="5"/>
			<int name="nlayeriter" value="10"/>
			<int name="nr" value="25"/>
		</subset>
		<subset name="operation">
			<double name="T" value="2000"/>
			<double name="depthByD" value="1"/>
			<double name="pambient" value="101325"/>
			<double name="va" value="4.1100000000000003"/>
		</subset>
		<subset name="run">
			<string name="OFEname" value="OFesi1806"/>
			<bool name="debug" value="0"/>
			<int name="endTime" value="750"/>
			<bool name="evaluateonly" value="0"/>
			<string name="machine" value=""/>
			<path name="mapFrom" value=""/>
			<int name="np" value="1"/>
			<bool name="potentialinit" value="1"/>
			<double name="residual" value="1.0000000000000001e-05"/>
		</subset>
	</parameters>
<results title="Duct Analysis" subtitle="Result Report" date="2023-12-13" author="hk" introduction="">
<ScalarResult name="FDuct" shortDescription="Final duct force" longDescription="" unit="N" order="0" value="183.78653832000001"/>
<AttributeTableResult name="Mesh quality at time 700" shortDescription="Mesh Quality" longDescription="" unit="" order="0">
<attribute_0 name="Number of cells" type="int" value="37877"/>
<attribute_1 name="thereof hexahedra" type="int" value="37362"/>
<attribute_2 name="prisms" type="int" value="328"/>
</AttributeTableResult>
<Chart name="chartForces" shortDescription="Convergence history of forces" longDescription="" unit="" order="0" xlabel="Iteration" ylabel="$F$" addinit=";">
<PlotCurve plaintextlabel="FDuct" plotcmd="w l t '$F_{Duct}$'">   1.0  -270.4
   2.0  -361.9
   3.0  -78.05
</PlotCurve>
</Chart>
</results>
</root>
)ISR";

int main(int, char*[])
{
    try
    {
        std::istringstream is(legacyISR);
        auto r = ResultSet::createFromStream(is, nullptr);

        insight::assertion(r->title()=="Duct Analysis", "unexpected title "+r->title());
        insight::assertion(r->date()=="2023-12-13", "unexpected date "+r->date());

        double FDuct = r->getScalar("FDuct");
        insight::assertion(std::fabs(FDuct-183.78653832)<1e-6, "unexpected value of FDuct");

        const auto& at = r->get<AttributeTableResult>("Mesh quality at time 700");
        insight::assertion(at.names().size()==3, "unexpected number of attributes");

        const auto& c = r->get<Chart>("chartForces");
        insight::assertion(c.chartData()->plc_.size()==1, "unexpected number of curves");
        insight::assertion(c.chartData()->plc_[0].xy().n_rows==3, "unexpected number of curve points");

        insight::assertion(
            std::fabs(r->parameters().getDouble("fluid/rho")-1025.)<1e-10,
            "unexpected parameter value fluid/rho" );
        insight::assertion(
            r->parameters().getString("run/OFEname")=="OFesi1806",
            "unexpected parameter value run/OFEname" );
    }
    catch (...)
    {
        insight::printCurrentException();
        return -1;
    }
    std::cout<<"PASSED"<<std::endl;
    return 0;
}
