#include "occguitools.h"

#include "Prs3d_Text.hxx"
#include "StdPrs_Point.hxx"
#if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<6))
#include "Graphic2d_Text.hxx"
#endif
#include "Select3D_SensitivePoint.hxx"
#include "Font_NameOfFont.hxx"
#include "Graphic3d_AspectText3d.hxx"
#include "Font_FontAspect.hxx"
#if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<=6))
#include "Prs3d_TextAspect.hxx"
#include "Prs3d_PointAspect.hxx"
#include "SelectMgr_Selection.hxx"
#include "SelectMgr_EntityOwner.hxx"
#endif
#if OCC_VERSION_MAJOR<7
#include "AIS_ListOfInteractive.hxx"
#include "AIS_ListOfInteractive.hxx"
#endif

namespace insight {
namespace cad {


Handle(AIS_MultipleConnectedInteractive)
buildMultipleConnectedInteractive
(
    AIS_InteractiveContext &context,
    std::vector<Handle(AIS_InteractiveObject)> objs
)
{
  Handle(AIS_MultipleConnectedInteractive) ais ( new AIS_MultipleConnectedInteractive() );

#if (OCC_VERSION_HEX < 0x070400)
  context.Load(ais);
#endif

  for (auto o: objs)
  {
#if (OCC_VERSION_HEX < 0x070400)
    context.Load(o);
#endif
    ais->Connect(o);
  }

  return ais;
}


Handle(AIS_InteractiveObject) createArrow(const TopoDS_Shape& shape, const std::string& text)
{
  Handle(PrsDim_RadiusDimension) dim=new PrsDim_RadiusDimension
  (
   shape
#if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<=6))
   , 1e-6, text.c_str()
  );
#else
  );
  dim->SetModelUnits(text.c_str());
#endif
//   Handle(Prs3d_TextAspect) ta=dim->Attributes()->TextAspect();
//   ta->SetHeight(100.0);
//   dim->Attributes()->SetTextAspect(ta);
  return dim;
}

Handle(AIS_InteractiveObject) createLengthDimension
(
  const TopoDS_Vertex& from,
  const TopoDS_Vertex& to,
  const Handle(Geom_Plane)& pln,
  double L,
  const std::string& text
)
{
  Handle(PrsDim_LengthDimension) dim(new PrsDim_LengthDimension(
    from,
    to,
#if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<=6))
    pln,
    L,
    text.c_str()
  ));
#else
    pln->Pln()
  ));
  if (text!="") dim->SetDisplayUnits(text.c_str());
#endif
  return dim;
}



IMPLEMENT_STANDARD_HANDLE (InteractiveText, AIS_InteractiveObject)
// IMPLEMENT_STANDARD_RTTI (InteractiveText, AIS_InteractiveObject)
#if (OCC_VERSION_MAJOR>=7)
IMPLEMENT_STANDARD_RTTIEXT (InteractiveText,AIS_InteractiveObject)
#else
IMPLEMENT_STANDARD_RTTI (InteractiveText)
#endif
//
// Foreach ancestors, we add a IMPLEMENT_STANDARD_SUPERTYPE and
// a IMPLEMENT_STANDARD_SUPERTYPE_ARRAY_ENTRY macro.
// We must respect the order: from the direct ancestor class
// to the base class.
//
IMPLEMENT_STANDARD_TYPE (InteractiveText)
IMPLEMENT_STANDARD_SUPERTYPE (AIS_InteractiveObject)
IMPLEMENT_STANDARD_SUPERTYPE (SelectMgr_SelectableObject)
IMPLEMENT_STANDARD_SUPERTYPE (PrsMgr_PresentableObject)
IMPLEMENT_STANDARD_SUPERTYPE (MMgt_TShared)
IMPLEMENT_STANDARD_SUPERTYPE (Standard_Transient)
IMPLEMENT_STANDARD_SUPERTYPE_ARRAY ()
// IMPLEMENT_STANDARD_SUPERTYPE_ARRAY_ENTRY (AIS_InteractiveObject)
// IMPLEMENT_STANDARD_SUPERTYPE_ARRAY_ENTRY (SelectMgr_SelectableObject)
// IMPLEMENT_STANDARD_SUPERTYPE_ARRAY_ENTRY (PrsMgr_PresentableObject)
// IMPLEMENT_STANDARD_SUPERTYPE_ARRAY_ENTRY (MMgt_TShared)
// IMPLEMENT_STANDARD_SUPERTYPE_ARRAY_ENTRY (Standard_Transient)
IMPLEMENT_STANDARD_SUPERTYPE_ARRAY_END ()
IMPLEMENT_STANDARD_TYPE_END (InteractiveText)



// ------------------- Initialization and Deletion ---------------------
InteractiveText::InteractiveText () :
    AIS_InteractiveObject (),
    text_("?"),
    width_ (0),
    height_ (0)
{
}

