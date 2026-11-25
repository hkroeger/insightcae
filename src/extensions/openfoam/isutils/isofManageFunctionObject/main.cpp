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

/**
 * Evaluates the output of the function objects of an existing OpenFOAM case.
 *
 * All function objects defined in the "functions" subdictionary
 * of system/controlDict are considered. Those, for which InsightCAE
 * provides a wrapper with output evaluation, are evaluated and a
 * report is created.
 */

#include "base/boost_include.h"
#include "base/exception.h"
#include "base/exceptionhandling.h"
#include "base/warningdispatcher.h"
#include "base/resultelements/comment.h"
#include "base/resultelements/resultsection.h"
#include "openfoam/ofes.h"
#include "openfoam/openfoamcase.h"
#include "openfoam/openfoamdict.h"
#include "openfoam/caseelements/analysiscaseelements.h"

#include "insightcaeapplication.h"
#include "iqfunctionobjecteditor.h"
#include "iqfunctionobjectlistmodel.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QVBoxLayout>

#include <boost/algorithm/string.hpp>
#include <boost/program_options/options_description.hpp>
#include <boost/program_options/parsers.hpp>
#include <boost/program_options/variables_map.hpp>

using namespace boost;
using namespace insight;




struct FunctionObjectEntry
{
    std::string name, OFType;
    const OFDictData::dict* dict;
    const functionObject::OutputEvaluatorInfo* evaluator;
};




std::vector<FunctionObjectEntry> functionObjectEntries(const OFDictData::dict& controlDict)
{
    std::vector<FunctionObjectEntry> result;

    auto fi = controlDict.find("functions");
    if (fi == controlDict.end())
        return result;

    auto* functions = boost::get<OFDictData::dict>(&fi->second);
    if (!functions)
        throw insight::Exception(
            "The entry \"functions\" in controlDict is not a dictionary."
            " Other formats are not supported.");

    for (const auto& f: *functions)
    {
        auto* fod = boost::get<OFDictData::dict>(&f.second);
        if (!fod) continue; // not a function object definition

        auto ti = fod->find("type");
        if (ti == fod->end()) continue;
        auto* type = boost::get<std::string>(&ti->second);
        if (!type) continue;

        auto OFType = boost::trim_copy_if(*type, boost::is_any_of("\""));
        result.push_back({
            f.first, OFType, fod,
            functionObject::findOutputEvaluator(OFType) });
    }

    return result;
}




std::string resultElementName(const std::string& foName)
{
    std::string r;
    for (char c: foName)
        r += ( std::isalnum(static_cast<unsigned char>(c)) ? c : '_' );
    return r;
}




/**
 * Show the function object editor for the controlDict of caseDir.
 * @return exit code
 */
