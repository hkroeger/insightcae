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


#ifndef INSIGHT_ANALYSIS_H
#define INSIGHT_ANALYSIS_H

#include "base/exception.h"
#include "base/progressdisplayer.h"
#include "base/parameters.h"
#include "base/parameterset.h"
#include "base/factory.h"
#include "base/resultset.h"
#include "base/analysistypehierarchy.h"
#include "base/analysisstepcontrol.h"
#include "base/operatingsystem.h"
#include "base/installationenvironment.h"
#include "boost/chrono/duration.hpp"
#include "boost/range/algorithm/transform.hpp"

#include "base/progressdisplayer/textprogressdisplayer.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <queue>
#include <thread>

#include <boost/filesystem.hpp>
#include <boost/thread.hpp>

#include "analysis__AnalysisWithParameters__Parameters_headers.h"

namespace insight
{



struct AnalysisDescription {
    std::string name;
    std::string description;
};

/**
 * An analysis is the basic container in InsightCAE.
 * It take a set of parameters and its designation is to computes from it a set of results.
 * An analysis always has an associated working directory for outputting intermediate files and result data.
 */
class Analysis
{


public:
    declareType ( "Analysis" );

#ifndef SWIG
    declareFactoryTable2(
        Analysis,
        AnalysisFactories, analyses,
        const std::shared_ptr<supplementedInputDataBase>& );

    declareStaticFunctionTable2(
        SupplementedInputDataFactories, supplementedInputDatas,
        std::unique_ptr<supplementedInputDataBase>,
        ParameterSetInput&&, const boost::filesystem::path&, ActionProgress& );

    declareStaticFunctionTable2(
        DefaultParameterFactories, defaultParameters,
        std::unique_ptr<ParameterSet> );

    declareStaticFunctionTable2(
        CategoryFunctions, categories,
        std::string );

    declareStaticFunctionTable2(
        GalleryOrderFunctions, galleryOrders,
        int );

    declareStaticFunctionTable2(
        CompatibleOperatingSystemFunctions, compatibleOperatingSystemFunctions,
        OperatingSystemSet );

    declareStaticFunctionTable2(
        ValidatorFunctions, validators,
        ParameterSet_ValidatorPtr );

    declareStaticFunctionTable2(
        PropositionsForParameterFunctions, propositionsForParameter,
        std::unique_ptr<ParameterSet>,
        const std::string&, const ParameterSet& );

    declareStaticFunctionTable2(
        DescriptionFunctions, descriptions,
        AnalysisDescription );
#endif

    template<class AnalysisInstance>
    struct Add
    {
        Add()
        {
            addToFactoryTable2(
                Analysis,
                AnalysisFactories, analyses,
                AnalysisInstance );

            addToStaticFunctionTable2(
                Analysis,
                SupplementedInputDataFactories, supplementedInputDatas,
                AnalysisInstance,
                (&std::make_unique<
                    typename AnalysisInstance::supplementedInputData,
                    ParameterSetInput&&,
                    const boost::filesystem::path&,
                    ActionProgress&>) );

            addToStaticFunctionTable2(
                Analysis,
                DefaultParameterFactories, defaultParameters,
                AnalysisInstance, &AnalysisInstance::defaultParameters );

            addToStaticFunctionTable2(
                Analysis,
                CategoryFunctions, categories,
                AnalysisInstance,
                &AnalysisInstance::category );

            addToStaticFunctionTable2(
                Analysis,
                GalleryOrderFunctions, galleryOrders,
                AnalysisInstance,
                &AnalysisInstance::galleryOrder );

            addToStaticFunctionTable2(
                Analysis,
                CompatibleOperatingSystemFunctions, compatibleOperatingSystemFunctions,
                AnalysisInstance, &AnalysisInstance::compatibleOperatingSystems );

            addToStaticFunctionTable2(
                Analysis,
                PropositionsForParameterFunctions, propositionsForParameter,
                AnalysisInstance, &AnalysisInstance::getPropositionsForParameter);

            addToStaticFunctionTable2(
                Analysis,
                DescriptionFunctions, descriptions,
                AnalysisInstance,  &AnalysisInstance::description);

            AnalysisTypeHierarchy::global().registerType<AnalysisInstance>();

            // this registration object is a static variable in the library,
            // which defines the analysis. Its address tells, where the analysis
            // comes from, even if the library was pulled in as a dependency
            // of another library.
            definingLibraries()[AnalysisInstance::typeName_()] =
                sharedObjectContaining(this);
        }
    };

    /**
     * @brief definingLibraries
     * analysis type name => shared object (library or executable),
     * which contains the registration of the analysis
     */
    static std::map<std::string, boost::filesystem::path>& definingLibraries();

