
#include "cadfeatures.h"
#include "cadparameters/constantvector.h"
#include "cadparameters/constantscalar.h"
#include "dependencyreplacement.h"

using namespace insight;
using namespace insight::cad;


FeaturePtr unitBox(double lx=1.)
{
    return Box::create(
        matconst(vec3(0,0,0)),
        matconst(vec3(lx,0,0)),
        matconst(vec3(0,1,0)),
        matconst(vec3(0,0,1)) );
}


void testSubshapesOfCompound()
{
    const std::string passiveWallsName="passiveWalls";
    const std::string airExchangeSurfaceName="airExchangeSurface";

    auto geo = cad::Cylinder::create(
        cad::matconst(vec3(0,0,0)),
        cad::matconst(vec3(0,0,1)),
        cad::scalarconst(1),
        false, false );

    auto exf = insight::cad::makeFaceFeatureSet(
        geo, "maximal(area)");
    auto wallf = insight::cad::makeFaceFeatureSet(
        geo, "!in(%0)",
        {exf} );

    auto ex = cad::Import::create(exf);
    auto w = cad::Import::create(wallf);
    std::cout<<"PW_0 ("<<w->hash()<<")"<<std::endl;
    std::cout<<"AES_0 ("<<ex->hash()<<")"<<std::endl;

    auto vp = cad::Compound::create(
        cad::CompoundFeatureMap
        {
            { passiveWallsName,
             cad::Import::create(wallf) },
            { airExchangeSurfaceName,
             cad::Import::create(exf) }
        } );

    auto pwn = vp->subshape(passiveWallsName);
    auto aes = vp->subshape(airExchangeSurfaceName);

    std::cout<<"PW ("<<pwn->hash()<<")"<<std::endl;
    std::cout<<"AES ("<<aes->hash()<<")"<<std::endl;

    insight::assertion(
     !pwn->shape().IsEqual(aes->shape()),
        "both shapes must not be identical!");
}


void testRestoreAcrossGenerations()
{
    cache.clear();

    auto a = unitBox();
    a->checkForBuildDuringAccess();

    // second generation: restored from a
    auto b = unitBox();
    insight::assertion(
        b->shape().IsSame(a->shape()),
        "identical feature was not restored from cache" );

    // third generation, after the first one is gone: restored from b
    auto ashape = a->shape();
    a.reset();
    auto c = unitBox();
    insight::assertion(
        c->shape().IsSame(ashape),
        "cache entry was lost after the original feature was released" );

    // a different feature must not be restored
    auto d = unitBox(2.);
    insight::assertion(
        !d->shape().IsSame(ashape),
        "different feature was restored from cache" );
}


void testInputsAreKeptOnRestore()
{
    cache.clear();

    auto a = unitBox();
    a->setDensity(scalarconst(1000.));
    a->checkForBuildDuringAccess();

    auto b = unitBox();
    b->setDensity(scalarconst(2000.));
    b->checkForBuildDuringAccess();

    insight::assertion(
        b->shape().IsSame(a->shape()),
        "identical feature was not restored from cache" );
    insight::assertion(
        fabs(b->density()-2000.)<1e-10,
        "density was overwritten by the cached feature" );
    insight::assertion(
        fabs(b->mass()-2000.)<1e-6,
        "wrong mass of restored feature" );
}


void testInvalidatedFeatureIsNotReused()
{
    cache.clear();

    auto L1=matconst(vec3(1,0,0));
    auto a = Box::create(
        matconst(vec3(0,0,0)), L1,
        matconst(vec3(0,1,0)),
        matconst(vec3(0,0,1)) );
    a->checkForBuildDuringAccess();
    insight::assertion(
        fabs(a->modelVolume()-1.)<1e-10, "unexpected volume" );

    // change input of a and rebuild it
    a->replaceDependency(
        DependencyReplacement(L1.get(), matconst(vec3(3,0,0))) );
    a->checkForBuildDuringAccess();
    insight::assertion(
        fabs(a->modelVolume()-3.)<1e-10, "feature was not rebuilt after input change" );

    // a fresh feature with the original inputs must not get a's new result
    auto b = unitBox();
    insight::assertion(
        fabs(b->modelVolume()-1.)<1e-10,
        "feature got the result of an invalidated feature from the cache" );
}


void testOptionalInputsAreDistinguished()
{
    auto m = unitBox();
    auto a = matconst(vec3(1,0,0));
    auto b = matconst(vec3(0,0,1));

    auto t1 = Transform::create(m, a, b, ScalarPtr()); // trans=a, rot=b
    auto t2 = Transform::create(m, a, b); // rot=a, rotorg=b

    insight::assertion(
        t1->hash()!=t2->hash(),
        "translation/rotation and rotation/origin must have different hashes" );
}


