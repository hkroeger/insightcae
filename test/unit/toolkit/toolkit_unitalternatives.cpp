#include "base/exception.h"
#include "base/unitalternatives.h"

using namespace insight;


const UnitAlternative* find(const std::vector<UnitAlternative>& l, const std::string& label)
{
    for (const auto& u: l)
        if (u.label==label) return &u;
    return nullptr;
}

void print(const std::string& title, const std::vector<UnitAlternative>& l)
{
    std::cout<<title<<":";
    for (const auto& u: l) std::cout<<" "<<u.label<<"="<<u.factor;
    std::cout<<std::endl;
}

void check(const std::vector<UnitAlternative>& l, const std::string& label, double factor)
{
    auto *u=find(l, label);
    insight::assertion(u!=nullptr, "unit "+label+" missing!");
    insight::assertion(
        fabs(u->factor-factor)<1e-6*fabs(factor),
        "wrong factor for unit "+label+": "+std::to_string(u->factor) );
}

int main(int /*argc*/, char*/*argv*/[])
{
    try
    {
        auto lu=alternativeUnits<si::length>();
        print("length", lu);
        insight::assertion(lu.front().factor==1., "reference unit not first!");
        insight::assertion(lu.front().label=="m", "reference unit label wrong!");
        check(lu, "mm", 1e-3);
        check(lu, "in", 0.0254);
        insight::assertion(find(lu, "km/h")==nullptr, "velocity unit in length list!");
        insight::assertion(find(lu, "kg")==nullptr, "mass unit in length list!");

        auto vu=alternativeUnits<si::velocity>();
        print("velocity", vu);
        insight::assertion(vu.front().factor==1., "reference unit not first!");
        check(vu, "km/h", 1./3.6);
        check(vu, "kn", 1852./3600.);
        insight::assertion(find(vu, "m")==nullptr, "length unit in velocity list!");

        // reference unit different from the SI unit
        auto du=alternativeUnits<si::angle_deg_unit>();
        print("angle (deg)", du);
        insight::assertion(du.front().label=="°", "reference unit not first!");
        check(du, "rad", 180./M_PI);

        // dimension without known alternatives: only the unit itself
        auto tc=alternativeUnits<si::thermal_conductivity>();
        print("thermal conductivity", tc);
        insight::assertion(tc.size()==1 && tc.front().factor==1., "expected only the reference unit!");
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }

    return 0;
}