int editFunctionObjects(
    int argc, char* argv[],
    const boost::filesystem::path& caseDir,
    const OFDictData::dict& controlDict,
    OpenFOAMCase& cm )
{
    InsightCAEApplication app(argc, argv, "isofManageFunctionObject");

    auto controlDictPath = caseDir/"system"/"controlDict";

    QDialog dlg;
    dlg.setWindowTitle(
        QObject::tr("Function objects in %1")
            .arg(QString::fromStdString(controlDictPath.string())) );
    dlg.resize(1200, 700);

    IQFunctionObjectListModel model(controlDict, cm);
    bool changed=false;
    QObject::connect(&model, &IQFunctionObjectListModel::controlDictChanged,
                     [&changed]() { changed=true; });

    auto *layout = new QVBoxLayout(&dlg);
    auto *editor = new IQFunctionObjectEditor(&model);
    layout->addWidget(editor);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    layout->addWidget(bb);

    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg,
        [&]()
        {
            // pending text edits count as changes (commit only to detect them)
            bool unparsedText = !editor->commitCurrentEditor();
            if ( (changed || unparsedText || model.hasPendingGenerators())
                 && QMessageBox::question(
                     &dlg, QObject::tr("Discard changes"),
                     QObject::tr("Discard all changes?") ) != QMessageBox::Yes )
                return;
            dlg.reject();
        });

    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg,
        [&]()
        {
            if (!editor->commitCurrentEditor())
            {
                QMessageBox::critical(
                    &dlg, QObject::tr("Not saved"),
                    QObject::tr("The text of the current function object could not be parsed.\n"
                                "Correct it or switch to another function object and discard the changes.") );
                return;
            }

            if (model.hasPendingGenerators())
            {
                auto a = QMessageBox::question(
                    &dlg, QObject::tr("Pending function objects"),
                    QObject::tr("Some new function objects have not been generated yet.\n"
                                "Generate them now? (No: discard them)"),
                    QMessageBox::Yes|QMessageBox::No|QMessageBox::Cancel );
                if (a==QMessageBox::Cancel) return;
                if (a==QMessageBox::Yes)
                {
                    try
                    {
                        model.generateAll();
                    }
                    catch (const std::exception& e)
                    {
                        QMessageBox::critical(
                            &dlg, QObject::tr("Generation failed"),
                            QObject::tr("Not saved, a function object could not be generated:\n%1")
                                .arg(e.what()) );
                        return;
                    }
                }
            }

            try
            {
                auto backup = controlDictPath;
                backup += ".bak";
                boost::filesystem::copy_file(
                    controlDictPath, backup,
                    boost::filesystem::copy_options::overwrite_existing );

                OFDictData::dictFile df;
                static_cast<OFDictData::dict&>(df) = model.controlDict();
                writeOpenFOAMDict(controlDictPath, df);

                std::cout << "Written " << controlDictPath.string()
                          << " (previous version saved in " << backup.string() << ")"
                          << std::endl;
            }
            catch (const std::exception& e)
            {
                QMessageBox::critical(
                    &dlg, QObject::tr("Saving failed"),
                    QObject::tr("The controlDict could not be written:\n%1").arg(e.what()) );
                return;
            }
            dlg.accept();
        });

    return dlg.exec()==QDialog::Accepted ? 0 : 1;
}




