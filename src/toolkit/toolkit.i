
%module(directors="1") toolkit

%{
#include "base/boost_include.h"
#include "boost/filesystem/path.hpp"
#include "boost/fusion/adapted.hpp"
#include "base/factory.h"
#include "base/hierarchicalelement.h"
#include "base/parameter.h"
#include "base/parameters/arrayparameter.h"
#include "base/parameters/doublerangeparameter.h"
#include "base/parameters/labeledarraykeyselectionparameter.h"
#include "base/parameters/labeledarrayparameter.h"
#include "base/parameters/matrixparameter.h"
#include "base/parameters/pathparameter.h"
#include "openfoam/openfoamcasedirectoryparameter.h"
#include "base/parameters/propertylibraryselectionparameter.h"
#include "base/parameters/selectablesubsetparameter.h"
#include "base/parameters/selectionparameter.h"
#include "base/parameters/simpledimensionedparameter.h"
#include "base/parameters/simpleparameter.h"
#include "base/parameters/spatialtransformationparameter.h"
#include "base/parameters/subsetparameter.h"
#include "base/parameterset.h"
#include "base/parametersetinput.h"
#include "base/supplementedinputdata.h"
#include "base/resultelement.h"
#include "base/resultelementcollection.h"
#include "base/resultset.h"
#include "base/resultelements/numericalresult.h"
#include "base/resultelements/scalarresult.h"
#include "base/resultelements/vectorresult.h"
#include "base/resultelements/tabularresult.h"
#include "base/resultelements/resultsection.h"
#include "base/resultelements/polarchart.h"
#include "base/resultelements/fileresult.h"
#include "base/resultelements/image.h"
#include "base/resultelements/contourchart.h"
#include "base/resultelements/comment.h"
#include "base/resultelements/chart.h"
#include "base/resultelements/attributeresulttable.h"
#include "base/analysis.h"
#include "base/pythonanalysis.h"
#include "base/parameterstudy.h"
#include "base/case.h"
#include "base/caseelement.h"
#include "base/linearalgebra.h"
#include "base/mountremote.h"
#include "base/taskspoolerinterface.h"
#include "base/remoteserverlist.h"
#include "base/remotelocation.h"
#include "base/remoteexecution.h"
#include "base/spatialtransformation.h"

#include "openfoam/blockmesh_templates.h"
#include "openfoam/openfoamdict.h"
#include "openfoam/ofenvironment.h"
#include "openfoam/openfoamparameterstudy.h"
#include "openfoam/openfoamanalysis.h"
#include "openfoam/stretchtransformation.h"
#include "openfoam/ofes.h"
#include "openfoam/paraview.h"
#include "openfoam/caseelements/numerics/steadyincompressiblenumerics.h"
#include "openfoam/caseelements/numerics/laplacianfoamnumerics.h"
#include "openfoam/caseelements/numerics/cavitatingfoamnumerics.h"
#include "openfoam/caseelements/numerics/reactingfoamnumerics.h"
#include "openfoam/caseelements/numerics/fvnumerics.h"
#include "openfoam/caseelements/numerics/interphasechangefoamnumerics.h"
#include "openfoam/caseelements/numerics/buoyantpimplefoamnumerics.h"
#include "openfoam/caseelements/numerics/meshingnumerics.h"
#include "openfoam/caseelements/numerics/potentialfreesurfacefoamnumerics.h"
#include "openfoam/caseelements/numerics/fsidisplacementextrapolationnumerics.h"
#include "openfoam/caseelements/numerics/pimplesettings.h"
#include "openfoam/caseelements/numerics/buoyantsimplefoamnumerics.h"
#include "openfoam/caseelements/numerics/tetfemnumerics.h"
#include "openfoam/caseelements/numerics/steadycompressiblenumerics.h"
#include "openfoam/caseelements/numerics/unsteadycompressiblenumerics.h"
#include "openfoam/caseelements/numerics/reactingparcelfoamnumerics.h"
#include "openfoam/caseelements/numerics/fanumerics.h"
#include "openfoam/caseelements/numerics/simpledymfoamnumerics.h"
#include "openfoam/caseelements/numerics/magneticfoamnumerics.h"
#include "openfoam/caseelements/numerics/interfoamnumerics.h"
#include "openfoam/caseelements/numerics/unsteadyincompressiblenumerics.h"
#include "openfoam/caseelements/numerics/potentialfoamnumerics.h"
#include "openfoam/caseelements/numerics/ltsinterfoamnumerics.h"
#include "openfoam/caseelements/thermophysicalcaseelements.h"
#include "openfoam/caseelements/turbulencemodels/smagorinsky_lesmodel.h"
#include "openfoam/caseelements/turbulencemodels/lrr_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/kepsilonbase_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/kepsilon_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/dynsmagorinsky_lesmodel.h"
#include "openfoam/caseelements/turbulencemodels/laminar_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/komegasst2_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/oneeqeddy_lesmodel.h"
#include "openfoam/caseelements/turbulencemodels/dynoneeqeddy_lesmodel.h"
#include "openfoam/caseelements/turbulencemodels/lemoshybrid_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/spalartallmaras_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/komegasst_lowre_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/komegasst_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/komegahe_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/realizablekepsilon_rasmodel.h"
#include "openfoam/caseelements/turbulencemodels/wale_lesmodel.h"

#include "openfoam/caseelements/electromagneticscaseelements.h"
#include "openfoam/caseelements/dynamicmesh/velocitytetfemmotionsolver.h"
#include "openfoam/caseelements/dynamicmesh/displacementfvmotionsolver.h"
#include "openfoam/caseelements/dynamicmesh/solidbodymotiondynamicmesh.h"
#include "openfoam/caseelements/dynamicmesh/dynamicmesh.h"
#include "openfoam/caseelements/dynamicmesh/rigidbodymotiondynamicmesh.h"
#include "openfoam/caseelements/boundaryconditions/boundarycondition_multiphase.h"
#include "openfoam/caseelements/boundaryconditions/wallbc.h"
#include "openfoam/caseelements/boundaryconditions/velocityinletbc.h"
#include "openfoam/caseelements/boundaryconditions/turbulentvelocityinletbc.h"
#include "openfoam/caseelements/boundaryconditions/boundarycondition_meshmotion.h"
#include "openfoam/caseelements/boundaryconditions/ggibcbase.h"
#include "openfoam/caseelements/boundaryconditions/ggibc.h"
#include "openfoam/caseelements/boundaryconditions/cyclicggibc.h"
#include "openfoam/caseelements/boundaryconditions/cyclicacmibc.h"
#include "openfoam/caseelements/boundaryconditions/mappedvelocityinletbc.h"
#include "openfoam/caseelements/boundaryconditions/symmetrybc.h"
#include "openfoam/caseelements/boundaryconditions/potentialfreesurfacebc.h"
#include "openfoam/caseelements/boundaryconditions/overlapggibc.h"
#include "openfoam/caseelements/boundaryconditions/boundarycondition_turbulence.h"
#include "openfoam/caseelements/boundaryconditions/emptybc.h"
#include "openfoam/caseelements/boundaryconditions/boundarycondition_heat.h"
#include "openfoam/caseelements/boundaryconditions/mixingplaneggibc.h"
#include "openfoam/caseelements/boundaryconditions/massflowbc.h"
#include "openfoam/caseelements/boundaryconditions/simplebc.h"
#include "openfoam/caseelements/boundaryconditions/cyclicpairbc.h"
#include "openfoam/caseelements/boundaryconditions/compressibleinletbc.h"
#include "openfoam/caseelements/boundaryconditions/pressureoutletbc.h"
#include "openfoam/caseelements/boundaryconditions/exptdatainletbc.h"
#include "openfoam/caseelements/boundaryconditions/suctioninletbc.h"
#include "openfoam/caseelements/turbulencemodel.h"
#include "openfoam/caseelements/basic/minimumtimesteplimit.h"
#include "openfoam/caseelements/basic/mirrormesh.h"
#include "openfoam/caseelements/basic/srfoption.h"
#include "openfoam/caseelements/basic/twophasetransportproperties.h"
#include "openfoam/caseelements/basic/copyfiles.h"
#include "openfoam/caseelements/basic/cavitationtwophasetransportproperties.h"
#include "openfoam/caseelements/basic/singlephasetransportmodel.h"
#include "openfoam/caseelements/basic/gravity.h"
#include "openfoam/caseelements/basic/transportmodel.h"
#include "openfoam/caseelements/basic/decomposepardict.h"
#include "openfoam/caseelements/basic/volumedrag.h"
#include "openfoam/caseelements/basic/constantpressuregradientsource.h"
#include "openfoam/caseelements/basic/porouszone.h"
#include "openfoam/caseelements/basic/customdictentries.h"
#include "openfoam/caseelements/basic/limitquantities.h"
#include "openfoam/caseelements/basic/setfieldsconfiguration.h"
#include "openfoam/caseelements/basic/cellsetoption_selection.h"
#include "openfoam/caseelements/basic/source.h"
#include "openfoam/caseelements/basic/passivescalar.h"
#include "openfoam/caseelements/basic/mrfzone.h"
#include "openfoam/caseelements/basic/fixedvalueconstraint.h"
#include "openfoam/caseelements/basic/pressuregradientsource.h"
#include "openfoam/caseelements/basic/wallheatflux.h"
#include "openfoam/caseelements/openfoamcaseelement.h"
#include "openfoam/caseelements/analysiscaseelements.h"
#include "openfoam/caseelements/boundarycondition.h"
#include "openfoam/solveroutputanalyzer.h"
#include "openfoam/fielddata.h"
#include "openfoam/cfmesh.h"
#include "openfoam/openfoamtools.h"
#include "openfoam/blockmesh.h"
#include "openfoam/openfoamcase.h"
#include "openfoam/ofdicts.h"
#include "openfoam/setfields.h"
#include "openfoam/createpatch.h"

#include "code_aster/caexportfile.h"
#include "code_aster/codeasterrun.h"
#include "base/exception.h"

using namespace insight;
using namespace insight::hierarchicalData;
using namespace insight::bmd;
using namespace insight::multiphaseBC;
using namespace insight::createPatchOps;
%}

