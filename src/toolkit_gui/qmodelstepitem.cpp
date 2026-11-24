/*
 *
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
 */

#include <QFileDialog>
#include <QMenu>
#include <QAction>

#include "base/exception.h"
#include "base/qt5_helper.h"
#include "qtextensions.h"

#ifndef Q_MOC_RUN
#include "qmodelstepitem.h"
#include "pointertransient.h"
#include "cadpostprocactions.h"

#include "AIS_Point.hxx"
#endif



Handle(AIS_InteractiveObject) QFeatureItem::createAIS(AIS_InteractiveContext&)
{
  insight::CurrentExceptionContext ec("creating AIS representation of CAD feature");

  Handle(AIS_InteractiveObject) ais( new AIS_Shape(smp_->shape()) );

  Handle(Standard_Transient) owner_container(new PointerTransient(this));
  ais->SetOwner(owner_container);

  return ais;
}



QFeatureItem::QFeatureItem
(
  const QString& name,
  insight::cad::FeaturePtr smp, 
  bool visible,
  QTreeWidgetItem* parent,
  bool is_component
)
: QDisplayableModelTreeItem(name, visible, is_component ? AIS_Shaded : AIS_WireFrame, parent),
  smp_(smp),
  is_component_(is_component)
{}


void QFeatureItem::exportShape()
{
  if (auto fn = getFileName (
    treeWidget(), "Export file name",
    GetFileMode::Save,
    {
        {"brep", "BREP file"},
        {"stl", "ASCII STL file"},
        {"stlb", "Binary STL file"},
        {"igs iges", "IGES file"},
        {"stp step", "STEP file", true},
        {"dot", "depdency graph"}
    }
  ))
  {
        smp_->saveAs(fn);
  }
}



void QFeatureItem::showProperties()
{
  emit addEvaluation
  (
    "SolidProperties_"+name_,
    insight::cad::PostprocActionPtr(new insight::cad::SolidProperties(smp_)),
    true
  );
}


void QFeatureItem::addSymbolsToSubmenu(const QString& name, QMenu *menu, insight::cad::FeaturePtr feat, bool *someSubMenu, bool *someHoverDisplay)
{
  if (feat->getDatumScalars().size()>0)
  {
    if (someSubMenu) *someSubMenu=true;
    QMenu *sm = menu->addMenu("Scalar Symbols");
    for (auto i: feat->getDatumScalars())
    {
      QAction *a = new QAction( QString::fromStdString(
                                  boost::str(boost::format("%s to Notepad (= %g)") % i.first % i.second)
                                  ), menu );
      sm->addAction(a);
      connect(a, &QAction::triggered, [=]() {
          insertIntoNotebook( name+"$"+QString::fromStdString(i.first) );
        });
    }
  }
  if (feat->getDatumPoints().size()>0)
  {
    if (someSubMenu) *someSubMenu=true;
    QMenu *sm = menu->addMenu("Point Symbols");
    for (auto i: feat->getDatumPoints())
    {
      QAction *a = new QAction( QString::fromStdString(
                                  boost::str(boost::format("%s to Notepad (= [%g %g %g])") % i.first % i.second(0) % i.second(1) % i.second(2))
                                  ), menu );
      sm->addAction(a);
      connect(a, &QAction::triggered, [=]() {
          insertIntoNotebook( name+"@"+QString::fromStdString(i.first) );
        });
      connect(a, &QAction::hovered,
              [=]() {
        gp_Pnt p=insight::cad::to_Pnt(i.second);
        Handle(AIS_Point) ip(new AIS_Point(
           Handle(Geom_Point)(new Geom_CartesianPoint(p) )
                                             ));
        ip->SetMarker(Aspect_TOM_O_PLUS);
        ip->SetWidth(5);
        focus(ip);
      });
      if (someHoverDisplay) *someHoverDisplay=true;
    }
  }
  if (feat->getDatumVectors().size()>0)
  {
    if (someSubMenu) *someSubMenu=true;
    QMenu *sm = menu->addMenu("Vector Symbols");
    for (auto i: feat->getDatumVectors())
    {
      QAction *a = new QAction( QString::fromStdString(
                                  boost::str(boost::format("%s to Notepad (= [%g %g %g])") % i.first % i.second(0) % i.second(1) % i.second(2))
                                  ), menu );
      sm->addAction(a);
      connect(a, &QAction::triggered, [=]() {
          insertIntoNotebook( name+"^"+QString::fromStdString(i.first) );
        });
    }
  }
  if (feat->providedSubshapes().size()>0)
  {
    if (someSubMenu) *someSubMenu=true;
    QMenu *sm = menu->addMenu("Subshapes");
    for (auto i: feat->providedSubshapes())
    {
      QString subname=QString::fromStdString(i.first);

      QAction *a = new QAction(
            subname + " to Notepad",
            menu );
      sm->addAction(a);
      connect(a, &QAction::triggered, [=]() {
          insertIntoNotebook( name+"."+QString::fromStdString(i.first) );
        });
      connect(a, &QAction::hovered,
              [=]() {
        focus(Handle(AIS_Shape)(new AIS_Shape(i.second->shape())));
//          contextMenu->setStyleSheet( "QMenu { background-color: rgba(0,0,0,0%); }" );
      });

      // collect the symbols of the subshape only when its submenu is opened
      QMenu* submenu=sm->addMenu(subname);
      connect(submenu, &QMenu::aboutToShow, submenu,
              [this,submenu,subpath=name+"."+subname,subfeat=i.second]() {
        if (submenu->isEmpty())
        {
          addSymbolsToSubmenu(subpath, submenu, subfeat);
          if (submenu->isEmpty())
          {
            submenu->addAction("(no symbols)")->setEnabled(false);
          }
        }
      });

      if (someHoverDisplay) *someHoverDisplay=true;
    }
  }
}


