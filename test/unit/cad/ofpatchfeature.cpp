#include <iostream>
#include <cmath>

#include "base/exception.h"
#include "openfoam/ofpatchcadfeature.h"
#include "cadfeature.h"
#include "cadfeatures/stl.h"
#include "cadfeatures/openfoampatches.h"
#include "cadpostprocactions/surfacequeries.h"
#include "cadparameters/constantvector.h"
#include "cadparameters/constantscalar.h"
#include "cadmodel.h"
#include "cadfeatures.h"
#include "featurecache.h"
#include "parser.h"

#include "BRep_Tool.hxx"
#include "TopoDS.hxx"
#include "Poly_Triangulation.hxx"

#include "boost/filesystem.hpp"

using namespace insight;
namespace fs = boost::filesystem;


Handle(Poly_Triangulation) triangulation(cad::FeaturePtr feat)
{
    TopoDS_Shape s = feat->shape();
    insight::assertion(s.ShapeType()==TopAbs_FACE, "expected a single face");

    TopLoc_Location loc;
    auto tri = BRep_Tool::Triangulation(TopoDS::Face(s), loc);
    insight::assertion(!tri.IsNull(), "no triangulation present");
    return tri;
}


int nTriangles(cad::FeaturePtr feat)
{
    return triangulation(feat)->NbTriangles();
}


void testSinglePatch(const fs::path& caseDir)
{
    auto feat = cad::readOpenFOAMPatchAsFeature(caseDir, "rotor");

    auto tri = triangulation(feat);
    std::cout<<"nodes="<<tri->NbNodes()<<", triangles="<<tri->NbTriangles()<<std::endl;

    // 192 quads with 384 points; STL splits points at sharp edges
    insight::assertion(tri->NbNodes()>=384, "unexpected number of nodes");
    insight::assertion(tri->NbTriangles()==2*192, "unexpected number of triangles");

    // usable in place of STL
    insight::assertion(
        dynamic_cast<const cad::STL*>(feat.get())!=nullptr,
        "feature is not an STL" );
    insight::assertion(
        feat->getDatumScalars().count("isSTLGeometry"),
        "isSTLGeometry is not set" );
}


void testPatternSelection(const fs::path& caseDir)
{
    int nRotor = nTriangles(cad::OpenFOAMPatches::create(caseDir, cad::OpenFOAMPatches::PatchNamePatterns{"rotor"}));
    int nStator = nTriangles(cad::OpenFOAMPatches::create(caseDir, cad::OpenFOAMPatches::PatchNamePatterns{"stator"}));
    int nBoth = nTriangles(cad::OpenFOAMPatches::create(caseDir, cad::OpenFOAMPatches::PatchNamePatterns{"rotor", "stator"}));
    int nRegex = nTriangles(cad::OpenFOAMPatches::create(caseDir, cad::OpenFOAMPatches::PatchNamePatterns{"(rotor|stator)"}));
    int nAll = nTriangles(cad::OpenFOAMPatches::create(caseDir));

    std::cout<<"rotor="<<nRotor<<", stator="<<nStator<<", both="<<nBoth
              <<", regex="<<nRegex<<", all="<<nAll<<std::endl;

    insight::assertion(nBoth==nRotor+nStator, "pattern list: unexpected number of triangles");
    insight::assertion(nRegex==nBoth, "regex: unexpected number of triangles");
    insight::assertion(nAll>nBoth, "all patches: unexpected number of triangles");

    // polyMesh directory given directly
    int nDirect = nTriangles(cad::OpenFOAMPatches::create(
        caseDir/"constant"/"polyMesh", cad::OpenFOAMPatches::PatchNamePatterns{"rotor"}));
    insight::assertion(nDirect==nRotor, "polyMesh dir: unexpected number of triangles");

    bool thrown=false;
    try
    {
        cad::OpenFOAMPatches::create(caseDir, cad::OpenFOAMPatches::PatchNamePatterns{"nonexisting"})
            ->checkForBuildDuringAccess();
    }
    catch (const std::exception& e)
    {
        std::cout<<"expected error: "<<e.what()<<std::endl;
        thrown=true;
    }
    insight::assertion(thrown, "no-match pattern did not throw");
}