    /**
     * @brief analyses
     * get the list of defined analyses
     * @return
     */
    static std::set<std::string> availableAnalysisTypes(
        const std::set<std::string>& restrictToCategories = {} );


private:
    std::shared_ptr<supplementedInputDataBase> sp_;

protected:
    /**
     * stops on violated constraints (unless bypassed, see inputValidationBypassed)
     * and on failed deferred quantities
     */
    static void checkInputData(supplementedInputDataBase& sid);

    void resetParameters(
        std::shared_ptr<supplementedInputDataBase> sid );

public:
    
    static std::string category();

    /**
     * @brief galleryOrder
     * position of the analysis in the selection gallery:
     * low values are placed on top, high values at the bottom.
     * The default is defaultGalleryOrder.
     */
    static const int defaultGalleryOrder = 500;
    static int galleryOrder();
    static OperatingSystemSet compatibleOperatingSystems();

    static ParameterSet_ValidatorPtr validator();

    /**
     * @brief getPropositionsForParameter
     * return proposed values for a selected parameter in the parameter set
     * @param parameterPath
     * path of the parameter in the set, for which propositions are to be returned
     * @param currentParameterValues
     * the current values of all the parameters in the set
     * @return
     * a parameterset which contains only entries with type of the parameter in question.
     * Each entry represents a proposed value and the name of the parameter the label of
     * the proposed value.
     * An empty set means there are no propositions.
     */
    static std::unique_ptr<ParameterSet> getPropositionsForParameter(
        const std::string& parameterPath,
        const ParameterSet& currentParameterValues );


    /**
     * create analysis from components.
     * @param name Analysis name
     * @param description Short description of the analysis intent
     * @param ps Analysis parameter set
     * @param exePath Path of working directory. Empty path "" requests a temporary storage directory. If the directory is not existing, it will be created and removed when the analysis object is deleted. This behaviour can be overridden by calling setKeepExecutionDirectory or setRemoveExecutionDirectory.
     */
    Analysis(
        const std::shared_ptr<supplementedInputDataBase>& sp );

    virtual ~Analysis();

    static AnalysisDescription description();

    virtual boost::filesystem::path executionPath() const;
    virtual const ParameterSet& parameters() const;

    inline const supplementedInputDataBase& spBase() const
    {
        return *sp_;
    }

    virtual ResultSetPtr createResultSet() const;

    virtual ResultSetPtr operator() (
        ProgressDisplayer& displayer = consoleProgressDisplayer ) =0;
};





typedef std::shared_ptr<Analysis> AnalysisPtr;




class AnalysisWithParameters
    : public Analysis
{
public:

#include "analysis__AnalysisWithParameters__Parameters.h"
/*
PARAMETERSET>>> AnalysisWithParameters Parameters

userInformation = set {
 cause = string "" "Cause of the analysis."
 notes = string "" "Additional notes"
 version = int 1 ""
 modification = int 1 ""
}

<<<PARAMETERSET
*/

public:
    typedef supplementedInputDataDerived<Parameters> supplementedInputData;
    addParameterMembers_SupplementedInputData(AnalysisWithParameters::Parameters);

public:
    AnalysisWithParameters(
        const std::shared_ptr<supplementedInputDataBase>& sp
        );

    inline const supplementedInputDataFromParameters& spPBase() const
    {
        return
            dynamic_cast<const supplementedInputDataFromParameters&>(
              spBase() );
    }



};




#ifndef SWIG
struct AnalysisInstance
{
  std::string name;
  std::shared_ptr<ParameterSet> parameters_; // needs to exist, until analysis is finished
  AnalysisPtr analysis;
  ResultSetPtr results;
  std::exception_ptr exception;
};

typedef std::vector<AnalysisInstance> AnalysisInstanceList;

// Queue class that has thread synchronisation
class SynchronisedAnalysisQueue
{

private:
    std::queue<AnalysisInstance> m_queue; // Use STL queue to store data
    boost::mutex m_mutex; // The mutex to synchronise on
    boost::condition_variable m_cond; // The condition to wait for
    AnalysisInstanceList processed_;

public:

    // Add data to the queue and notify others
    void enqueue ( AnalysisInstance&& data );

    // Get data from the queue. Wait for data if not available
    AnalysisInstance dequeue();

    void storeProcessed(AnalysisInstance&& processedInstance);

    inline size_t n_instances() const
    {
        return m_queue.size();
    }

    inline void clear()
    {
        m_queue=std::queue<AnalysisInstance>();
        processed_.clear();
    }

    inline bool isEmpty()
    {
        return m_queue.size() ==0;
    }

    inline AnalysisInstance& front()
    {
        return m_queue.front();
    }

    void cancelAll();

    inline const AnalysisInstanceList& processed() const
    {
        return processed_;
    }
};

#endif



}

#endif // INSIGHT_ANALYSIS_H
