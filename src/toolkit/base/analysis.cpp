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


#include "analysis.h"
#include "boost/filesystem/operations.hpp"
#include "exception.h"
#include "tools.h"

#include <fstream>
#include <cstdlib>
#include <functional>
#include <memory>

#include <boost/filesystem.hpp>
#include "boost/function.hpp"
#include "boost/thread.hpp"
#include "boost/process/v1.hpp"



using namespace std;
using namespace boost;
using namespace boost::filesystem;


namespace insight
{




defineType ( Analysis );
addToAnalysisTypeHierarchy(Analysis, Analysis::typeName_());

defineFactoryTable2(
    Analysis, AnalysisFactories, analyses );

defineStaticFunctionTable2(
    "supplemented input data generators",
    Analysis, SupplementedInputDataFactories, supplementedInputDatas );

defineStaticFunctionTable2(
    "default parameters",
    Analysis, DefaultParameterFactories, defaultParameters );

defineStaticFunctionTable2(
    "categories",
    Analysis, CategoryFunctions, categories );

defineStaticFunctionTable2(
    "gallery orders",
    Analysis, GalleryOrderFunctions, galleryOrders );

defineStaticFunctionTable2(
    "supported operating systems",
    Analysis, CompatibleOperatingSystemFunctions, compatibleOperatingSystemFunctions );

defineStaticFunctionTable2(
    "parameter set validators",
    Analysis, ValidatorFunctions, validators );

defineStaticFunctionTable2(
    "parameter proposition generators",
    Analysis, PropositionsForParameterFunctions, propositionsForParameter );

defineStaticFunctionTable2(
    "analysis descriptions",
    Analysis, DescriptionFunctions, descriptions );


std::map<std::string, boost::filesystem::path>& Analysis::definingLibraries()
{
    // function-local: may be used during static initialization of module libraries
    static std::map<std::string, boost::filesystem::path> libs;
    return libs;
}



void Analysis::checkInputData(supplementedInputDataBase& sid)
{
    // the constraints first: their violations explain errors of dependent quantities
    if (!inputValidationBypassed())
        sid.throwIfConstraintsViolated();
    sid.throwIfIncomplete();
}



void Analysis::resetParameters(
    std::shared_ptr<supplementedInputDataBase> sid )
{
    if (sid)
        checkInputData(*sid);
    sp_ = sid;
}


std::string Analysis::category()
{
    return "Uncategorized";
}




int Analysis::galleryOrder()
{
    return defaultGalleryOrder;
}




OperatingSystemSet
Analysis::compatibleOperatingSystems()
{
    return { WindowsOS, LinuxOS };
}




ParameterSet_ValidatorPtr Analysis::validator()
{
    return ParameterSet_ValidatorPtr();
}





std::unique_ptr<ParameterSet> Analysis::getPropositionsForParameter(
    const std::string &parameterPath,
    const ParameterSet &currentParameterValues )
{
    return nullptr;
}




Analysis::Analysis(
    const std::shared_ptr<supplementedInputDataBase> &sp )
    : sp_(sp)
{
    // never run on incomplete input data:
    // compute all deferred quantities (in parallel) and report all errors at once
    if (sp_)
        checkInputData(*sp_);
}


Analysis::~Analysis()
{}



path Analysis::executionPath() const
{
    return spBase().executionPath();
}




ResultSetPtr Analysis::createResultSet() const
{
    auto desc=Analysis::descriptions()(type());

    std::unique_ptr<ParameterSet> ps{nullptr};

    try
    {
        ps=parameters().cloneAs<ParameterSet>();
    }
    catch (...)
    {}

    auto results=std::make_unique<ResultSet>(
        std::move(ps),
        desc.name, "Result Report" );

    results->introduction() = desc.description;
    return results;
}



AnalysisDescription Analysis::description()
{
    return {"", ""};
}

const ParameterSet &Analysis::parameters() const
{
    return spBase().parameters();
}







// Add data to the queue and notify others
void SynchronisedAnalysisQueue::enqueue ( AnalysisInstance&& data )
{
    boost::unique_lock<boost::mutex> lock ( m_mutex );

    // Add the data to the queue
    m_queue.push ( std::move(data) );
    // Notify others that data is ready
    m_cond.notify_one();
}



// Get data from the queue. Wait for data if not available
AnalysisInstance SynchronisedAnalysisQueue::dequeue()
{
    boost::unique_lock<boost::mutex> lock ( m_mutex );

    // When there is no data, wait till someone fills it.
    // Lock is automatically released in the wait and obtained
    // again after the wait
    while ( m_queue.size() ==0 )
    {
        m_cond.wait ( lock );
    }

    // Retrieve the data from the queue
    AnalysisInstance result;
    std::swap(result, m_queue.front());
    m_queue.pop();
    return std::move(result);
}



void SynchronisedAnalysisQueue::storeProcessed(
    AnalysisInstance &&processedInstance)
{
    processed_.push_back(std::move(processedInstance));
}

void SynchronisedAnalysisQueue::cancelAll()
{
#warning MISSING!
//    while ( !isEmpty() ) {
//        boost::get<1> ( dequeue() )->cancel();
//    }
}





addToAnalysisTypeHierarchy(AnalysisWithParameters, "AnalysisWithParameters");

AnalysisWithParameters::AnalysisWithParameters(
    const std::shared_ptr<supplementedInputDataBase>& sp )
  : Analysis(sp)
{}







}