int main(int argc, char*argv[])
{
  try
  {
    insight::UnhandledExceptionHandling ueh;
    insight::GSLExceptionHandling gsl_errtreatment;

    namespace po = boost::program_options;

    typedef std::vector<std::string> StringList;

    po::options_description desc ( "Allowed options" );
    desc.add_options()
    ( "help,h", "produce help message" )
    ( "case-dir,c", po::value<std::string>()->default_value("."), "OpenFOAM case directory" )
    ( "edit,E", "open a GUI for editing the function objects in system/controlDict"
                " and for creating new ones from InsightCAE templates."
                " Note: controlDict is rewritten (comments are lost, a backup is saved as controlDict.bak)." )
    ( "list,l", "list the function objects in system/controlDict and whether they can be evaluated, then exit" )
    ( "function,f", po::value<StringList>(), "evaluate only the function object with this name (can be given multiple times)" )
    ( "output,o", po::value<std::string>(), "output file name stem for the report (default: <case-dir>/functionObjectEvaluation)" )
    ( "skiplatex,x", "do not create a PDF report, write the LaTeX source only" )
    ( "ofe", po::value<std::string>(), "OpenFOAM environment, which was used to run the case (default: current or preferred)" )
    ;

    po::positional_options_description p;
    p.add ( "case-dir", 1 );

    auto displayHelp = [&]{
      std::ostream &os = std::cout;

      os << "Evaluates the output of all function objects in system/controlDict," << std::endl
         << "for which InsightCAE provides an evaluation," << std::endl
         << "or edits the function objects (option --edit)." << std::endl << std::endl;
      os << "Usage:" << std::endl;
      os << "  " << boost::filesystem::path(argv[0]).filename().string() << " [options] [" << p.name_for_position(0) << "]" << std::endl;
      os << std::endl;
      os << desc << std::endl;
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
      std::cerr << std::endl << "Could not parse command line: " << e.what() << std::endl<<std::endl;
      displayHelp();
      return -1;
    }

    if ( vm.count ( "help" ) )
    {
        displayHelp();
        return 0;
    }

    auto caseDir = boost::filesystem::absolute(
        vm["case-dir"].as<std::string>() );

    OFDictData::dict controlDict;
    readOpenFOAMDict(caseDir/"system"/"controlDict", controlDict);

    auto fos = functionObjectEntries(controlDict);

    if ( vm.count("list") )
    {
        for (const auto& fo: fos)
        {
            std::cout
                << fo.name << " (" << fo.OFType << "): "
                << ( fo.evaluator ?
                        "evaluation by wrapper "+fo.evaluator->wrapperTypeName
                      : std::string("no evaluation available") )
                << std::endl;
        }
        return 0;
    }

    std::set<std::string> selected;
    if ( vm.count("function") )
    {
        auto sl = vm["function"].as<StringList>();
        selected.insert(sl.begin(), sl.end());
        for (const auto& s: selected)
        {
            if (std::find_if(fos.begin(), fos.end(),
                             [&](const FunctionObjectEntry& e) { return e.name==s; })
                == fos.end())
            {
                insight::Warning("Function object %s is not defined in controlDict.", s.c_str());
            }
        }
    }

    std::unique_ptr<OpenFOAMCase> cm;
    if ( vm.count("ofe") )
        cm = std::make_unique<OpenFOAMCase>( vm["ofe"].as<std::string>() );
    else
        cm = std::make_unique<OpenFOAMCase>();

    if ( vm.count("edit") )
    {
        return editFunctionObjects(argc, argv, caseDir, controlDict, *cm);
    }

    auto results = std::make_unique<ResultSet>(
        nullptr,
        "Evaluation of function objects",
        "Case "+caseDir.string() );

    hierarchicalData::Ordering o;
    int nEvaluated=0;
    for (const auto& fo: fos)
    {
        if (!selected.empty() && !selected.count(fo.name))
            continue;

        if (!fo.evaluator)
        {
            std::cout << "Skipping function object " << fo.name
                      << " (type " << fo.OFType << "): no evaluation available." << std::endl;
            continue;
        }

        std::cout << "Evaluating function object " << fo.name
                  << " (type " << fo.OFType << ")" << std::endl;

        auto sec = std::make_unique<ResultSection>(
            "Function object "+fo.name,
            "Function object of type "+fo.OFType
                +", evaluated as InsightCAE case element "+fo.evaluator->wrapperTypeName+"." );

        try
        {
            functionObject::evaluateOutput(
                *cm, caseDir, *sec,
                fo.name, *fo.dict,
                fo.name );
        }
        catch (const std::exception& e)
        {
            insight::Warning(
                "Evaluation of function object %s failed: %s",
                fo.name.c_str(), e.what() );
            sec->insert<Comment>(
                "error",
                std::string("Evaluation failed: ")+e.what(),
                fo.name );
        }

        results->insert(resultElementName(fo.name), std::move(sec))
            .setOrder(o.next());
        ++nEvaluated;
    }

    if (nEvaluated==0)
    {
        std::cerr << "No function object was evaluated." << std::endl;
        return 1;
    }

    boost::filesystem::path outStem =
        vm.count("output") ?
            boost::filesystem::absolute(vm["output"].as<std::string>())
          : caseDir/"functionObjectEvaluation";

    auto isrFile = outStem; isrFile += ".isr";
    results->saveToFile( isrFile );
    std::cout << "Results written to " << isrFile.string() << std::endl;

    if ( vm.count("skiplatex") )
    {
        auto texFile = outStem; texFile += ".tex";
        results->writeLatexFile( texFile );
        std::cout << "LaTeX report written to " << texFile.string() << std::endl;
    }
    else
    {
        auto pdfFile = outStem; pdfFile += ".pdf";
        results->generatePDF( pdfFile );
        std::cout << "PDF report written to " << pdfFile.string() << std::endl;
    }
  }
  catch (...)
  {
    insight::printCurrentException();
    return -1;
  }

  return 0;
}