void testSubshapes(const fs::path& caseDir)
{
    auto feat = cad::OpenFOAMPatches::create(
        caseDir, cad::OpenFOAMPatches::PatchNamePatterns{"rotor|stator"});

    for (const std::string pn: {"rotor", "stator"})
    {
        auto ss = feat->subshape(pn);
        insight::assertion(
            dynamic_cast<const cad::STL*>(ss.get())!=nullptr,
            "subshape "+pn+" is not an STL" );
        insight::assertion(
            ss->getDatumScalars().count("isSTLGeometry"),
            "subshape "+pn+": isSTLGeometry is not set" );
        insight::assertion(
            nTriangles(ss)==2*192,
            "subshape "+pn+": unexpected number of triangles" );
        insight::assertion(
            dynamic_cast<const cad::OpenFOAMPatches*>(ss.get())!=nullptr,
            "subshape "+pn+" is not an OpenFOAMPatches feature" );
        insight::assertion(
            ss->hash()==cad::OpenFOAMPatches::create(caseDir, cad::OpenFOAMPatches::PatchNamePatterns{pn})->hash(),
            "subshape "+pn+": hash differs from standalone feature" );
    }

    bool thrown=false;
    try { feat->subshape("AMI1"); }
    catch (...) { thrown=true; }
    insight::assertion(thrown, "unselected patch AMI1 is provided as subshape");

    auto all = cad::OpenFOAMPatches::create(caseDir);
    int nSum=0;
    for (const auto& ss: all->providedSubshapes())
        nSum+=nTriangles(ss.second);
    std::cout<<"all: "<<all->providedSubshapes().size()<<" subshapes, "<<nSum<<" triangles"<<std::endl;
    insight::assertion(all->providedSubshapes().size()==6, "all: expected 6 subshapes");
    insight::assertion(nSum==nTriangles(all), "all: subshape triangles do not add up");
}


void testCaching(const fs::path& caseDir)
{
    auto l=cad::FeatureCache::Limits::fromEnvironment();
    l.minBuildTime=0.;
    cad::cache.clear();
    cad::cache.setLimits(l);

    auto a = cad::readOpenFOAMPatchAsFeature(caseDir, "rotor");
    a->checkForBuildDuringAccess();

    auto b = cad::readOpenFOAMPatchAsFeature(caseDir, "rotor");
    insight::assertion(a->hash()==b->hash(), "identical features have different hashes");
    insight::assertion(
        b->shape().IsSame(a->shape()),
        "identical feature was not restored from cache" );
    insight::assertion(
        b->subshape("rotor")==a->subshape("rotor"),
        "restored feature does not provide the cached subshape" );

    auto c = cad::readOpenFOAMPatchAsFeature(caseDir, "stator");
    insight::assertion(a->hash()!=c->hash(), "different patterns give same hash");

    // modified mesh must not be taken from cache
    auto tmp = fs::temp_directory_path()/fs::unique_path("ofpatchfeature-%%%%-%%%%");
    auto pmd = tmp/"constant"/"polyMesh";
    fs::create_directories(pmd);
    for (const std::string f: {"boundary", "faces", "points"})
        fs::copy_file(caseDir/"constant"/"polyMesh"/f, pmd/f);

    auto d = cad::readOpenFOAMPatchAsFeature(tmp, "rotor");
    d->checkForBuildDuringAccess();
    auto dh = d->hash();

    fs::last_write_time(pmd/"points", fs::last_write_time(pmd/"points")+10);
    auto e = cad::readOpenFOAMPatchAsFeature(tmp, "rotor");
    insight::assertion(e->hash()!=dh, "hash did not change after mesh modification");
    insight::assertion(
        !e->shape().IsSame(d->shape()),
        "modified mesh was restored from cache" );

    fs::remove_all(tmp);
}