%{
#include "base/analysislibrary.h"
%}

%init %{
// the python module is loaded via dlopen, so libtoolkit defers loading
// the module libraries during its static initialization. Load them now.
insight::AnalysisLibraryLoader::analysisLibraries();
%}

%include "common.i"
%include "exception.i"


%exception {
	try {
	$action
	}
        catch (const std::exception& e) {
                SWIG_exception(SWIG_RuntimeError, (std::string("Insight exception: ")+e.what()).c_str());
	}
}

%typemap(in) insight::ParameterSetInput {
    void *psi=0;
    SWIG_ConvertPtr($input, (void **) &psi, $1_descriptor, 0);
    *(&$1) = ParameterSetInput(
        *reinterpret_cast< insight::ParameterSet * >(psi) );
}

%typemap(out) int& getInt %{
  $result = PyInt_FromLong(*$1);
%}
%typemap(out) bool& getBool %{
  $result = PyBool_FromLong(*$1);
%}
%typemap(out) double& getDouble %{
  $result = PyFloat_FromDouble(*$1);
%}


// %feature("director") Analysis;
%include "base/boost_include.h"
%include "base/factory.h"

// make the type known to SWIG, so that the generated code uses the qualified
// name insight::FileStorageInfo: unqualified, it is ambiguous on Windows
// (enumerator FileStorageInfo of FILE_INFO_BY_HANDLE_CLASS in <winbase.h>)
namespace insight { struct FileStorageInfo; }