InteractiveText::InteractiveText
(
  const std::string& text, const arma::mat& pos,
  double angle, double slant,
  int color_id, int font_id,
  double scale
)
: AIS_InteractiveObject (),
  text_ (text),
  position_ (pos),
  angle_ (angle),
  slant_ (slant),
  color_id_ (color_id),
  font_id_ (font_id),
  scale_ (scale),
  width_ (0),
  height_ (0)
{
//   Handle(Prs3d_TextAspect) aTextAspect( new Prs3d_TextAspect());
//   aTextAspect->SetFont(Font_NOF_ASCII_MONO);
//   aTextAspect->SetHeight(12);
//   aTextAspect->SetColor(Quantity_NOC_BLUE1);
//   aTextAspect->SetSpace(200);
//   myDrawer->SetTextAspect (aTextAspect);



 SetDisplayMode (0);
}

InteractiveText::~InteractiveText ()
{
}

// -------------------------- Element change ---------------------------

void InteractiveText::set_text (const std::string& v)
{
    text_ = v;
}

void InteractiveText::set_position (const arma::mat& pos)
{
    position_ = pos;
}

// -------------------------- Implementation ---------------------------

void InteractiveText::Compute (const Handle(PrsMgr_PresentationManager)& /*pm*/,
                               const Handle(Prs3d_Presentation)& pres,
                               const Standard_Integer mode)
{
  Handle(Prs3d_TextAspect) at=new Prs3d_TextAspect();
  at->SetColor(Quantity_NOC_BLACK);
  myDrawer->SetTextAspect (at);

  TCollection_ExtendedString aTCoText(text_.c_str());
  gp_Pnt location(position_(0), position_(1), position_(2));

  Prs3d_Text::Draw
  (
      pres->CurrentGroup(),
      myDrawer->TextAspect(),
      aTCoText,
      location
  );

  myDrawer->PointAspect()->SetColor(Quantity_NOC_BLACK);
  Handle(Geom_Point) p(new Geom_CartesianPoint(location));
  StdPrs_Point::Add(pres,p,myDrawer);

}

// void InteractiveText::Compute (const Handle(Prs3d_Projector)& proj,
//                                const Handle(Prs3d_Presentation)& pres)
// {
//
// }

#if ((OCC_VERSION_MAJOR<7)&&(OCC_VERSION_MINOR<6))
void InteractiveText::Compute (const Handle(PrsMgr_PresentationManager2d)& pres,
                               const Handle(Graphic2d_GraphicObject)& gr_obj,
                               const Standard_Integer mode)
{
    Handle(Graphic2d_Text) text =
        new Graphic2d_Text (gr_obj, (Standard_CString) text_.c_str(),
                            position_(0), position_(1),
                            angle_, Aspect_TOT_SOLID, scale_);
    text->SetFontIndex (font_id_);
    text->SetColorIndex (color_id_);

    text->SetSlant (slant_);
    text->SetUnderline (false);
    text->SetZoomable (true);
    gr_obj->Display ();
    double x_offset;
    double y_offset;
    text->TextSize (width_, height_, x_offset, y_offset);
}
#endif

void InteractiveText::ComputeSelection (const Handle(SelectMgr_Selection)& sel,
                                        const Standard_Integer mode)
{
  Handle(SelectMgr_EntityOwner)   anEntityOwner   = new SelectMgr_EntityOwner (this, 10);
      Handle(Select3D_SensitivePoint) aSensitivePoint = new Select3D_SensitivePoint (anEntityOwner, gp_Pnt (position_(0),
                              position_(1),
                              position_(2)));
      sel->Add (aSensitivePoint);
}

void ActivateAll(Handle(AIS_InteractiveContext) context, TopAbs_ShapeEnum mode)
{
#if OCC_VERSION_MAJOR>=7
  context->Activate( AIS_Shape::SelectionMode(mode) );
#else
  AIS_ListOfInteractive loi;
  context->DisplayedObjects(loi);
  for (AIS_ListIteratorOfListOfInteractive i(loi); i.More(); i.Next())
  {
    context->Activate( i.Value(), AIS_Shape::SelectionMode(mode) );
  }
#endif
}


void DeactivateAll(Handle(AIS_InteractiveContext) context, TopAbs_ShapeEnum mode)
{
#if OCC_VERSION_MAJOR>=7
  context->Deactivate( AIS_Shape::SelectionMode(mode) );
#else
  AIS_ListOfInteractive loi;
  context->DisplayedObjects(loi);
  for (AIS_ListIteratorOfListOfInteractive i(loi); i.More(); i.Next())
  {
    context->Deactivate( i.Value(), AIS_Shape::SelectionMode(mode) );
  }
#endif
}

}
}
