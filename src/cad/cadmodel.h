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
 */

#ifndef INSIGHT_CAD_MODEL_H
#define INSIGHT_CAD_MODEL_H

#include "cadtypes.h"
#include "base/exception.h"
#include "cadparameter.h"
#include "astbase.h"
#include "cadfeature.h"
#include "datum.h"

#include "parser_fwd.h"

#include <vtkSmartPointer.h>
#include <vtkDataObject.h>

#include <map>
#include <string>




namespace insight 
{
namespace cad 
{


class DescriptionWithParameters;


namespace parser {
class SyntaxElementDirectory;
typedef std::shared_ptr<SyntaxElementDirectory> SyntaxElementDirectoryPtr;
}

std::ostream& operator<<(std::ostream& os, const Model& m);
    
class Model
: public ASTBase,
  public DependencySource
{
public:

    friend std::ostream& operator<<(std::ostream& os, const Model& m);

    typedef std::map<std::string, ScalarPtr> 	ScalarTableContents;
    typedef std::map<std::string, VectorPtr> 	VectorTableContents;
    typedef std::map<std::string, DatumPtr> 	DatumTableContents;
    typedef std::map<std::string, FunctionPtr> 	FunctionTableContents;
    typedef std::map<std::string, FeaturePtr> 	ModelstepTableContents;
    typedef std::map<std::string, ModelPtr> 	ModelTableContents;

    typedef std::map<std::string, FeatureSetPtr> 	VertexFeatureTableContents;
    typedef std::map<std::string, FeatureSetPtr> 	EdgeFeatureTableContents;
    typedef std::map<std::string, FeatureSetPtr> 	FaceFeatureTableContents;
    typedef std::map<std::string, FeatureSetPtr> 	SolidFeatureTableContents;
    typedef std::map<std::string, PostprocActionPtr> 	PostprocActionTableContents;
    typedef std::map<std::string, vtkSmartPointer<vtkDataObject> > 	DatasetTableContents;

    // typedef boost::spirit::qi::symbols<char, ScalarPtr> 	ScalarTable;
    // typedef boost::spirit::qi::symbols<char, VectorPtr> 	VectorTable;
    // typedef boost::spirit::qi::symbols<char, DatumPtr>          DatumTable;
    // typedef boost::spirit::qi::symbols<char, FeaturePtr> 	ModelstepTable;
    // typedef boost::spirit::qi::symbols<char, ModelPtr>          ModelTable;
    typedef std::set<std::string>                               ComponentSet;

    // typedef boost::spirit::qi::symbols<char, FeatureSetPtr> 	VertexFeatureTable;
    // typedef boost::spirit::qi::symbols<char, FeatureSetPtr> 	EdgeFeatureTable;
    // typedef boost::spirit::qi::symbols<char, FeatureSetPtr> 	FaceFeatureTable;
    // typedef boost::spirit::qi::symbols<char, FeatureSetPtr> 	SolidFeatureTable;
    // typedef boost::spirit::qi::symbols<char, PostprocActionPtr> PostprocActionTable;
    typedef DatasetTableContents                                DatasetTable;

protected:
    BOMDescriptionDataPtr description_;
    double              cost_;

    ScalarTableContents scalars_;
    VectorTableContents 		points_, directions_;
    DatumTableContents          datums_;
    FunctionTableContents       functions_;
    ModelstepTableContents modelsteps_;
    ComponentSet		components_;
    VertexFeatureTableContents  vertexFeatures_;
    EdgeFeatureTableContents    edgeFeatures_;
    FaceFeatureTableContents    faceFeatures_;
    SolidFeatureTableContents   solidFeatures_;
    ModelTableContents          models_;
    PostprocActionTableContents postprocActions_;
    DatasetTable        datasets_;

    insight::cad::parser::SyntaxElementDirectoryPtr syn_elem_dir_;
    boost::filesystem::path modelfile_;

    /**
     * names of symbols, which were only inherited from an enclosing scope
     * (in-situ submodels) and not (re-)defined in this model
     */
    std::set<std::string> inheritedSymbols_;


    void defaultVariables();
    void copyVariables(const ModelVariableTable& vars);

    /**
     * @brief warnIfDefinedElsewhere
     * issues a warning, if the symbol name is already used in
     * another symbol table than the given one. Which symbol is
     * picked up in expressions depends then on the context.
     */
    template<class Table>
    void warnIfDefinedElsewhere(const std::string& name, const Table& table) const;

    /**
     * calls f(table, kindDescription) for each symbol table
     */
    template<class F>
    void forEachSymbolTable(F&& f) const;

    size_t calcHash() const override;
    void build() override;

    Model(const Model& o, TreeCloneMap& tcm);

public:
    declareType("Model");
    DEPENDS_NOINVALIDATE((scalars_,points_, directions_,datums_,functions_,modelsteps_,
             vertexFeatures_,edgeFeatures_,faceFeatures_,solidFeatures_,
             models_));
    Model(const ModelVariableTable& vars = ModelVariableTable());
    Model(const std::string& modelname, const ModelVariableTable& vars = ModelVariableTable());
    Model(const boost::filesystem::path& modelfile, const ModelVariableTable& vars = ModelVariableTable());

    void setDescription(
        BOMDescriptionDataPtr args );
    void setCost(double cost);

    // const ScalarTable& 	scalarSymbols() const;
    // const VectorTable&	pointSymbols() const;
    // const VectorTable&	directionSymbols() const;
    // const DatumTable&	datumSymbols() const;
    // const ModelstepTable&	modelstepSymbols() const;
    // const VertexFeatureTable&	vertexFeatureSymbols() const;
    // const EdgeFeatureTable&	edgeFeatureSymbols() const;
    // const FaceFeatureTable& 	faceFeatureSymbols() const;
    // const SolidFeatureTable& 	solidFeatureSymbols() const;
    // const ModelTable& 	modelSymbols() const;
    // const PostprocActionTable& 	postprocActionSymbols() const;
    const DatasetTable& 	datasets() const;

    ModelVariableTable allVariables() const;

    /**
     * @brief markInherited
     * mark the given symbols as inherited from an enclosing scope.
     * Inherited symbols are visible inside the model but are not
     * re-exported by features which wrap the model (ModelFeature).
     * A later (re-)definition of a symbol removes the mark.
     */
    void markInherited(const ModelVariableTable& vars);
    bool isInherited(const std::string& name) const;
    const std::set<std::string>& inheritedSymbols() const;

    /**
     * @brief symbolKinds
     * @return the kinds of all symbols named "name",
     * e.g. "scalar" or "feature". Empty, if undefined.
     */
    std::vector<std::string> symbolKinds(const std::string& name) const;

    /**
     * @brief symbolNames
     * @return the names of all defined symbols
     */
    std::set<std::string> symbolNames() const;


    /**
     * @brief addScalar
     * add or replace existing
     * @param name
     * @param value
     */
    void addScalar(const std::string& name, ScalarPtr value);

    /**
     * @brief addScalarIfNotPresent
     * Only adds, if symbol is not present. Else it don't does nothing (not replace).
     * @param name
     * @param value
     */
    void addScalarIfNotPresent(const std::string& name, ScalarPtr value);
    void addPoint(const std::string& name, VectorPtr value);
    void addPointIfNotPresent(const std::string& name, VectorPtr value);
    void addDirection(const std::string& name, VectorPtr value);
    void addDirectionIfNotPresent(const std::string& name, VectorPtr value);
    void addDatum(const std::string& name, DatumPtr value);
    void addDatumIfNotPresent(const std::string& name, DatumPtr value);
    void addFunction(const std::string& name, FunctionPtr value);
    void addFunctionIfNotPresent(const std::string& name, FunctionPtr value);
    void addModelstep(const std::string& name, FeaturePtr value,
                      bool isComponent,
                      const std::string& featureDescription = std::string() );
    void addModelstepIfNotPresent(const std::string& name, FeaturePtr value,
                                  bool isComponent,
                                  const std::string& featureDescription = std::string() );

    void removeScalar(const std::string& name);
    void removePoint(const std::string& name);
    void removeDirection(const std::string& name);
    void removeDatum(const std::string& name);
    void removeFunction(const std::string& name);
    void removeModelstep(const std::string& name);

    void addVertexFeature(const std::string& name, FeatureSetPtr value);
    void addEdgeFeature(const std::string& name, FeatureSetPtr value);
    void addFaceFeature(const std::string& name, FeatureSetPtr value);
    void addSolidFeature(const std::string& name, FeatureSetPtr value);
    void addVertexFeatureIfNotPresent(const std::string& name, FeatureSetPtr value);
    void addEdgeFeatureIfNotPresent(const std::string& name, FeatureSetPtr value);
    void addFaceFeatureIfNotPresent(const std::string& name, FeatureSetPtr value);
    void addSolidFeatureIfNotPresent(const std::string& name, FeatureSetPtr value);
    void addModel(const std::string& name, ModelPtr value);
    void addPostprocAction(const std::string& name, PostprocActionPtr value);
    std::string addPostprocActionUnnamed(PostprocActionPtr value);

    void removePostprocAction(const std::string& name);

    void addDataset(const std::string& name, vtkSmartPointer<vtkDataObject> value);

    void removeDataset(const std::string& name);

    ScalarPtr lookupScalar(const std::string& name) const;
    VectorPtr lookupPoint(const std::string& name) const;
    VectorPtr lookupDirection(const std::string& name) const;
    DatumPtr lookupDatum(const std::string& name) const;
    FunctionPtr lookupFunction(const std::string& name) const;
    FeaturePtr lookupModelstep(const std::string& name) const;
    FeatureSetPtr lookupVertexFeature(const std::string& name) const;
    FeatureSetPtr lookupEdgeFeature(const std::string& name) const;
    FeatureSetPtr lookupFaceFeature(const std::string& name) const;
    FeatureSetPtr lookupSolidFeature(const std::string& name) const;
    ModelPtr lookupModel(const std::string& name) const;
    PostprocActionPtr lookupPostprocActionSymbol(const std::string& name) const;

    const ComponentSet& components() const 	
    {
        return components_;
    }

    bool isComponent(const std::string& name) const;
    
    BOMDescriptionDataPtr description() const;

    /**
     * @brief cost
     * @return
     * cost of this model only
     */
    double cost() const;

    /**
     * @brief totalCost
     * @return
     * cost of this model plus all submodel costs
     */
    double totalCost() const;

    const ScalarTableContents& scalars() const;
    const VectorTableContents&	points() const;
    const VectorTableContents&	directions() const;
    const DatumTableContents&	datums() const;
    const FunctionTableContents&	functions() const;
    const ModelstepTableContents&	modelsteps() const;
    const VertexFeatureTableContents& 	vertexFeatures() const;
    const EdgeFeatureTableContents& edgeFeatures() const;
    const FaceFeatureTableContents& faceFeatures() const;
    const SolidFeatureTableContents& solidFeatures() const;
    const ModelTableContents& models() const;
    const PostprocActionTableContents& postprocActions() const;

    std::shared_ptr<DependencySource>
    shallowClone(TreeCloneMap& tcm) const override;
};


}
}

#endif // INSIGHT_CAD_MODEL_H