void testParser(const fs::path& caseDir)
{
    std::string scr=
        "s1=OpenFOAMPatches(\""+caseDir.string()+"\");"
        "s2=OpenFOAMPatches(\""+caseDir.string()+"\", 'rotor');"
        "s3=OpenFOAMPatches(\""+caseDir.string()+"\", 'rotor', 'stator', time 'constant');"
        "t=Transform(s2, 10*EX, 0*EX);"
        "s4=OpenFOAMPatches(\""+caseDir.string()+"\", 'rotor', t);"
        "s5=s3.stator;"
        "s6=Transform(s3, 10*EX, 0*EX);"
        ;

    auto m = std::make_shared<cad::Model>();
    int failloc=-1;
    if (!parseISCADModel(scr, m.get(), &failloc))
    {
        throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());
    }

    int n1=nTriangles(m->lookupModelstep("s1"));
    int n2=nTriangles(m->lookupModelstep("s2"));
    int n3=nTriangles(m->lookupModelstep("s3"));
    int n4=nTriangles(m->lookupModelstep("s4"));
    std::cout<<"parsed: "<<n1<<" "<<n2<<" "<<n3<<" "<<n4<<std::endl;
    insight::assertion(n2==2*192, "s2: unexpected number of triangles");
    insight::assertion(n3==4*192, "s3: unexpected number of triangles");
    insight::assertion(n1>n3, "s1: unexpected number of triangles");
    insight::assertion(n4==n2, "s4: unexpected number of triangles");

    // s4 is translated like t
    auto bb2=m->lookupModelstep("s2")->modelBndBox();
    auto bb4=m->lookupModelstep("s4")->modelBndBox();
    insight::assertion(
        fabs(bb4(0,0)-bb2(0,0)-10.)<1e-6,
        "s4: transformation from t was not applied" );

    // subshapes
    insight::assertion(
        nTriangles(m->lookupModelstep("s5"))==2*192,
        "s5: unexpected number of triangles" );
    auto bbs4=m->lookupModelstep("s4")->subshape("rotor")->modelBndBox();
    insight::assertion(
        fabs(bbs4(0,0)-bb2(0,0)-10.)<1e-6,
        "s4.rotor: transformation from t was not applied" );
    auto bbs5=m->lookupModelstep("s5")->modelBndBox();
    auto bbs6=m->lookupModelstep("s6")->subshape("stator")->modelBndBox();
    insight::assertion(
        fabs(bbs6(0,0)-bbs5(0,0)-10.)<1e-6,
        "s6.stator: subshape was not transformed with the parent" );
}


bool near(double a, double b, double tol=1e-9)
{
    return std::fabs(a-b)<tol;
}


void testQueries(const fs::path& caseDir)
{
    using namespace insight::cad;

    auto rotor = OpenFOAMPatches::create(caseDir, OpenFOAMPatches::PatchNamePatterns{"rotor"});
    auto stator = OpenFOAMPatches::create(caseDir, OpenFOAMPatches::PatchNamePatterns{"stator"});
    auto both = OpenFOAMPatches::create(caseDir, OpenFOAMPatches::PatchNamePatterns{"rotor", "stator"});

    auto O=matconst(vec3(0,0,0)), EZ=matconst(vec3(0,0,1));

    double rr=MaxRadius::create(FeaturePtr(rotor), O, EZ)->maxRadius();
    double rs=MaxRadius::create(FeaturePtr(stator), O, EZ)->maxRadius();
    double rss=MaxRadius::create(both->subshape("stator"), O, EZ)->maxRadius();
    std::cout<<"r_rotor="<<rr<<", r_stator="<<rs<<", r_stator(subshape)="<<rss<<std::endl;
    insight::assertion(near(rr, 0.05, 1e-6), "unexpected rotor radius %g", rr);
    insight::assertion(near(rs, 0.1, 1e-6), "unexpected stator radius %g", rs);
    insight::assertion(near(rss, 0.1, 1e-6), "unexpected stator subshape radius %g", rss);

    auto pdr=PlaneDistanceRange::create(FeaturePtr(stator), matconst(vec3(0,0,0.005)), EZ);
    std::cout<<"stator z-range=["<<pdr->minDistance()<<", "<<pdr->maxDistance()<<"]"<<std::endl;
    insight::assertion(
        near(pdr->minDistance(), -0.005) && near(pdr->maxDistance(), 0.005),
        "stator: wrong z distance range" );

    // polygon faces of the mesh
    auto ref=faceSizeStatistics(readPatchSurface(caseDir, "rotor"));
    for (auto f: {FeaturePtr(rotor), both->subshape("rotor")})
    {
        auto st=FaceSizeStatistics::create(f)->statistics();
        insight::assertion(
            st.nFaces==ref.nFaces && near(st.mean, ref.mean) && near(st.min, ref.min)
                && near(st.max, ref.max) && near(st.median, ref.median),
            "rotor: face size statistics differ from reader" );
    }

    // transformed
    gp_Trsf tr; tr.SetTranslation(gp_Vec(10,0,0));
    auto tstator = OpenFOAMPatches::create(
        caseDir, OpenFOAMPatches::PatchNamePatterns{"stator"}, std::string(), std::string("constant"),
        STL::TransformationSpecification(tr) );
    double rts=MaxRadius::create(FeaturePtr(tstator), matconst(vec3(10,0,0)), EZ)->maxRadius();
    insight::assertion(near(rts, 0.1, 1e-6), "unexpected radius of transformed stator %g", rts);
    auto tst=FaceSizeStatistics::create(FeaturePtr(tstator))->statistics();
    auto sst=FaceSizeStatistics::create(FeaturePtr(stator))->statistics();
    insight::assertion(near(tst.mean, sst.mean), "translation changed the face sizes");

    // BRep geometry
    auto cyl = Cylinder::create(O, EZ, scalarconst(1.), false, false);
    double rc=MaxRadius::create(FeaturePtr(cyl), O, EZ)->maxRadius();
    auto pc=PlaneDistanceRange::create(FeaturePtr(cyl), O, matconst(vec3(0,0,2)));
    std::cout<<"cylinder: r="<<rc<<", z-range=["<<pc->minDistance()<<", "<<pc->maxDistance()<<"]"<<std::endl;
    insight::assertion(near(rc, 0.5, 1e-6), "unexpected cylinder radius %g", rc);
    insight::assertion(near(pc->minDistance(), 0, 1e-6) && near(pc->maxDistance(), 1, 1e-6),
                       "unexpected cylinder distance range");

    auto box = Box::create(O, matconst(vec3(1,0,0)), matconst(vec3(0,1,0)), matconst(vec3(0,0,1)));
    double rb=MaxRadius::create(FeaturePtr(box), O, EZ)->maxRadius();
    insight::assertion(near(rb, std::sqrt(2.), 1e-6), "unexpected box radius %g", rb);

    bool thrown=false;
    try { FaceSizeStatistics::create(FeaturePtr(box))->statistics(); }
    catch (const std::exception& e)
    {
        std::cout<<"expected error: "<<e.what()<<std::endl;
        thrown=true;
    }
    insight::assertion(thrown, "FaceSizeStatistics of BRep did not throw");

    // plain STL: unit square, split into two triangles
    OFPatchSurface sq;
    sq.points={0,0,0, 1,0,0, 1,1,0, 0,1,0};
    sq.faceOffsets={0,4};
    sq.faceVerts={0,1,2,3};
    auto stl=STL::create<STL::GeometrySpecification>(toVTKPolyData(sq));
    auto sqst=FaceSizeStatistics::create(FeaturePtr(stl))->statistics();
    insight::assertion(
        sqst.nFaces==2 && near(sqst.mean, std::sqrt(0.5)) && near(sqst.median, std::sqrt(0.5)),
        "STL: unexpected face size statistics" );
}


