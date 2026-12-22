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


#ifndef INSIGHT_OPENFOAMCASE_H
#define INSIGHT_OPENFOAMCASE_H

#include "base/case.h"

#include "openfoam/ofenvironment.h"
#include "openfoam/openfoamdict.h"
#include "openfoam/ofdicts.h"
#include "openfoam/ofes.h"


namespace insight {

    
    
class ProgressDisplayer;
class OutputAnalyzer;



class OpenFOAMCase
    : public Case
{
public:
    typedef enum {
        cellVolumeWeightMapMethod,
        directMapMethod
    } MapMethod;

protected:
    mutable boost::variant<std::string,OFEnvironment> env_;

    FieldList fields_;
    bool fieldListCompleted_;
    MapMethod requiredMapMethod_;

    OpenFOAMCase *parentRegion_;
    std::map<std::string, std::shared_ptr<OpenFOAMCase> > regions_;
    
    void createFieldListIfRequired() const;

    const OFEnvironment& env() const;

public:
    OpenFOAMCase ( const std::string& OFELabel = OFEs::currentOrPreferredOFE() );
    OpenFOAMCase ( const OFEnvironment& env );

    /**
     * copying is not supported (see Case)
     */
    OpenFOAMCase ( const OpenFOAMCase& other ) =delete;
    OpenFOAMCase& operator= ( const OpenFOAMCase& other ) =delete;

    /**
     * transfers all elements and regions.
     * The elements and the region cases are rebound to the new object.
     */
    OpenFOAMCase ( OpenFOAMCase&& other );
    OpenFOAMCase& operator= ( OpenFOAMCase&& other );

    virtual ~OpenFOAMCase();

    inline void setParentRegion(OpenFOAMCase* pr)
    {
        parentRegion_=pr;
    }

    bool hasParentRegion() const;
    OpenFOAMCase& parentRegion() const;

    inline void setRequiredMapMethod ( const MapMethod mm )
    {
        requiredMapMethod_=mm;
    }

    inline MapMethod requiredMapMethod() const
    {
        return requiredMapMethod_;
    }

    void addRegionCase(const std::string& regionName, std::shared_ptr<OpenFOAMCase> regionCase);

    void addField ( const std::string& name, const FieldInfo& field );

    boost::filesystem::path boundaryDictPath(const boost::filesystem::path& location, const std::string& regionName = std::string(), const std::string& time = "constant" ) const;
    void parseBoundaryDict (
            const boost::filesystem::path& location,
            OFDictData::dict& boundaryDict,
            const std::string& regionName = std::string(),
            const std::string& time = "constant" ) const;

    std::unique_ptr<OFDictData::dict>
    parseBoundaryDict (
        const boost::filesystem::path& location,
        const std::string& regionName = std::string(),
        const std::string& time = "constant" ) const;

    std::set<std::string> getUnhandledPatches ( OFDictData::dict& boundaryDict ) const;

    template<class BC>
    void addRemainingBCs ( OFDictData::dict& boundaryDict, const typename BC::Parameters& params )
    {
        typedef std::set<std::string> StringSet;
        StringSet unhandledPatches = getUnhandledPatches ( boundaryDict );

        for ( StringSet::const_iterator i=unhandledPatches.begin(); i!=unhandledPatches.end(); i++ ) {
            insert ( new BC ( *this, *i, boundaryDict, params ) );
        }
    }

    void addRemainingBCs ( const std::string& bc_type, OFDictData::dict& boundaryDict, const ParameterSet& ps );

    inline const OFEnvironment& ofe() const
    {
        return env();
    }
    inline int OFversion() const
    {
        return env().version();
    }

    OpenFOAMCase createEmptyCompatibleCase() const;

    bool isCompressible() const;
    bool isCompressible(const std::string& phaseName) const;

    void modifyFilesOnDiskBeforeDictCreation ( const boost::filesystem::path& location ) const;
    virtual std::shared_ptr<OFdicts> createDictionaries() const;
    virtual void modifyMeshOnDisk ( const boost::filesystem::path& location ) const;
    virtual void modifyCaseOnDisk ( const boost::filesystem::path& location ) const;

    virtual void createOnDisk 
    ( 
        const boost::filesystem::path& location, 
        std::shared_ptr<OFdicts> dictionaries, 
        const std::shared_ptr<std::vector<boost::filesystem::path> > restrictToFiles = std::shared_ptr<std::vector<boost::filesystem::path> >()
    ) const;
    virtual void createOnDisk 
    ( 
        const boost::filesystem::path& location, 
        const std::shared_ptr<std::vector<boost::filesystem::path> > restrictToFiles = std::shared_ptr<std::vector<boost::filesystem::path> >()
    ) const;

    virtual bool meshPresentOnDisk ( const boost::filesystem::path& location ) const;

    /**
     * check, if the "libs" entry in location/system/controlDict contains the
     * given library (e.g. "libpatchRegionToCell.so").
     * Returns false, if there is no controlDict.
     */
    static bool controlDictLoadsLibrary (
        const boost::filesystem::path& location,
        const std::string& libName );

    virtual bool outputTimesPresentOnDisk ( const boost::filesystem::path& location, bool checkpar=false ) const;
    virtual void removeProcessorDirectories ( const boost::filesystem::path& location ) const;

    std::string cmdString
    (
        const boost::filesystem::path& location,
        const std::string& cmd,
        std::vector<std::string> argv
    )
    const;

    void executeCommand
    (
        const boost::filesystem::path& location,
        const std::string& cmd,
        std::vector<std::string> argv = std::vector<std::string>(),
        std::vector<std::string>* output = NULL,
        int np=0,
        std::string *ovr_machine=NULL
    ) const;

    void runSolver
    (
        const boost::filesystem::path& location,
        OutputAnalyzer& analyzer,
        std::string solverName,
        int np=0,
        const std::vector<std::string>& addopts = std::vector<std::string>()
    ) const;

    JobPtr forkCommand
    (
        const boost::filesystem::path& location,
        const std::string& cmd,
        std::vector<std::string> argv = std::vector<std::string>(),
        std::string *ovr_machine = nullptr
    ) const;

    void runBlockMesh
    (
        const boost::filesystem::path& location,
        int nBlocks=1,
        ProgressDisplayer* progressDisplayer=nullptr
    ) const;

    inline const FieldList& fields() const
    {
        createFieldListIfRequired();
        return fields_;
    }

    inline FieldList& fields()
    {
        createFieldListIfRequired();
        return fields_;
    }

    std::vector<std::string> fieldNames() const;

    bool hasField(const std::string& fname ) const;

    bool hasPrghPressureField() const;

    inline FieldInfo& field ( const std::string& fname )
    {
        createFieldListIfRequired();
        return fields_.find ( fname )->second;
    }


    void setFromXML(const std::string& xml, const boost::filesystem::path& file, bool skipOFE=true, bool skipBCs=false, const boost::filesystem::path& casepath="");
    void loadFromFile(const boost::filesystem::path& file, bool skipOFE=true, bool skipBCs=false, const boost::filesystem::path& casepath="");
    

    virtual bool hasCyclicBC() const;

    OFDictData::dict diagonalSolverSetup() const;
    OFDictData::dict stdAsymmSolverSetup(double tol=1e-7, double reltol=0.0, int minIter=0, const std::string& preCon="DILU") const;
    OFDictData::dict stdSymmSolverSetup(double tol=1e-7, double reltol=0.0, int maxIter=1000) const;
    OFDictData::dict smoothSolverSetup(double tol=1e-7, double reltol=0.0, int minIter=0) const;
    OFDictData::dict GAMGSolverSetup(double tol=1e-7, double reltol=0.0) const;
    OFDictData::dict GAMGPCGSolverSetup(double tol=1e-7, double reltol=0.0) const;

    std::vector<boost::filesystem::path> functionObjectOutputDirectories
    (
        const boost::filesystem::path& location
    ) const;

};



#ifdef SWIG
%template(getOpenFOAMCaseElement) insight::OpenFOAMCase::get<const OpenFOAMCaseElement>;
#endif


}

#endif // INSIGHT_OPENFOAMCASE_H
