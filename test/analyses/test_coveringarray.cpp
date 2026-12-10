#include "coveringarray.h"

#include <iostream>
#include <stdexcept>
#include <string>

using namespace insight::coveringarray;


#define CHECK(cond) \
    if (!(cond)) throw std::runtime_error(std::string("check failed: ")+#cond+" (line "+std::to_string(__LINE__)+")")


Factor factor(const std::string& name, int n, std::vector<Factor::Condition> conds = {})
{
    Factor f;
    f.name=name;
    for (int i=0; i<n; ++i) f.values.push_back(name+std::to_string(i));
    f.conditions=conds;
    return f;
}


bool covered(const Result& r, const Tuple& t)
{
    for (const auto& c: r.configurations)
    {
        bool ok=true;
        for (const auto& e: t)
            if (c[e.first]!=e.second) ok=false;
        if (ok) return true;
    }
    return false;
}


void checkAllPairs(const std::vector<Factor>& fs, const Result& r)
{
    for (size_t a=0; a<fs.size(); ++a)
        for (size_t b=a+1; b<fs.size(); ++b)
            for (size_t va=0; va<fs[a].values.size(); ++va)
                for (size_t vb=0; vb<fs[b].values.size(); ++vb)
                {
                    Tuple t{{int(a), int(va)}, {int(b), int(vb)}};
                    Tuple tc=t;
                    if (!closeActivation(fs, tc)) continue; // infeasible
                    CHECK(covered(r, t));
                }
}


int main()
{
    try
    {
        // plain pairwise
        {
            std::vector<Factor> fs;
            for (int i=0; i<6; ++i) fs.push_back(factor("b"+std::to_string(i), 2));
            auto r=generate(fs, {}, {});
            checkAllPairs(fs, r);
            CHECK(r.uncoverable.empty());
            CHECK(r.configurations.size()<=10); // 64 exhaustive
            std::cout << "6 booleans: " << r.configurations.size() << " configurations" << std::endl;

            auto r2=generate(fs, {}, {});
            CHECK(r2.configurations==r.configurations); // deterministic
        }

        // conditional factors
        {
            std::vector<Factor> fs;
            fs.push_back(factor("sel", 3));
            fs.push_back(factor("child", 2, {{0, {2}}})); // active only if sel==2
            fs.push_back(factor("other", 3));
            auto r=generate(fs, {}, {});
            checkAllPairs(fs, r);
            for (const auto& c: r.configurations)
            {
                CHECK( (c[0]==2) == (c[1]>=0) );
            }
            std::cout << "conditional: " << r.configurations.size() << " configurations" << std::endl;
        }

        // exclusions
        {
            std::vector<Factor> fs;
            for (int i=0; i<4; ++i) fs.push_back(factor("f"+std::to_string(i), 2));
            Exclusion x;
            x.conditions={{0, {1}}, {1, {1}}};
            auto r=generate(fs, {x}, {});
            for (const auto& c: r.configurations)
                CHECK(!(c[0]==1 && c[1]==1));
            CHECK(!covered(r, Tuple{{0,1},{1,1}}));
            CHECK(covered(r, Tuple{{0,1},{1,0}}));
            CHECK(covered(r, Tuple{{0,0},{1,1}}));
            CHECK(r.uncoverable.empty());
            std::cout << "exclusion: " << r.configurations.size() << " configurations" << std::endl;
        }

        // interaction: exhaustive
        {
            std::vector<Factor> fs;
            for (int i=0; i<4; ++i) fs.push_back(factor("t"+std::to_string(i), 3));
            Interaction ia;
            ia.factors={0,1,2};
            auto r=generate(fs, {}, {ia});
            for (int a=0; a<3; ++a)
                for (int b=0; b<3; ++b)
                    for (int c=0; c<3; ++c)
                        CHECK(covered(r, Tuple{{0,a},{1,b},{2,c}}));
            CHECK(r.configurations.size()>=27);
            std::cout << "interaction: " << r.configurations.size() << " configurations" << std::endl;
        }

        std::cout << "PASSED" << std::endl;
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << std::endl;
        return 1;
    }
}