void testQueriesParser(const fs::path& caseDir)
{
    std::string scr=
        "p=OpenFOAMPatches(\""+caseDir.string()+"\", 'rotor', 'stator');"
        "c=Cylinder(O, EZ, 1);"
        "MaxRadius(r1, O, EZ) << p.stator;"
        "MaxRadius(r2, O, EZ, accuracy 1e-4) << c;"
        "PlaneDistanceRange(d1, O, EZ) << p;"
        "FaceSizeStatistics(f1) << p.rotor;"
        ;

    auto m = std::make_shared<cad::Model>();
    int failloc=-1;
    if (!parseISCADModel(scr, m.get(), &failloc))
    {
        throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());
    }

    int nMR=0, nPD=0, nFS=0;
    for (const auto& pa: m->postprocActions())
    {
        std::cout<<pa.first<<":"<<std::endl;
        pa.second->execute(std::cout);
        if (auto mr=std::dynamic_pointer_cast<cad::MaxRadius>(pa.second))
        {
            ++nMR;
            insight::assertion(
                near(mr->maxRadius(), 0.1, 1e-6) || near(mr->maxRadius(), 0.5, 1e-6),
                "parsed MaxRadius: unexpected value %g", mr->maxRadius() );
        }
        if (std::dynamic_pointer_cast<cad::PlaneDistanceRange>(pa.second)) ++nPD;
        if (auto fs=std::dynamic_pointer_cast<cad::FaceSizeStatistics>(pa.second))
        {
            ++nFS;
            // mesh faces (quads) of the rotor patch, not triangles
            insight::assertion(
                fs->statistics().nFaces==192,
                "parsed FaceSizeStatistics: expected 192 faces, got %d", int(fs->statistics().nFaces) );
        }
    }
    insight::assertion(nMR==2 && nPD==1 && nFS==1, "not all postprocessing actions were parsed");
}


int main(int argc, char*argv[])
{
    try
    {
        insight::assertion(
            argc==2,
            "specify source dir with Openfoam case as argument!");

        auto caseDir = fs::path(argv[1])/"tutorial_mixerVesselAMI2D";

        testSinglePatch(caseDir);
        testPatternSelection(caseDir);
        testSubshapes(caseDir);
        testCaching(caseDir);
        testParser(caseDir);
        testQueries(caseDir);
        testQueriesParser(caseDir);
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }

    return 0;
}
