/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering 
 * Copyright (C) 2014  Hannes Kroeger <hannes@kroegeronline.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 */

#include "sketch.h"
#include "parser.h"
#include "base/exception.h"
#include "boost/algorithm/string.hpp"
#include "boost/format.hpp"
#include "base/tools.h"
#include "base/casedirectory.h"

#include "datum.h"
#include "featureset.h"
#include "cadfeatures/importsolidmodel.h"

#include "TColStd_Array1OfInteger.hxx"
#include "GC_MakeArcOfCircle.hxx"
#include "BRepClass_FaceClassifier.hxx"
#include "BRepAdaptor_Curve.hxx"
#include "BRepGProp.hxx"
#include "GProp_GProps.hxx"
#include "BRepTools.hxx"

#include <chrono>



using namespace boost;
using namespace boost::filesystem;
using namespace boost::algorithm;

namespace qi = boost::spirit::qi;
namespace repo = boost::spirit::repository;
namespace phx   = boost::phoenix;


namespace insight {
namespace cad {




namespace {


/**
 * a closed contour in the sketch plane together with
 * the finite planar face, which it bounds
 */
struct ClosedContour
{
    TopoDS_Wire wire;
    TopoDS_Face face; // properly oriented, finite face bounded by wire
    double area;

    ClosedContour(const gp_Pln& pln, const TopoDS_Wire& w)
        : wire(w)
    {
        // Inside=true: orientation is corrected such that the face is finite
        BRepBuilderAPI_MakeFace mf(pln, w, true);
        if (!mf.IsDone())
            throw insight::Exception("Sketch: could not create face from closed contour!");
        face=mf.Face();

        GProp_GProps props;
        BRepGProp::SurfaceProperties(face, props);
        area=std::fabs(props.Mass());
    }

