#include "iscadmodelinspection.h"

#include "cadtypes.h"
#include "cadfeature.h"
#include "cadmodel.h"
#include "cadparameter.h"

#include "TopExp.hxx"
#include "BRepAdaptor_Curve.hxx"
#include "BRepAdaptor_Surface.hxx"
#include "BRepGProp.hxx"
#include "BRepBndLib.hxx"
#include "Bnd_Box.hxx"
#include "GProp_GProps.hxx"
#include "TopTools_IndexedMapOfShape.hxx"

#include <QFile>


using namespace insight::assistant;
typedef ISCADAssistantHost H;


namespace {


H::Vec3 v3(const arma::mat& v)
{
    if (v.n_elem<3)
        return H::Vec3();
    return H::Vec3{v(0), v(1), v(2)};
}


QStringList sortedNames(QStringList l)
{
    l.sort(Qt::CaseInsensitive);
    return l;
}


/**
 * evaluate a property, failures leave it empty
 */
template<class T, class F>
std::optional<T> tryGet(F f)
{
    try
    {
        return f();
    }
    catch (...)
    {
        return std::optional<T>();
    }
}


}




namespace ISCADModelInspection
{


std::shared_ptr<insight::cad::Feature> builtFeature(
    const insight::cad::Model& model,
    const QString& name,
    QString& error )
{
    using insight::cad::FeaturePtr;

    QStringList parts=name.split('.', QString::SkipEmptyParts);
    if (parts.isEmpty())
    {
        error="No feature name given.";
        return FeaturePtr();
    }

    const auto& ms=model.modelsteps();
    auto i=ms.find(parts[0].toStdString());
    if (i==ms.end())
    {
        QStringList known;
        for (const auto& m: ms)
            known<<QString::fromStdString(m.first);
        error=QString("Unknown feature \"%1\". Features of the model: %2")
                .arg(parts[0], known.isEmpty() ? QString("(none)") : sortedNames(known).join(", "));
        return FeaturePtr();
    }

    FeaturePtr f=i->second;
    QString path=parts[0];
    for (int k=1; k<=parts.size(); ++k)
    {
        // accessing an unbuilt feature would build it here
        if (!f || !f->valid())
        {
            error=QString("Feature \"%1\" has not been built. "
                          "Call rebuild first (it might also be beyond the range of a partial rebuild).")
                    .arg(path);
            return FeaturePtr();
        }
        if (k==parts.size())
            break;

        const auto& subs=f->providedSubshapes();
        auto j=subs.find(parts[k].toStdString());
        if (j==subs.end())
        {
            QStringList known;
            for (const auto& sf: subs)
                known<<QString::fromStdString(sf.first);
            error=QString("Feature \"%1\" has no sub-feature \"%2\". Sub-features: %3")
                    .arg(path, parts[k], known.isEmpty() ? QString("(none)") : sortedNames(known).join(", "));
            return FeaturePtr();
        }
        f=j->second;
        path+="."+parts[k];
    }
    return f;
}


H::SymbolTable symbols(const insight::cad::Model& m)
{
    H::SymbolTable t;
    t.ok=true;

    for (const auto& s: m.scalars())
    {
        std::optional<double> v;
        if (s.second && s.second->valid())
            v=tryGet<double>([&]() { return s.second->value(); });
        t.scalars.append({QString::fromStdString(s.first), v});
    }

    auto vecs = [](const insight::cad::Model::VectorTableContents& tab,
                   QList<QPair<QString, std::optional<H::Vec3> > >& out)
    {
        for (const auto& s: tab)
        {
            std::optional<H::Vec3> v;
            if (s.second && s.second->valid())
                v=tryGet<H::Vec3>([&]() { return v3(s.second->value()); });
            out.append({QString::fromStdString(s.first), v});
        }
    };
    vecs(m.points(), t.points);
    vecs(m.directions(), t.directions);

    for (const auto& d: m.datums())
        t.datums<<QString::fromStdString(d.first);
    t.datums=sortedNames(t.datums);

    for (const auto& f: m.modelsteps())
    {
        H::SymbolTable::FeatureInfo fi;
        fi.name=QString::fromStdString(f.first);
        fi.isComponent=m.isComponent(f.first);
        fi.built=f.second && f.second->valid();
        t.features.append(fi);
    }

    return t;
}


H::FeatureProperties featureProperties(const insight::cad::Model& model, const QString& name)
{
    H::FeatureProperties p;

    auto f=builtFeature(model, name, p.error);
    if (!f)
        return p;

    p.ok=true;
    if (!name.contains('.'))
        p.isComponent=model.isComponent(name.toStdString());

    try
    {
        // count each shared entity once
        // (Feature::topologicalProperties counts edges per face)
        auto count = [&f](TopAbs_ShapeEnum t)
        {
            TopTools_IndexedMapOfShape m;
            TopExp::MapShapes(f->shape(), t, m);
            return m.Extent();
        };
        p.nSolids=count(TopAbs_SOLID);
        p.nShells=count(TopAbs_SHELL);
        p.nFaces=count(TopAbs_FACE);
        p.nEdges=count(TopAbs_EDGE);
        p.nVertices=count(TopAbs_VERTEX);
    }
    catch (...) {}

    p.volume=tryGet<double>([&]() { return f->modelVolume(); });
    p.surfaceArea=tryGet<double>([&]() { return f->modelSurfaceArea(); });

    // exact bounding box of the geometry: Feature::modelBndBox uses the tessellation
    // for display, which is too small for round parts (e.g. 49.6 instead of 50)
    try
    {
        Bnd_Box box;
        BRepBndLib::AddOptimal(f->shape(), box, false, false);
        if (!box.IsVoid())
        {
            double x0, y0, z0, x1, y1, z1;
            box.Get(x0, y0, z0, x1, y1, z1);
            p.bbMin=H::Vec3{x0, y0, z0};
            p.bbMax=H::Vec3{x1, y1, z1};
        }
    }
    catch (...) {}
    if (!p.bbMin || !p.bbMax)
    {
        try
        {
            arma::mat bb=f->modelBndBox();
            p.bbMin=v3(bb.col(0));
            p.bbMax=v3(bb.col(1));
        }
        catch (...) {}
    }

    if (p.volume && *p.volume>0)
    {
        p.cog=tryGet<H::Vec3>([&]() { return v3(f->modelCoG()); });
    }
    else
    {
        p.cog=tryGet<H::Vec3>([&]() { return v3(f->surfaceCoG()); });
        p.cogIsSurface=true;
    }

    try
    {
        for (const auto& s: f->providedSubshapes())
            p.subfeatures<<QString::fromStdString(s.first);
        p.subfeatures=sortedNames(p.subfeatures);
        for (const auto& s: f->getDatumScalars())
            p.scalars.append({QString::fromStdString(s.first), s.second});
        for (const auto& s: f->getDatumPoints())
            p.points.append({QString::fromStdString(s.first), v3(s.second)});
        for (const auto& s: f->getDatumVectors())
            p.vectors.append({QString::fromStdString(s.first), v3(s.second)});
        for (const auto& s: f->providedDatums())
            p.datums<<QString::fromStdString(s.first);
        p.datums=sortedNames(p.datums);
    }
    catch (...) {}

    return p;
}


namespace {

H::Vec3 v3(const gp_Pnt& p) { return H::Vec3{p.X(), p.Y(), p.Z()}; }
H::Vec3 v3(const gp_Dir& d) { return H::Vec3{d.X(), d.Y(), d.Z()}; }

void describeEdge(const TopoDS_Edge& e, H::SelectionInfo::Item& it)
{
    GProp_GProps gp;
    BRepGProp::LinearProperties(e, gp);
    it.size=gp.Mass();
    it.cog=v3(gp.CentreOfMass());

    BRepAdaptor_Curve c(e);
    switch (c.GetType())
    {
    case GeomAbs_Line:
        it.type="line";
        it.direction=v3(c.Line().Direction());
        break;
    case GeomAbs_Circle:
        it.type="circle";
        it.direction=v3(c.Circle().Axis().Direction());
        it.radius=c.Circle().Radius();
        break;
    case GeomAbs_Ellipse: it.type="ellipse"; break;
    case GeomAbs_BSplineCurve: it.type="bspline"; break;
    case GeomAbs_BezierCurve: it.type="bezier"; break;
    default: it.type="other";
    }
}

void describeFace(const TopoDS_Face& f, H::SelectionInfo::Item& it)
{
    GProp_GProps gp;
    BRepGProp::SurfaceProperties(f, gp);
    it.size=gp.Mass();
    it.cog=v3(gp.CentreOfMass());

    BRepAdaptor_Surface s(f);
    switch (s.GetType())
    {
    case GeomAbs_Plane:
    {
        it.type="plane";
        gp_Dir n=s.Plane().Axis().Direction();
        if (f.Orientation()==TopAbs_REVERSED) n.Reverse();
        it.direction=v3(n);
        break;
    }
    case GeomAbs_Cylinder:
        it.type="cylinder";
        it.direction=v3(s.Cylinder().Axis().Direction());
        it.radius=s.Cylinder().Radius();
        break;
    case GeomAbs_Cone: it.type="cone"; it.direction=v3(s.Cone().Axis().Direction()); break;
    case GeomAbs_Sphere: it.type="sphere"; it.radius=s.Sphere().Radius(); break;
    case GeomAbs_Torus: it.type="torus"; it.direction=v3(s.Torus().Axis().Direction()); break;
    case GeomAbs_BSplineSurface: it.type="bspline"; break;
    case GeomAbs_SurfaceOfRevolution: it.type="revolution"; break;
    case GeomAbs_SurfaceOfExtrusion: it.type="extrusion"; break;
    default: it.type="other";
    }
}

}


H::SelectionInfo testSelection(
    const insight::cad::Model& model,
    const QString& feature,
    const QString& entity,
    const QString& rule )
{
    H::SelectionInfo r;

    auto f=builtFeature(model, feature, r.error);
    if (!f)
        return r;

    bool edges = entity.startsWith("edge");
    if (!edges && !entity.startsWith("face"))
    {
        r.error=QString("Unknown entity \"%1\": use edges or faces.").arg(entity);
        return r;
    }

    try
    {
        std::string q = rule.trimmed().isEmpty() ? std::string("true") : rule.toStdString();
        insight::cad::FeatureSetData sel;
        if (edges)
        {
            r.total=f->allEdgesSet().size();
            sel = rule.trimmed().isEmpty() ? f->allEdgesSet() : f->query_edges(q);
        }
        else
        {
            r.total=f->allFacesSet().size();
            sel = rule.trimmed().isEmpty() ? f->allFacesSet() : f->query_faces(q);
        }

        for (auto id: sel)
        {
            H::SelectionInfo::Item it;
            it.id=int(id);
            try
            {
                if (edges)
                    describeEdge(f->edge(id), it);
                else
                    describeFace(f->face(id), it);
            }
            catch (...)
            {
                it.type="?";
            }
            r.items.append(it);
        }
        r.ok=true;
    }
    catch (const std::exception& e)
    {
        r.error=QString("The selection rule could not be evaluated: %1").arg(QString::fromStdString(e.what()));
    }
    catch (...)
    {
        r.error="The selection rule could not be evaluated.";
    }
    return r;
}


QList<CommandDoc> commandDocumentation()
{
    QList<CommandDoc> docs;
    if (insight::cad::Feature::ruleDocumentationFunctions_)
    {
        for (const auto& rd: *insight::cad::Feature::ruleDocumentationFunctions_)
        {
            for (const auto& info: rd.second())
            {
                docs.append({
                    QString::fromStdString(info.command_),
                    QString::fromStdString(info.signature_),
                    QString::fromStdString(info.documentation_)
                });
            }
        }
    }
    return docs;
}


QStringList librarySearchPaths()
{
    QStringList paths;
    insight::cad::sharedModelLocations locs;
    for (const auto& p: locs)
    {
        if (p==boost::filesystem::path("."))
            continue;
        paths<<QString::fromStdString(p.string());
    }
    return paths;
}


namespace {

QString readResource(const QString& fn)
{
    QFile f(fn);
    if (f.open(QIODevice::ReadOnly|QIODevice::Text))
        return QString::fromUtf8(f.readAll());
    return QString();
}

const char* languageDoc = ":/iscad_assistant/insightcad.md";
const char* commandDoc = ":/iscad_assistant/iscad-reference.md";

/**
 * sections of the language documentation, which are put in full into the on-demand reference
 */
const QStringList essentialSections = { "Basic Concept", "Scalars", "Vectors", "Features" };

/**
 * commands of the command reference, which are put in full into the on-demand reference
 */
const QStringList frequentCommands = {
    "Box", "Cylinder", "Sphere", "Cone", "Circle", "Quad", "RegPoly",
    "Extrusion", "Revolution", "Fillet", "Chamfer",
    "CircularPattern", "LinearPattern", "Transform", "Rotate" };

}


std::shared_ptr<const insight::assistant::ReferenceIndex> referenceIndex()
{
    static std::shared_ptr<const insight::assistant::ReferenceIndex> index;
    if (!index)
    {
        auto i=std::make_shared<insight::assistant::ReferenceIndex>();
        // the operation of the editor is irrelevant for modeling
        i->addDocument(readResource(languageDoc), {"Graphical Editor ISCAD"});
        i->addDocument(readResource(commandDoc));
        index=i;
    }
    return index;
}


QString languageReference(ReferenceLevel level)
{
    if (level==OnDemandReference)
    {
        auto idx=referenceIndex();
        if (idx->isEmpty())
            return QString();

        QString ref=
            "Only the essentials of the ISCAD language are given here. "
            "Before you use syntax or commands, which are not explained below, read the relevant "
            "section of the documentation with the tool read_reference (argument: a section title "
            "from the table of contents at the end). command_help shows the signature and description "
            "of a single command. Do not change parts of the script, which the request does not "
            "concern, only because their syntax is unfamiliar to you: they build correctly, "
            "look them up instead.\n\n";
        for (const auto& t: essentialSections)
        {
            if (const auto* s=idx->section(t))
                ref+=s->text+"\n\n";
        }
        ref+="## Frequently used commands\n\n";
        for (const auto& t: frequentCommands)
        {
            if (const auto* s=idx->section(t))
                ref+=s->text+"\n\n";
        }
        ref+="## Table of contents of the documentation (for read_reference)\n\n";
        ref+=idx->tableOfContents();
        return ref;
    }

    QStringList files;
    if (level==FullReference || level==BasicReference)
        files<<languageDoc;
    if (level==FullReference)
        files<<commandDoc;

    QString ref;
    for (const auto& fn: files)
    {
        QString t=readResource(fn);
        if (!t.isEmpty())
        {
            if (!ref.isEmpty())
                ref+="\n\n";
            ref+=t;
        }
    }
    return ref;
}


}