void QFeatureItem::showContextMenu(const QPoint& gpos) // this is a slot
{
    std::shared_ptr<QMenu> contextMenu(new QMenu);
    QMenu& myMenu = *contextMenu;
//    myMenu.setStyleSheet("background:transparent;");
//    myMenu.setWindowOpacity(0.5);
//    myMenu.setAttribute(Qt::WA_TranslucentBackground);
//    myMenu.setWindowFlags( myMenu.windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint );
    QAction *a;
    
    a=new QAction(name_+": Jump to Def.", &myMenu);
    connect(a, &QAction::triggered, this, &QFeatureItem::jumpToName);
    myMenu.addAction(a);

    a=new QAction("Insert name", &myMenu);
    connect(a, &QAction::triggered, this, &QFeatureItem::insertName);
    myMenu.addAction(a);

    myMenu.addSeparator();

    bool someSubMenu=false, someHoverDisplay=false;
    addSymbolsToSubmenu(name_, &myMenu, smp_, &someSubMenu, &someHoverDisplay);

    if (someHoverDisplay)
    {
      connect(&myMenu, &QMenu::aboutToHide,
            this, &QFeatureItem::unfocus);
    }

    if (someSubMenu) myMenu.addSeparator();
    
    a=new QAction("Show", &myMenu);
    connect(a, &QAction::triggered, this, QOverload<>::of(&QFeatureItem::show));
    myMenu.addAction(a);

    a=new QAction("Hide", &myMenu);
    connect(a, &QAction::triggered, this, QOverload<>::of(&QFeatureItem::hide));
    myMenu.addAction(a);
    
    a=new QAction("Shaded", &myMenu);
    connect(a, &QAction::triggered, this, &QFeatureItem::shaded);
    myMenu.addAction(a);
    
    a=new QAction("Only this shaded", &myMenu);
    connect(a, &QAction::triggered, this, &QFeatureItem::onlyThisShaded);
    myMenu.addAction(a);
    
    a=new QAction("Wireframe", &myMenu);
    connect(a, &QAction::triggered, this, &QFeatureItem::wireframe);
    myMenu.addAction(a);
    
    a=new QAction("Randomize color", &myMenu);
    connect(a, &QAction::triggered, this, &QFeatureItem::randomizeColor);
    myMenu.addAction(a);

    a=new QAction("Choose color...", &myMenu);
    connect(a, &QAction::triggered, this, &QFeatureItem::chooseColor);
    myMenu.addAction(a);

    myMenu.addSeparator();

    a=new QAction("Show Properties", &myMenu);
    connect(a, &QAction::triggered, this, &QFeatureItem::showProperties);
    myMenu.addAction(a);
    
    a=new QAction("Set Resolution...", &myMenu);
    connect(a, &QAction::triggered, this, QOverload<>::of(&QFeatureItem::setResolution));
    myMenu.addAction(a);
    
    a=new QAction("Export...", &myMenu);
    connect(a, &QAction::triggered, this, &QFeatureItem::exportShape);
    myMenu.addAction(a);

    myMenu.exec(gpos);
}
