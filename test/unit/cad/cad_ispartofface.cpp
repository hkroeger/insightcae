/*
 * selection filter isPartOfFace(<face selection>) for edges and faces
 * (it failed with a TopoDS::Face exception for any selection argument)
 */
#include "base/exception.h"

#include "cadfeature.h"
#include "cadmodel.h"
#include "parser.h"

#include "TopExp_Explorer.hxx"

#include <iostream>

using namespace insight;
using namespace insight::cad;


void check(bool c, const std::string& what)
{
    if (!c)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}


int main(int, char*[])
{
    try
    {
        std::string scr=
            "b = Box(O, 10*EX, 6*EY, 3*EZ);\n"
            "top = b?faces('isPlane && maximal(CoG.z)');\n"
            "sides = b?faces('isPlane && CoG.x < 1e-6');\n"
            "top_edges = b?edges('isPartOfFace(%0)', top);\n"
            "two_faces_edges = b?edges('isPartOfFace(%0)', b?faces('maximal(CoG.z) || minimal(CoG.z)'));\n"
            "same_face = b?faces('isPartOfFace(%0)', top);\n"
            "r = Fillet(top_edges, 1);\n";

        auto m = std::make_shared<cad::Model>();
        int failloc=-1;
        if (!parseISCADModel(scr, m.get(), &failloc))
            throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());

        check(m->lookupFaceFeature("top")->data().size()==1, "one top face");
        check(m->lookupEdgeFeature("top_edges")->data().size()==4, "4 edges of the top face");
        check(m->lookupEdgeFeature("two_faces_edges")->data().size()==8, "8 edges of top and bottom face");
        check(m->lookupFaceFeature("same_face")->data().size()==1, "face selection by isPartOfFace");

        auto r=m->lookupModelstep("r");
        int nf=0;
        for (TopExp_Explorer ex(r->shape(), TopAbs_FACE); ex.More(); ex.Next()) ++nf;
        check(nf==10, "filleted top edges: 10 faces (got "+std::to_string(nf)+")");
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
