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

#include <QMainWindow>
#include <QSplashScreen>
#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/erase.hpp>
#include <boost/algorithm/string/split.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/algorithm/string/classification.hpp>

#include "base/boost_include.h"
#include "base/exception.h"
#include "base/exceptionhandling.h"
#include "base/toolkitversion.h"
#include "base/translations.h"
#include "insightcaeapplication.h"
#include "iqiscadmainwindow.h"
#include "qinsighterror.h"

#ifndef Q_MOC_RUN
#include <boost/program_options/options_description.hpp>
#include <boost/program_options/parsers.hpp>
#include <boost/program_options/variables_map.hpp>
#endif

#include "cadfeatures.h"
#include "batchscreenshot.h"
#include "parser.h"

#include <locale>
#include <tuple>
#include <QLocale>

#include <qthread.h>

using namespace std;

int main ( int argc, char** argv )
{
  GettextInit iscad_gettextInit(GETTEXT_DOMAIN, GETTEXT_OUTPUT_DIR, GettextInit::Application);

  namespace po = boost::program_options;

  // Declare the supported options.
  po::options_description desc ( _("Allowed options") );
  desc.add_options()
      ( "help,h", _("produce help message") )
      ( "version,r", _("print version and exit") )
      ( "batch,b", _("evaluate model from specified input file without starting GUI") )
      ( "nolog,l", _("put debug output to console instead of log window") )
      ( "nobgparse,g", _("deactivate background parsing") )
      ( "input-file,f", po::value< std::vector<std::string> >(), _("Specify input file.") )
      ( "screenshot,s", po::value< std::vector<std::string> >()->composing(),
        _("batch mode only: after building the model, render an image into a bitmap file."
          " Specification: FILE[,view=NAME][,dir=X:Y:Z][,up=X:Y:Z][,focus=X:Y:Z][,scale=S]."
          " The format follows from the file extension (png, jpg, bmp, tif, pnm)."
          " Views: iso (default), front, back, top, bottom, left, right."
          " dir is the viewing direction, up the upward screen direction, focus the image centre point"
          " and scale half of the image height in model units (fitted to the model if omitted)."
          " Can be given multiple times.") )
      ( "screenshot-size", po::value<std::string>()->default_value("1920x1440"),
        _("pixel size WIDTHxHEIGHT of the screenshots") )
      ( "screenshot-features", po::value< std::vector<std::string> >()->composing(),
        _("comma separated list of features to show in the screenshots"
          " (default: the model components or, if there are none, all features)") )
  ;

  po::positional_options_description p;
  p.add ( "input-file", -1 );

  auto displayHelp = [&]{
    std::ostream &os = std::cout;

      os << _("Usage:") << std::endl;
    os << "  " << boost::filesystem::path(argv[0]).filename().string() << " ["<<_("options")<<"] " << p.name_for_position(0) << std::endl;
    os << std::endl;
    os << desc << endl;
  };

  po::variables_map vm;
  try
  {
    po::store
    (
      po::command_line_parser ( argc, argv ).options ( desc ).positional ( p ).run(),
      vm
    );
    po::notify ( vm );
  }
  catch (const po::error& e)
  {
    std::cerr << std::endl << _("Could not parse command line")<<": " << e.what() << std::endl<<std::endl;
    displayHelp();
    exit(-1);
  }

  if ( vm.count ( "help" ) )
    {
      displayHelp();
      exit ( 0 );
    }

  if ( vm.count ( "version" ) )
    {
      cout << std::string(insight::ToolkitVersion::current()) << endl;
      exit ( 0 );
    }

  bool batch = vm.count("batch");

  if ( vm.count("screenshot") && !batch )
  {
    std::cerr << _("Warning: screenshots are only created in batch mode (option --batch). Ignored.") << std::endl;
  }

  if ( vm.count ( "input-file" ) && batch )
  {
    try
    {
      const auto& inputFiles = vm["input-file"].as<std::vector<std::string> >();
      if (inputFiles.size()>1)
      {
        std::cerr << _("Warning: only one input file is evaluated in batch mode. Ignoring all but the first.") << std::endl;
      }
      boost::filesystem::path filename( inputFiles.front() );

      // parse the screenshot options before the (possibly lengthy) model build
      std::vector<insight::cad::ScreenshotRequest> screenshots;
      int screenshotWidth=0, screenshotHeight=0;
      std::vector<std::string> screenshotFeatures;
      if (vm.count("screenshot"))
      {
        for (const auto& spec: vm["screenshot"].as<std::vector<std::string> >())
        {
          screenshots.push_back(insight::cad::parseScreenshotSpec(spec));
        }
        std::tie(screenshotWidth, screenshotHeight) =
            insight::cad::parseImageSize(vm["screenshot-size"].as<std::string>());
        if (vm.count("screenshot-features"))
        {
          for (const auto& fl: vm["screenshot-features"].as<std::vector<std::string> >())
          {
            std::vector<std::string> fns;
            boost::split(fns, fl, boost::is_any_of(","));
            for (auto& fn: fns)
            {
              boost::trim(fn);
              if (!fn.empty()) screenshotFeatures.push_back(fn);
            }
          }
        }
      }

      insight::cad::ModelPtr model ( new insight::cad::Model );
      bool success;
      if (filename=="-")
      {
        success=insight::cad::parseISCADModelStream ( std::cin, model.get() );
      }
      else if ( boost::filesystem::path(filename).extension().string() == ".iscad" )
      {
        success=insight::cad::parseISCADModelFile ( filename, model.get() );
      }
      else
      {
        std::string script = "model: import(\""+filename.string()+"\");\n";
        std::istringstream ms(script);
        success=insight::cad::parseISCADModelStream ( ms, model.get() );
      }
      
      if ( success )
      {
        auto postprocActions=model->postprocActions();
        for ( decltype ( postprocActions ) ::value_type const& v: postprocActions )
        {
          cout << _("Executing")<<" " << v.first << endl;
          v.second->execute(std::cout);
        }

        if (!screenshots.empty())
        {
          insight::cad::renderModelScreenshots(
              *model, screenshots,
              screenshotWidth, screenshotHeight,
              screenshotFeatures, &std::cout );
        }

        return 0;
      }
      else
      {
        std::cerr<<_("Failed to parse ISCAD script!")<<std::endl;
        return -1;
      }
    }
    catch (...)
    {
      insight::printCurrentException();
      return -1;
    }
  }
  else
  {
    InsightCAEApplication app ( argc, argv, "isCAD" );

    try
    {
      QPixmap pixmap ( ":/resources/insight_cad_splash.png" );
      QSplashScreen splash ( pixmap, Qt::WindowStaysOnTopHint|Qt::SplashScreen );
      splash.show();
      app.setSplashScreen(&splash);
      splash.showMessage ( QString(_("Please wait"))+"..." );

      IQISCADMainWindow window ( nullptr, vm.count ( "nolog" ) );
      
      bool dobgparsing = (vm.count ( "nobgparse" ) == 0);
      
      if ( vm.count ( "input-file" ) )
      {
        std::string loadScript;
        for (auto& ip: vm["input-file"].as<std::vector<std::string> >())
        {
            boost::filesystem::path filename ( ip );
            if ( boost::filesystem::path(filename).extension().string() == ".iscad" )
            {
              window.insertModel ( filename, dobgparsing );
            }
            else
            {
                auto ext=boost::to_lower_copy(filename.extension().string());
                boost::algorithm::erase_head(ext,1);
                std::string loadfunc="import";
                if ((ext=="stl")||(ext=="stlb"))
                    loadfunc="STL";
                loadScript+=filename.filename().stem().string()+"_"+ext+": "+loadfunc+"(\""+filename.string()+"\");\n";
            }
        }
        if (!loadScript.empty())
            window.insertModelScript ( loadScript, dobgparsing );
      }
      else
      {
        window.insertEmptyModel( dobgparsing );
      }

      window.show();

      window.raise();

      return app.exec();
    }
    catch (...)
    {
        displayCurrentException();
        return -1;
    }
  }
}