%include "base/hierarchicalelement.h"
%include "base/parameter.h"
%include "base/parameters/simpleparameter.h" // before the derived parameters (e.g. SelectionParameter : IntParameter)
%include "base/parameters/arrayparameter.h"
%include "base/parameters/doublerangeparameter.h"
%include "base/parameters/labeledarraykeyselectionparameter.h"
%include "base/parameters/labeledarrayparameter.h"
%include "base/parameters/matrixparameter.h"
%include "base/parameters/pathparameter.h"
%include "openfoam/openfoamcasedirectoryparameter.h"
%include "base/parameters/propertylibraryselectionparameter.h"
%include "base/parameters/selectablesubsetparameter.h"
%include "base/parameters/selectionparameter.h"
%include "base/parameters/simpledimensionedparameter.h"
%include "base/parameters/spatialtransformationparameter.h"
%include "base/parameters/subsetparameter.h"
%include "base/parameterset.h"

%include "base/parametersetinput.h"
%include "base/supplementedinputdata.h"

// SWIG does not match some of the overrides of hierarchicalData::Element's
// pure virtual functions (e.g. isEqual(const Element&), declared with the
// injected class name) and would treat these concrete classes as abstract,
// i.e. generate no constructors for them
%feature("notabstract") insight::ResultSet;
%feature("notabstract") insight::ResultSection;
%feature("notabstract") insight::ScalarResult;
%feature("notabstract") insight::VectorResult;
%feature("notabstract") insight::TabularResult;
%feature("notabstract") insight::AttributeTableResult;
%feature("notabstract") insight::Comment;
%feature("notabstract") insight::Chart;
%feature("notabstract") insight::PolarChart;
%feature("notabstract") insight::PolarContourChart;
%feature("notabstract") insight::Image;