FeatureCache::Limits retainAll()
{
    auto l=FeatureCache::Limits::fromEnvironment();
    l.minBuildTime=0.;
    l.maxOrphanMemory=1024*1024*1024;
    l.maxOrphans=1000;
    l.maxOrphanAge=0.;
    return l;
}


void testOrphansAreRetained()
{
    cache.clear();
    cache.setLimits(retainAll());

    auto a = unitBox();
    a->checkForBuildDuringAccess();
    auto ashape = a->shape();
    a.reset();

    auto s=cache.statistics();
    insight::assertion(
        s.nOrphans==1,
        "expected one orphan, got %d", int(s.nOrphans) );

    // the original feature is gone, but its result was retained
    auto b = unitBox();
    insight::assertion(
        b->shape().IsSame(ashape),
        "result was not retained after the feature was released" );

    // b took over the entry: it is live now
    s=cache.statistics();
    insight::assertion(
        s.nOrphans==0 && s.nRetained==1,
        "expected one live retained entry, got %d retained, %d orphans",
        int(s.nRetained), int(s.nOrphans) );
}


void testCheapFeaturesAreNotRetained()
{
    cache.clear();
    auto l=retainAll();
    l.minBuildTime=1e9;
    cache.setLimits(l);

    auto a = unitBox();
    a->checkForBuildDuringAccess();
    auto ashape = a->shape();

    // while a is alive, it is reused
    auto b = unitBox();
    insight::assertion(
        b->shape().IsSame(ashape),
        "identical live feature was not restored from cache" );

    a.reset();
    b.reset();
    insight::assertion(
        cache.statistics().nRetained==0,
        "cheap feature was retained" );

    auto c = unitBox();
    insight::assertion(
        !c->shape().IsSame(ashape),
        "cheap feature was restored after it was released" );
}


void testOrphanCountLimit()
{
    cache.clear();
    auto l=retainAll();
    l.maxOrphans=2;
    cache.setLimits(l);

    // live entries do not count and are never evicted
    auto live = unitBox(10.);
    live->checkForBuildDuringAccess();

    for (int i=1; i<=5; ++i)
    {
        auto f = unitBox(double(i));
        f->checkForBuildDuringAccess();
    }
    cache.trim();

    auto s=cache.statistics();
    insight::assertion(
        s.nOrphans==2,
        "expected two orphans, got %d", int(s.nOrphans) );
    insight::assertion(
        s.nRetained==3,
        "expected three retained entries, got %d", int(s.nRetained) );

    auto liveAgain = unitBox(10.);
    insight::assertion(
        liveAgain->shape().IsSame(live->shape()),
        "live entry was evicted" );
}


void testOrphanMemoryLimit()
{
    cache.clear();
    auto l=retainAll();
    cache.setLimits(l);

    auto a = unitBox();
    a->checkForBuildDuringAccess();
    a.reset();
    cache.trim();

    auto s=cache.statistics();
    insight::assertion(
        s.nOrphans==1 && s.orphanMemory>0,
        "orphan memory was not estimated" );

    // shrink the budget below the orphan's size
    l.maxOrphanMemory=s.orphanMemory-1;
    cache.setLimits(l);
    s=cache.statistics();
    insight::assertion(
        s.nOrphans==0,
        "orphan exceeding the memory budget was not evicted" );
}


void testDerivedResultsAreRetained()
{
    cache.clear();
    cache.setLimits(retainAll());

    // Transform has additional result members (copyResultsFrom override)
    auto t = Transform::create(unitBox(), matconst(vec3(1,2,3)), matconst(vec3(0,0,0)), ScalarPtr());
    t->checkForBuildDuringAccess();
    auto tshape=t->shape();
    double v=t->modelVolume();
    t.reset();

    auto t2 = Transform::create(unitBox(), matconst(vec3(1,2,3)), matconst(vec3(0,0,0)), ScalarPtr());
    insight::assertion(
        t2->shape().IsSame(tshape),
        "transform was not restored from the retained entry" );
    insight::assertion(
        fabs(t2->modelVolume()-v)<1e-10,
        "wrong volume of restored transform" );
}


int main(int argc, char* argv[])
{
    try
    {
        testSubshapesOfCompound();
        testRestoreAcrossGenerations();
        testInputsAreKeptOnRestore();
        testInvalidatedFeatureIsNotReused();
        testOptionalInputsAreDistinguished();
        testOrphansAreRetained();
        testCheapFeaturesAreNotRetained();
        testOrphanCountLimit();
        testOrphanMemoryLimit();
        testDerivedResultsAreRetained();
        cache.clear();
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }

    return 0;
}