    /**
     * checks, if the other contour lies inside this contour.
     * Points on the other contour are classified against the face of this contour.
     * Points on the boundary (touching contours) are skipped.
     */
    bool contains(const ClosedContour& o, double tol) const
    {
        for (TopExp_Explorer ex(o.wire, TopAbs_EDGE); ex.More(); ex.Next())
        {
            BRepAdaptor_Curve c(TopoDS::Edge(ex.Current()));
            for (double t: {0.5, 0.25, 0.75})
            {
                gp_Pnt p = c.Value(
                    c.FirstParameter()
                    + t*(c.LastParameter()-c.FirstParameter()) );

                BRepClass_FaceClassifier fc(face, p, tol);
                auto st=fc.State();
                if (st==TopAbs_IN)
                    return true;
                else if (st==TopAbs_OUT)
                    return false;
                // TopAbs_ON: undecided, try next point
            }
        }
        return false;
    }
};




/**
 * Creates faces from a set of closed, non-intersecting contours.
 * Each contour's nesting depth is determined.
 * Contours at even depth (0, 2, ...) form outer boundaries of faces,
 * contours at odd depth are holes in their enclosing contour.
 */
std::vector<TopoDS_Face> buildFacesFromNestedContours(
    std::vector<ClosedContour> contours,
    double tol )
{
    // a contour can only be contained in contours of larger area
    std::sort(
        contours.begin(), contours.end(),
        [](const ClosedContour& a, const ClosedContour& b)
        { return a.area > b.area; }
        );

    const int n=contours.size();
    std::vector<int> parent(n, -1), depth(n, 0);
    for (int i=0; i<n; ++i)
    {
        // the direct parent is the smallest enclosing contour
        for (int j=i-1; j>=0; --j)
        {
            if (contours[j].contains(contours[i], tol))
            {
                parent[i]=j;
                depth[i]=depth[j]+1;
                break;
            }
        }
    }

    // collect the holes of each outer contour
    std::map<int, std::vector<int> > holes;
    for (int i=0; i<n; ++i)
    {
        if (depth[i]%2==0)
            holes[i];
        else
            holes[parent[i]].push_back(i);
    }

    std::vector<TopoDS_Face> faces;
    for (const auto& h: holes)
    {
        if (h.second.empty())
        {
            faces.push_back(contours[h.first].face);
        }
        else
        {
            BRepBuilderAPI_MakeFace mf(contours[h.first].face);
            for (int i: h.second)
            {
                // holes need to be oriented opposite to the outer wire
                mf.Add(
                    TopoDS::Wire(
                        BRepTools::OuterWire(contours[i].face).Reversed() ) );
            }
            if (!mf.IsDone())
                throw insight::Exception("Sketch: could not create face with holes!");
            faces.push_back(mf.Face());
        }
    }

    return faces;
}


}



defineType(Sketch);
addToStaticFunctionTable(Feature, Sketch, insertrule);




size_t Sketch::calcHash() const
{
  ParameterListHash p;
  p+=*pl_;
  try
  {
    // try to incorporate file time stamp etc
    p+=sharedModelFilePath(fn_.string());
  }
  catch (...)
  {
    // if file is non-existing, use filename only
    p+=fn_.string();
  }
  p+=ln_;
  for (SketchVarList::const_iterator it=vars_.begin(); it!=vars_.end(); it++)
  {
    p+=boost::fusion::at_c<0>(*it);
    p+=boost::fusion::at_c<1>(*it)->value();
  }
  p+=tol_;
  return p.getHash();
}




Sketch::Sketch
(
  DatumPtr pl, 
  const boost::filesystem::path& fn, 
  const std::string& ln, 
  const SketchVarList& vars,
  double tol
)
: pl_(pl),
  fn_(fn),
  ln_(ln),
  vars_(vars),
  tol_(tol)
{}



Sketch::Sketch(const Sketch&o, TreeCloneMap& tcm)
    : Feature(o, tcm), CL(pl_), fn_(o.fn_), ln_(o.ln_), tol_(o.tol_)
{
    for (auto& v: o.vars_)
    {
        vars_.push_back(SketchVar{
            boost::fusion::get<0>(v),
            tcm.clone(boost::fusion::get<1>(v))
        });
    }
}


void Sketch::replaceDependency(const DependencyReplacement& repl)
{
    repl(pl_);
    for (auto& v: vars_)
    {
        repl(boost::fusion::get<1>(v));
    }
    invalidate();
}

void Sketch::addDependencies(DependencyList& dl) const
{
    DepListInserter(dl, "pl_")(pl_);
    for (auto& v: vars_)
    {
        DepListInserter(dl, boost::fusion::get<0>(v))
            (boost::fusion::get<1>(v));
    }
}




void Sketch::build()
{
    insight::CurrentExceptionContext ex("building sketch "+featureSymbolName());
    ExecTimer t("Sketch::build() ["+featureSymbolName()+"]");
    
        if (!pl_->providesPlanarReference())
            throw insight::Exception("Sketch: Planar reference required!");

        boost::filesystem::path infilename = fn_;
        if (!exists(infilename))
            infilename=sharedModelFilePath(fn_.string());

        boost::filesystem::path filename = fn_;
        std::string layername = ln_;

        std::string ext=fn_.extension().string();
        boost::algorithm::to_lower(ext);
        //   cout<<ext<<endl;

        Handle(TopTools_HSequenceOfShape) ws;

        if (ext==".fcstd")
        {
            // don't use /tmp as FreeCAD might be in a snap
            // and from within a snap, the hosts /tmp is inaccessible
            CaseDirectory tmpdir(false);

            filename =
                boost::filesystem::unique_path( tmpdir / "%%%%-%%%%-%%%%-%%%%.dxf" );
            boost::filesystem::path macrofilename =
                boost::filesystem::unique_path( tmpdir / "%%%%-%%%%-%%%%-%%%%.FCMacro" );
#warning behaviour in freecad has changed
            //layername="0";

            std::string vargs="";
            for (SketchVarList::const_iterator it=vars_.begin(); it!=vars_.end(); it++)
            {
                std::string vname=boost::fusion::at_c<0>(*it);
                double vval=boost::fusion::at_c<1>(*it)->value();
                if (starts_with(vname, "Constraint"))
                {
                    try
                    {
                        int vid;
                        vname.erase(0,10);
                        vid=lexical_cast<int>(vname);
                        vargs+=str(format("  obj.setDatum(%d, %g)\n") % vid % vval );
                    }
                    catch (...)
                    {
                    }
                }
                else
                {
                    vargs+=str(format("  obj.setDatum('%s', %g)\n") % vname % vval );
                }
            }

            {
                std::ofstream mf(macrofilename.c_str());
                mf << str( format(
                               "import FreeCAD\n"
                               "import importDXF\n"

                               "FreeCAD.open(\"%s\")\n"
                               "__objs__=[]\n"
                               "doc=FreeCAD.getDocument( \"%s\" );\n"
                               //"print dir(doc)\n"
                               "obj=None\n"
                               "for o in doc.Objects:\n"
                               " if (o.Label==\"%s\"):\n"
                               "  obj=o\n"
                               +vargs+
                               "  break\n"
                               "\n"
                               "__objs__.append(obj)\n"
                               "doc.recompute()\n"
                               "importDXF.export(__objs__, \"%s\")\n"
                               "del __objs__\n")
                           % infilename.string()
                           % infilename.filename().stem().string()
                           % ln_
                           % filename.string()
                         );
            }

            std::string cmd1 = str( format("FreeCADCmd %s") % macrofilename );
            std::string cmd2 = str( format("freecadcmd %s") % macrofilename );  // system-installed in debian..
            std::string cmd3 = str( format("freecad --console < %s") % macrofilename );

            if ( ::system( cmd1.c_str() ) || !boost::filesystem::exists(filename) )
            {
                if ( ::system( cmd2.c_str() ) || !boost::filesystem::exists(filename) )
                {
                    if ( ::system( cmd3.c_str() ) || !boost::filesystem::exists(filename) )
                    {
                        throw insight::Exception("Conversion of FreeCAD file "+infilename.string()+" into DXF "+filename.string()+" failed!");
                    }
                }
            }

            ws = DXFReader(filename, ".*").Wires(tol_);
        }
        else if (ext==".psketch")
        {
            filename=boost::filesystem::unique_path( temp_directory_path() / "%%%%-%%%%-%%%%-%%%%.dxf" );
            layername="0";

            std::string vargs="";
            for (SketchVarList::const_iterator it=vars_.begin(); it!=vars_.end(); it++)
            {
                std::string vname=boost::fusion::at_c<0>(*it);
                double vval=boost::fusion::at_c<1>(*it)->value();
                vargs+=" -v"+vname+"="+toString(vval);
            }

            std::string cmd = str( format("psketchercmd %s -o %s") % infilename % filename ) + vargs;
            std::cout<<"CMD=\""<<cmd<<"\""<<std::endl;
            if ( ::system( cmd.c_str() ) || !boost::filesystem::exists(filename) )
            {
                throw insight::Exception("Conversion of pSketch file "+infilename.string()+" into DXF "+filename.string()+" failed!");
            }

            ws = DXFReader(filename, ".*").Wires(tol_);
        }
        else if (ext==".dxf")
        {
            ws = DXFReader(filename, "^"+layername+"$").Wires(tol_);
        }
        else
            throw insight::UnhandledSelection("unrecognized file extension: "+ext);

//        TopoDS_Wire w = DXFReader(filename, layername).Wire(tol_);
//        providedSubshapes_["OuterWire"]=FeaturePtr(new Feature(w));
        if (ws->Length()==1)
        {
            providedSubshapes_["OuterWire"]=Import::create(ws->Value(1));
        }
        else
        {
            for (int i=0; i<ws->Length(); ++i)
            {
                providedSubshapes_[
                        str(format("OuterWire%d")%(i+1))]=
                        Import::create(ws->Value(i+1));
            }
        }

        gp_Trsf tr;
        gp_Ax3 ax=*pl_;
        tr.SetTransformation(ax);

        // transform all wires into the sketch plane,
        // separate closed contours from open wires
        gp_Pln pln(ax);
        std::vector<TopoDS_Wire> openWires;
        std::vector<ClosedContour> contours;
        for (auto w=1; w<=ws->Length(); ++w)
        {
            auto shape=ws->Value(w);
            BRepBuilderAPI_Transform btr(shape, tr.Inverted(), true);
            TopoDS_Wire tw=TopoDS::Wire(btr.Shape());

            if (shape.Closed())
                contours.push_back(ClosedContour(pln, tw));
            else
                openWires.push_back(tw);
        }

        BRep_Builder bb;
        TopoDS_Compound result;
        bb.MakeCompound ( result );

        for (const auto& f: buildFacesFromNestedContours(contours, tol_))
            bb.Add ( result, f );

        for (const auto& w: openWires)
            bb.Add ( result, w );

        setShape(result);

}




void Sketch::executeEditor()
{

    bool is_new_file=false;
    boost::filesystem::path infilename = fn_;
    std::string layername = ln_;

    std::string ext=fn_.extension().string();
    boost::algorithm::to_lower(ext);

    if (!exists(infilename))
    {
        try
        {
            infilename=sharedModelFilePath(fn_.string());
        }
        catch (...)
        {
            is_new_file=true;
        }
    }


    if (ext==".fcstd")
    {
        boost::filesystem::path macrofilename =
            boost::filesystem::unique_path( temp_directory_path() / "%%%%-%%%%-%%%%-%%%%.FCMacro" );
        layername="0";

        {
            std::string vargs="";
            if (!is_new_file)
            {
                for (SketchVarList::const_iterator it=vars_.begin(); it!=vars_.end(); it++)
                {
                    std::string vname=boost::fusion::at_c<0>(*it);
                    double vval=boost::fusion::at_c<1>(*it)->value();
                    if (starts_with(vname, "Constraint"))
                    {
                        try
                        {
                            int vid;
                            vname.erase(0,10);
                            vid=lexical_cast<int>(vname);
                            vargs+=str(format(" obj.setDatum(%d, %g)\n") % vid % vval );
                        }
                        catch (...)
                        {
                        }
                    }
                    else
                    {
                        vargs+=str(format(" obj.setDatum('%s', %g)\n") % vname % vval );
                    }
                }
            }

            std::ofstream mf(macrofilename.c_str());
            mf << 
            "import FreeCAD, FreeCADGui\n";
            
            if (!is_new_file)
            {
                mf << 
                "FreeCAD.open(\""<<infilename.string()<<"\")\n"
                "doc=FreeCAD.getDocument( \""<<infilename.filename().stem().string()<<"\" );\n";
            } else 
            {
                mf << 
                "doc=FreeCAD.newDocument( \""<<infilename.filename().stem().string()<<"\" )\n"
                "doc.saveAs(\"" << boost::filesystem::absolute(infilename).string() << "\")\n";
            }
            
            mf << 
            "FreeCADGui.ActiveDocument=doc\n"
            "obj=None\n"
            "objname=\""+ln_+"\"\n"
            "for o in doc.Objects:\n"
            " if (o.Label==\""+ln_+"\"):\n"
            "  obj=o\n"
            "  objname=o.Name\n"
            "  break\n"
            "if not obj is None:\n"
            + vargs+
            " doc.recompute()\n"
            "else:\n"
            " doc.addObject('Sketcher::SketchObject','"+ln_+"')\n"
            "FreeCADGui.activeDocument().setEdit(objname)\n"
            ;

        }
        

        std::string cmd1 = str( format("FreeCAD %s") % macrofilename );
        std::string cmd2 = str( format("freecad %s") % macrofilename ); // system-installed freecad in debian...

        if ( ::system( cmd1.c_str() ) )
        {
            if ( ::system( cmd2.c_str() ) )
            {
                throw insight::Exception("Execution of command \""+cmd2+"\" failed!");
            }
        }
        boost::filesystem::remove(macrofilename);

    }
    else
    {
        throw insight::Exception("Not implemented: starting other editor than FreeCAD!");
    }
}

Sketch::operator const TopoDS_Face& () const
{
  if (shape().ShapeType()!=TopAbs_FACE)
    throw insight::Exception("Shape is not a face: presumably, original wire was not closed");
  return TopoDS::Face(shape());
}

bool Sketch::isSingleFace() const
{
  return (shape().ShapeType()==TopAbs_FACE);
}


void Sketch::insertrule(parser::ISCADParser& ruleset)
{
  ruleset.modelstepFunctionRules.add
  (
    "Sketch",	
    typename parser::ISCADParser::ModelstepRulePtr(new typename parser::ISCADParser::ModelstepRule( 

    ( '(' > ruleset.r_datumExpression > ',' 
	  > ruleset.r_path 
	  > ( ( ',' >> ruleset.r_string ) | qi::attr(std::string("sketch")) )
	  > ( ( ',' >> (ruleset.r_identifier > '=' > ruleset.r_scalarExpression )% ',' ) | qi::attr(SketchVarList()) )
	  > ( ( ',' >> qi::double_ ) | qi::attr(1e-3) ) > 
      ')' ) 
    [ qi::_val = phx::bind(
                       &Sketch::create<DatumPtr,const boost::filesystem::path&,
                                       const std::string&, const SketchVarList&,
                                       double>,
                       qi::_1, qi::_2, qi::_3, qi::_4, qi::_5) ]
      
    ))
  );
}




}
}