%include "base/resultelement.h"
%include "base/resultelementcollection.h"
%include "base/resultset.h"

%include "base/resultelements/numericalresult.h"
%include "base/resultelements/scalarresult.h"
%include "base/resultelements/vectorresult.h"
%include "base/resultelements/tabularresult.h"
%include "base/resultelements/resultsection.h"
%include "base/resultelements/chart.h" // base of PolarChart
%include "base/resultelements/polarchart.h"
// base of Image: without it, Image has no ResultElement base in python
%include "base/resultelements/fileresult.h"
%include "base/resultelements/image.h"
%include "base/resultelements/contourchart.h"
%include "base/resultelements/comment.h"
%include "base/resultelements/attributeresulttable.h"

// table contents from python: the C++ interfaces take SimpleLatex vectors
// and variant values, which are not wrapped
%extend insight::TabularResult {
    void setData(
        const std::vector<std::string>& headings,
        const arma::mat& rows,
        const std::vector<std::string>& rowLabels = std::vector<std::string>() )
    {
        insight::TabularResult::Headings h(headings.begin(), headings.end());
        insight::TabularResult::RowLabels rl(rowLabels.begin(), rowLabels.end());
        if (!rl.empty() && rl.size()!=rows.n_rows)
            throw insight::Exception("TabularResult.setData: %d row labels for %d rows",
                                     int(rl.size()), int(rows.n_rows));
        if (rows.n_rows>0 && rows.n_cols!=h.size())
            throw insight::Exception("TabularResult.setData: %d headings for %d columns",
                                     int(h.size()), int(rows.n_cols));
        $self->setTableData(h, insight::TabularResult::toTable(rows), rl);
    }
}

%extend insight::AttributeTableResult {
    void appendAttribute(const std::string& name, const std::string& value)
    {
        auto names=$self->names();
        auto values=$self->values();
        names.push_back(insight::SimpleLatex(name));
        values.push_back(insight::AttributeTableResult::AttributeValue(value));
        $self->setTableData(names, values);
    }
}

