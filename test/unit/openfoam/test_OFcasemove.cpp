/*
 * Move semantics of OpenFOAMCase:
 * the elements and region cases have to be rebound to the new object,
 * and a case has to be storable in a Supplemented<> quantity.
 */

#include "base/exception.h"
#include "base/supplementedquantity.h"

#include "openfoam/openfoamcase.h"
#include "openfoam/ofes.h"
#include "openfoam/caseelements/numerics/interfoamnumerics.h"
#include "openfoam/caseelements/basic/passivescalar.h"

using namespace insight;


namespace {

std::string ofe;


OpenFOAMCase createCase()
{
    OpenFOAMCase cm(OFEs::get(ofe));

    interFoamNumerics::Parameters p;
    p.overset = interFoamNumerics::Parameters::overset_yes_type();
    cm.insert(new interFoamNumerics(cm, p));
    cm.insert(new PassiveScalar(cm));

    return cm;
}


void checkElementsBoundTo(const OpenFOAMCase& cm)
{
    auto els = cm.findElements<OpenFOAMCaseElement>();
    insight::assertion(els.size()==2, "expected two elements, got %d", int(els.size()));
    for (const auto* e: els)
    {
        insight::assertion(
            &e->OFcase()==&cm,
            "element "+e->name()+" is not bound to the case it belongs to" );
    }
}


std::set<std::string> dictNames(const OpenFOAMCase& cm)
{
    auto d = cm.createDictionaries();
    std::set<std::string> names;
    for (const auto& i: *d) names.insert(i.first);
    return names;
}


void checkCase(const OpenFOAMCase& cm, const std::set<std::string>& expectedDicts)
{
    checkElementsBoundTo(cm);

    insight::assertion(cm.hasField("zoneID"), "overset field zoneID is missing");

    auto d = cm.createDictionaries();
    std::set<std::string> names;
    for (const auto& i: *d) names.insert(i.first);
    insight::assertion(names==expectedDicts, "set of created dictionaries differs");

    auto& solvers = d->lookupDict("system/fvSolution").subDict("solvers");
    insight::assertion(solvers.find("yPsi")!=solvers.end(), "overset solver setup (yPsi) is missing");
}

}


int main(int argc, char* argv[])
{
    try
    {
        insight::assertion(argc==2, "expected exactly one argument: the OpenFOAM version label");
        ofe=argv[1];

        std::set<std::string> expectedDicts;
        {
            auto ref=createCase();
            expectedDicts=dictNames(ref);
        }

        // move construction (from function return)
        {
            OpenFOAMCase cm(createCase());
            checkCase(cm, expectedDicts);

            OpenFOAMCase cm2(std::move(cm));
            checkCase(cm2, expectedDicts);
            insight::assertion(cm.findElements<CaseElement>().empty(), "moved-from case is not empty");
        }

        // move assignment
        {
            OpenFOAMCase cm(OFEs::get(ofe));
            cm = createCase();
            checkCase(cm, expectedDicts);
        }

        // regions
        {
            OpenFOAMCase fresh(OFEs::get(ofe));
            insight::assertion(!fresh.hasParentRegion(), "fresh case has a parent region");

            OpenFOAMCase parent(OFEs::get(ofe));
            auto region = std::make_shared<OpenFOAMCase>(OFEs::get(ofe));
            parent.addRegionCase("solid", region);
            insight::assertion(&region->parentRegion()==&parent, "region not attached");

            OpenFOAMCase movedParent(std::move(parent));
            insight::assertion(&region->parentRegion()==&movedParent, "region not rebound by move construction");
            insight::assertion(!movedParent.hasParentRegion(), "top-level case got a parent region");

            OpenFOAMCase assignedParent(OFEs::get(ofe));
            assignedParent = std::move(movedParent);
            insight::assertion(&region->parentRegion()==&assignedParent, "region not rebound by move assignment");
        }

        // storage in a supplemented quantity
        {
            auto q = std::make_shared<SupplementedQuantity<OpenFOAMCase> >(
                "case",
                SupplementedQuantityBase::ProgressSource(),
                SupplementedQuantityBase::IssueSink(),
                std::function<OpenFOAMCase(ActionProgress&)>(
                    [](ActionProgress&) { return createCase(); } ) );

            Supplemented<OpenFOAMCase> sc{
                std::shared_ptr<const SupplementedQuantity<OpenFOAMCase> >(q) };

            insight::assertion(sc.ok(), "supplemented case computation failed: "+describeException(sc.error()));
            checkCase(sc.get(), expectedDicts);
        }

        std::cout<<"OK"<<std::endl;
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }

    return 0;
}