%include "base/parameter.h"
%include "base/parameters/simpleparameter.h"
%include "base/parameters/doublerangeparameter.h"
%include "base/parameters/selectionparameter.h"
%include "base/parameters/matrixparameter.h"
%include "base/parameters/pathparameter.h"
%include "base/parameters/arrayparameter.h"
%include "base/parameters/selectablesubsetparameter.h"
%include "base/parameters/labeledarrayparameter.h"
%include "base/parameters/labeledarraykeyselectionparameter.h"
%include "base/parameterset.h"
%include "base/analysis.h"
%include "base/parameterstudy.h"
%include "base/case.h"
%include "base/caseelement.h"
%include "base/linearalgebra.h"
%include "base/tools.h"
%include "base/remotelocation.h"
%include "base/remoteexecution.h"
%include "base/spatialtransformation.h"

%include "openfoam/caseelements/boundarycondition.h"
%include "openfoam/openfoamcase.h"
%include "openfoam/openfoamdict.h"

%include "openfoam/openfoamanalysis.h"

%include "openfoam/openfoamtools.h"

//namespace std {
//%template(PatchLayers) std::map<std::string, int>;
//}

%include "openfoam/solveroutputanalyzer.h"
%include "openfoam/caseelements/boundarycondition.h"
%include "openfoam/caseelements/analysiscaseelements.h"
%include "openfoam/paraview.h"
%include "openfoam/ofes.h"
%include "openfoam/caseelements/numerics/steadyincompressiblenumerics.h"
%include "openfoam/caseelements/numerics/laplacianfoamnumerics.h"
%include "openfoam/caseelements/numerics/cavitatingfoamnumerics.h"
%include "openfoam/caseelements/numerics/reactingfoamnumerics.h"
%include "openfoam/caseelements/numerics/interphasechangefoamnumerics.h"
%include "openfoam/caseelements/numerics/buoyantpimplefoamnumerics.h"
%include "openfoam/caseelements/numerics/meshingnumerics.h"
%include "openfoam/caseelements/numerics/potentialfreesurfacefoamnumerics.h"
%include "openfoam/caseelements/numerics/fsidisplacementextrapolationnumerics.h"
%include "openfoam/caseelements/numerics/pimplesettings.h"
%include "openfoam/caseelements/numerics/buoyantsimplefoamnumerics.h"
%include "openfoam/caseelements/numerics/tetfemnumerics.h"
%include "openfoam/caseelements/numerics/steadycompressiblenumerics.h"
%include "openfoam/caseelements/numerics/unsteadycompressiblenumerics.h"
%include "openfoam/caseelements/numerics/reactingparcelfoamnumerics.h"
%include "openfoam/caseelements/numerics/fanumerics.h"
%include "openfoam/caseelements/numerics/simpledymfoamnumerics.h"
%include "openfoam/caseelements/numerics/magneticfoamnumerics.h"
%include "openfoam/caseelements/numerics/interfoamnumerics.h"
%include "openfoam/caseelements/numerics/unsteadyincompressiblenumerics.h"
%include "openfoam/caseelements/numerics/potentialfoamnumerics.h"
%include "openfoam/caseelements/numerics/ltsinterfoamnumerics.h"
%include "openfoam/caseelements/thermophysicalcaseelements.h"
%include "openfoam/caseelements/turbulencemodels/smagorinsky_lesmodel.h"
%include "openfoam/caseelements/turbulencemodels/lrr_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/kepsilonbase_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/kepsilon_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/dynsmagorinsky_lesmodel.h"
%include "openfoam/caseelements/turbulencemodels/laminar_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/komegasst2_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/oneeqeddy_lesmodel.h"
%include "openfoam/caseelements/turbulencemodels/dynoneeqeddy_lesmodel.h"
%include "openfoam/caseelements/turbulencemodels/lemoshybrid_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/spalartallmaras_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/komegasst_lowre_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/komegasst_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/komegahe_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/realizablekepsilon_rasmodel.h"
%include "openfoam/caseelements/turbulencemodels/wale_lesmodel.h"
%include "openfoam/caseelements/electromagneticscaseelements.h"
%include "openfoam/caseelements/dynamicmesh/velocitytetfemmotionsolver.h"
%include "openfoam/caseelements/dynamicmesh/displacementfvmotionsolver.h"
%include "openfoam/caseelements/dynamicmesh/solidbodymotiondynamicmesh.h"
%include "openfoam/caseelements/dynamicmesh/rigidbodymotiondynamicmesh.h"
%include "openfoam/caseelements/boundaryconditions/boundarycondition_multiphase.h"
%include "openfoam/caseelements/boundaryconditions/wallbc.h"
%include "openfoam/caseelements/boundaryconditions/velocityinletbc.h"
%include "openfoam/caseelements/boundaryconditions/turbulentvelocityinletbc.h"
%include "openfoam/caseelements/boundaryconditions/boundarycondition_meshmotion.h"
%include "openfoam/caseelements/boundaryconditions/ggibcbase.h"
%include "openfoam/caseelements/boundaryconditions/ggibc.h"
%include "openfoam/caseelements/boundaryconditions/cyclicggibc.h"
%include "openfoam/caseelements/boundaryconditions/cyclicacmibc.h"
%include "openfoam/caseelements/boundaryconditions/mappedvelocityinletbc.h"
%include "openfoam/caseelements/boundaryconditions/symmetrybc.h"
%include "openfoam/caseelements/boundaryconditions/potentialfreesurfacebc.h"
%include "openfoam/caseelements/boundaryconditions/overlapggibc.h"
%include "openfoam/caseelements/boundaryconditions/boundarycondition_turbulence.h"
%include "openfoam/caseelements/boundaryconditions/emptybc.h"
%include "openfoam/caseelements/boundaryconditions/boundarycondition_heat.h"
%include "openfoam/caseelements/boundaryconditions/mixingplaneggibc.h"
%include "openfoam/caseelements/boundaryconditions/massflowbc.h"
%include "openfoam/caseelements/boundaryconditions/simplebc.h"
%include "openfoam/caseelements/boundaryconditions/cyclicpairbc.h"
%include "openfoam/caseelements/boundaryconditions/compressibleinletbc.h"
%include "openfoam/caseelements/boundaryconditions/pressureoutletbc.h"
%include "openfoam/caseelements/boundaryconditions/exptdatainletbc.h"
%include "openfoam/caseelements/boundaryconditions/suctioninletbc.h"
%include "openfoam/caseelements/basic/minimumtimesteplimit.h"
%include "openfoam/caseelements/basic/mirrormesh.h"
%include "openfoam/caseelements/basic/srfoption.h"
%include "openfoam/caseelements/basic/twophasetransportproperties.h"
%include "openfoam/caseelements/basic/copyfiles.h"
%include "openfoam/caseelements/basic/cavitationtwophasetransportproperties.h"
%include "openfoam/caseelements/basic/singlephasetransportmodel.h"
%include "openfoam/caseelements/basic/gravity.h"
%include "openfoam/caseelements/basic/decomposepardict.h"
%include "openfoam/caseelements/basic/volumedrag.h"
%include "openfoam/caseelements/basic/constantpressuregradientsource.h"
%include "openfoam/caseelements/basic/porouszone.h"
%include "openfoam/caseelements/basic/customdictentries.h"
%include "openfoam/caseelements/basic/limitquantities.h"
%include "openfoam/caseelements/basic/setfieldsconfiguration.h"
%include "openfoam/caseelements/basic/source.h"
%include "openfoam/caseelements/basic/passivescalar.h"
%include "openfoam/caseelements/basic/mrfzone.h"
%include "openfoam/caseelements/basic/fixedvalueconstraint.h"
%include "openfoam/caseelements/basic/pressuregradientsource.h"
%include "openfoam/caseelements/basic/wallheatflux.h"

%rename(Cylinder_Parameters) Cylinder::Parameters;

%include "openfoam/blockmesh_templates.h"

%include "code_aster/caexportfile.h"
%include "code_aster/codeasterrun.h"
