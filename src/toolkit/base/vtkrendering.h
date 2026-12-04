#ifndef VTKRENDERING_H
#define VTKRENDERING_H

#include <vector>
#include <string>
#include <map>
#include <limits>
#include <thread>

#include <boost/filesystem.hpp>
#include <boost/thread.hpp>
#include <boost/variant.hpp>
#include <boost/fusion/tuple.hpp>
#include "base/linearalgebra.h"
#include "base/spatialtransformation.h"
#include "base/tools.h"

#include "vtkSmartPointer.h"
#include "vtkPolyData.h"
#include "vtkColorTransferFunction.h"
#include "vtkLookupTable.h"
#include "vtkVolume.h"
#include "vtkCamera.h"
#include "vtkScalarBarActor.h"
#include "vtkRenderWindow.h"
#include "vtkActor.h"
#include "vtkColorSeries.h"
#include "vtkProperty.h"
#include "base/datasetrepresentation.h"
#include "vtkRenderer.h"
#include "vtkCellData.h"
#include "vtkPointData.h"
#include "vtkAlgorithm.h"
#include "vtkOpenFOAMReader.h"
//#include "vtkPOpenFOAMReader.h"
#include "vtkUnstructuredGrid.h"
#include "vtkMultiBlockDataSet.h"
#include "vtkCompositeDataGeometryFilter.h"
#include "vtkDataSetMapper.h"
#include "vtkAlgorithmOutput.h"
#include "vtkStreamTracer.h"

#include "boost/property_tree/ptree.hpp"


#include "vtkUnstructuredGridAlgorithm.h"

#include "vtkPassInputTypeAlgorithm.h"

class vtkCompositeDataSet;
class vtkAppendFilter;
class vtkMultiProcessController;

namespace insight {
class ResultSection;
class ResultElementCollection;
}

class vtkCleanArrays : public vtkPassInputTypeAlgorithm
{
public:
    static vtkCleanArrays* New();
    vtkTypeMacro(vtkCleanArrays, vtkPassInputTypeAlgorithm);
    void PrintSelf(ostream& os, vtkIndent indent) override;

//    //@{
//    /**
//   * The user can set the controller used for inter-process communication. By
//   * default set to the global communicator.
//   */
//    void SetController(vtkMultiProcessController* controller);
//    vtkGetObjectMacro(Controller, vtkMultiProcessController);
//    //@}

    //@{
    /**
   * When set to true (false by default), 0 filled array will be added for
   * missing arrays on this process (instead of removing partial arrays).
   */
    vtkSetMacro(FillPartialArrays, bool);
    vtkGetMacro(FillPartialArrays, bool);
    vtkBooleanMacro(FillPartialArrays, bool);
    //@}

protected:
    vtkCleanArrays();
    ~vtkCleanArrays() override;

    int RequestData(vtkInformation* request, vtkInformationVector** inputVector,
                    vtkInformationVector* outputVector) override;

    vtkMultiProcessController* Controller;

    bool FillPartialArrays;

private:
    vtkCleanArrays(const vtkCleanArrays&) = delete;
    void operator=(const vtkCleanArrays&) = delete;

public:
    class vtkArrayData;
    class vtkArraySet;
};

/**
 * @brief The vtkCompositeDataToUnstructuredGridFilter class
 * copied here from PVVTKExtensionsMisc, because PVExtensions
 * are not available in MXE cross compiler (only plain VTK)
 */
class vtkCompositeDataToUnstructuredGridFilter
    : public vtkUnstructuredGridAlgorithm
{
public:
    static vtkCompositeDataToUnstructuredGridFilter* New();
    vtkTypeMacro(vtkCompositeDataToUnstructuredGridFilter, vtkUnstructuredGridAlgorithm);
    void PrintSelf(ostream& os, vtkIndent indent) override;

    //@{
    /**
   * Get/Set the composite index of the subtree to be merged. By default set to
   * 0 i.e. root, hence entire input composite dataset is merged.
   */
    vtkSetMacro(SubTreeCompositeIndex, unsigned int);
    vtkGetMacro(SubTreeCompositeIndex, unsigned int);
    //@}

    //@{
    /**
   * Turn on/off merging of coincidental points.  Frontend to
   * vtkAppendFilter::MergePoints. Default is on.
   */
    vtkSetMacro(MergePoints, bool);
    vtkGetMacro(MergePoints, bool);
    vtkBooleanMacro(MergePoints, bool);
    //@}

    //@{
    /**
   * Get/Set the tolerance to use to find coincident points when `MergePoints`
   * is `true`. Default is 0.0.
   *
   * This is simply passed on to the internal vtkAppendFilter::vtkLocator used to merge points.
   * @sa `vtkLocator::SetTolerance`.
   */
    vtkSetClampMacro(Tolerance, double, 0.0, VTK_DOUBLE_MAX);
    vtkGetMacro(Tolerance, double);
    //@}

protected:
    vtkCompositeDataToUnstructuredGridFilter();
    ~vtkCompositeDataToUnstructuredGridFilter() override;

    /**
   * This is called by the superclass.
   * This is the method you should override.
   */
    int RequestData(vtkInformation* request, vtkInformationVector** inputVector,
                    vtkInformationVector* outputVector) override;

    int FillInputPortInformation(int port, vtkInformation* info) override;

    /**
   * Remove point/cell arrays not present on all processes.
   */
    void RemovePartialArrays(vtkUnstructuredGrid* data);

    void AddDataSet(vtkDataSet* ds, vtkAppendFilter* appender);

    void ExecuteSubTree(vtkCompositeDataSet* cd, vtkAppendFilter* output);
    unsigned int SubTreeCompositeIndex;
    bool MergePoints;
    double Tolerance;

private:
    vtkCompositeDataToUnstructuredGridFilter(
        const vtkCompositeDataToUnstructuredGridFilter&) = delete;
    void operator=(const vtkCompositeDataToUnstructuredGridFilter&) = delete;
};



namespace insight
{


vtkSmartPointer<vtkPolyData> createArrows(
        std::vector<std::pair<arma::mat, arma::mat> > from_to,
        bool glyph2d=true
    );


extern const std::vector<double>
    colorMapData_SD,
    colorMapData_NICEdge,
    colorMapData_BlueGreenOrange,
    colorMapData_CoolToWarm,
    colorMapData_BlackBodyRadiation,
    colorMapData_Rainbow;


vtkSmartPointer<vtkLookupTable> createColorMap(
        const std::vector<double>& cb = colorMapData_SD,
        int nc=32,
        bool logscale = false
        );

typedef std::pair<double, double> MinMax;

typedef enum { OnCell = 0, OnPoint = 1 } FieldSupport;

struct FieldSelection
   : public boost::fusion::tuple
    <
     std::string,
     FieldSupport,
     int
    >
{
  FieldSelection(
      std::string fieldName,
      FieldSupport fieldSupport,
      int component=-1
      );

  std::string fieldName() const;
};

typedef boost::variant<boost::blank,MinMax> RangeSelection;

struct FieldColor : public boost::fusion::tuple
    <
     FieldSelection,
     vtkSmartPointer<vtkLookupTable>,
     RangeSelection
    >
{
  FieldColor(FieldSelection fieldSelection,
             vtkSmartPointer<vtkLookupTable> lookupTable,
             RangeSelection rangeSelection);

  vtkSmartPointer<vtkLookupTable> lookupTable() const;
};

typedef boost::variant
    <
     arma::mat,
     FieldColor
    >
        ColorSpecification;



MinMax calcRange(
    FieldSelection fsel,
    const std::vector<vtkDataSet*> datasets,
    const std::vector<vtkAlgorithm*> algorithms
    );

/**
 * Build a vtkColorTransferFunction from a colormap data table (same format as
 * colorMapData_SD / colorMapData_CoolToWarm etc.: groups of 4 doubles
 * [position, R, G, B]).  The control-point positions are mapped linearly onto
 * the data range [range.first, range.second].
 */
vtkSmartPointer<vtkColorTransferFunction> createColorTransferFunction(
        const MinMax& range,
        const std::vector<double>& cb = colorMapData_CoolToWarm
        );


class MultiBlockDataSetExtractor
{
  vtkMultiBlockDataSet* mbds_;

  std::map<vtkDataObject*,int> flatIndices_;

  void generateIndexMap();

public:
  MultiBlockDataSetExtractor(vtkAlgorithmOutput* mbds);
  MultiBlockDataSetExtractor(vtkMultiBlockDataSet* mbds);

  std::set<int> flatIndices(const std::vector<std::string>& groupNamePatterns) const;

  void findObjectsBelowNode(
          std::vector<std::string> name_pattern,
          vtkDataObject* input,
          std::set<int>& res) const;

  static const std::string
      PatchesBlockLabel,
      InternalMeshBlockLabel,
      ZonesBlockLabel,
      CellZonesBlockLabel,
      FaceZonesBlockLabel;
};



extern boost::mutex VTKlock; // only one renderer c at a time

class VTKOffscreenScene
    : boost::mutex::scoped_lock
{

protected:
  vtkSmartPointer<vtkRenderer> renderer_;
  vtkSmartPointer<vtkRenderer> insetRenderer_;
  vtkSmartPointer<vtkRenderWindow> renderWindow_;

  mutable std::string currentViewTitle_;

  bool insetActive_ = false;

  template<class Mapper>
  vtkSmartPointer<vtkActor> configureActor(
      vtkSmartPointer<Mapper>& mapper,
      ColorSpecification colorspec,
      DatasetRepresentation repr
      )
  {
    auto actor = vtkSmartPointer<vtkActor>::New();

    if (const auto* c = boost::get<arma::mat>(&colorspec))
    {
      mapper->ScalarVisibilityOff();
      actor->GetProperty()->SetColor((*c)(0), (*c)(1), (*c)(2));
    }
    else if (const auto *c = boost::get<FieldColor>(&colorspec))
    {
      auto fsel=boost::fusion::get<0>(*c);
      auto fieldname = boost::fusion::get<0>(fsel);
      auto fs = boost::fusion::get<1>(fsel);
      auto cmpt = boost::fusion::get<2>(fsel);
      auto lut = boost::fusion::get<1>(*c);
      auto rsel = boost::fusion::get<2>(*c);

      mapper->SetInterpolateScalarsBeforeMapping(true);
      mapper->SetLookupTable(lut);
      mapper->ScalarVisibilityOn();
      switch (fs)
      {
        case OnPoint:
          mapper->SetScalarModeToUsePointFieldData();
          break;
        case OnCell:
          mapper->SetScalarModeToUseCellFieldData();
          break;
      }

      if (cmpt<0)
      {
        lut->SetVectorModeToMagnitude();
      }
      else
      {
        lut->SetVectorModeToComponent();
        lut->SetVectorComponent(cmpt);
      }
      mapper->SelectColorArray(fieldname.c_str());
      MinMax mm;
      if (const auto *mima = boost::get<MinMax>(&rsel))
      {
          mm=*mima;
      }
      else
      {
          insight::assertion(
               mapper->GetInput()!=nullptr,
              "expected dataset input!");
          mm=calcRange(fsel, { mapper->GetInput() }, {});
      }
      mapper->SetScalarRange(mm.first, mm.second);

    }

    actor->SetMapper(mapper);
    actor->GetProperty()->BackfaceCullingOff();
    actor->GetProperty()->SetRepresentation(repr);

    return actor;
  }

  void setParallelScale(
      vtkRenderer* ren,
      boost::variant<double, std::pair<double,double> > scaleOrSize
      );
  void fitRenderer(vtkRenderer* ren, const double bnds[6], double mult);

public:
  VTKOffscreenScene();
  ~VTKOffscreenScene();

  template<class Mapper=vtkDataSetMapper>
  vtkActor* add(
      vtkAlgorithmOutput *inputPort,
      ColorSpecification colorspec = ColorSpecification(insight::vec3(0,0,0)),
      DatasetRepresentation repr = Surface
      )
  {
      inputPort->GetProducer()->Update();

      auto mapper = vtkSmartPointer<Mapper>::New();
      mapper->SetInputConnection(inputPort);

      return addProperties<Mapper>(mapper, colorspec, repr);
  }

  template<class Mapper=vtkDataSetMapper, class InputData>
  vtkActor* add(
      InputData input,
      ColorSpecification colorspec = ColorSpecification(insight::vec3(0,0,0)),
      DatasetRepresentation repr = Surface
      )
  {
    auto mapper = vtkSmartPointer<Mapper>::New();
    mapper->SetInputData(input);

    return addProperties<Mapper>(mapper, colorspec, repr);
  }

  void addActor2D(vtkSmartPointer<vtkActor2D> actor);

  template<class Mapper>
  vtkActor* addProperties(
      vtkSmartPointer<Mapper>& mapper,
      ColorSpecification colorspec,
//      vtkDataSet *ds,
      DatasetRepresentation repr = Surface
      )
  {
    auto actor = configureActor<Mapper>(mapper, colorspec, repr);
    renderer_->AddActor(actor);
    return actor;
  }

  template<class Actor>
  Actor* addActor(vtkSmartPointer<Actor> actor)
  {
      return addActor<Actor>(actor.Get());
  }

  template<class Actor>
  Actor* addActor(Actor* actor)
  {
      renderer_->AddActor(actor);
      return actor;
  }

  /**
   * @brief setupInset
   * Idempotently creates a secondary renderer occupying a normalized-coordinate
   * sub-rectangle of the same render window, meant to host a small "locator"
   * overview (e.g. showing the overall geometry plus a highlight of what the
   * main view currently shows). Does not attach it to the render window; use
   * showInset()/hideInset() for that, so callers can scope its visibility to
   * only the exports that should carry it.
   */
  void setupInset(
      double vxmin, double vymin, double vxmax, double vymax,
      const arma::mat& background = insight::vec3(0.93, 0.93, 0.93)
      );

  void showInset();
  void hideInset();
  bool insetActive() const;

  /**
   * @brief resetInsetClippingRange
   * Recomputes the inset camera's near/far clipping planes from the actors
   * currently in the inset renderer, without touching its position or
   * parallel scale. Needed whenever geometry is added to (or removed from)
   * the inset after its one-time fitInset() call - e.g. a highlight actor
   * placed above/below the extent the inset was originally fit to would
   * otherwise risk falling outside the stale clipping range set up back then.
   */
  void resetInsetClippingRange();

  vtkCamera* insetCamera();

  template<class Mapper=vtkDataSetMapper>
  vtkActor* addToInset(
      vtkAlgorithmOutput *inputPort,
      ColorSpecification colorspec = ColorSpecification(insight::vec3(0,0,0)),
      DatasetRepresentation repr = Surface
      )
  {
      inputPort->GetProducer()->Update();

      auto mapper = vtkSmartPointer<Mapper>::New();
      mapper->SetInputConnection(inputPort);

      auto actor = configureActor<Mapper>(mapper, colorspec, repr);
      insetRenderer_->AddActor(actor);
      return actor;
  }

  template<class Mapper=vtkDataSetMapper, class InputData>
  vtkActor* addToInset(
      InputData input,
      ColorSpecification colorspec = ColorSpecification(insight::vec3(0,0,0)),
      DatasetRepresentation repr = Surface
      )
  {
    auto mapper = vtkSmartPointer<Mapper>::New();
    mapper->SetInputData(input);

    auto actor = configureActor<Mapper>(mapper, colorspec, repr);
    insetRenderer_->AddActor(actor);
    return actor;
  }

  void removeInsetActor(vtkActor* act);

  vtkSmartPointer<vtkScalarBarActor> addColorBar(
      const std::string& title,
      vtkScalarsToColors* lut,
      double x=0.9, double y=0.1,
      bool horiz=false,
      double w=0.09, double len=0.8,
      double fontmult=3.
      );


  void exportX3D(const boost::filesystem::path& file) const;

  /**
   * @brief setImageSize
   * set the size of the render window, i.e. the pixel size of exported images
   */
  void setImageSize(int width, int height);

  /**
   * @brief exportImage
   * render the scene and write it into a bitmap file.
   * The format is selected from the file extension:
   * .png (also used, if there is no extension), .jpg/.jpeg, .bmp, .tif/.tiff, .pnm/.ppm
   */
  void exportImage(const boost::filesystem::path& imagefile) const;
  std::unique_ptr<TemporaryFile> exportImage() const;

  vtkCamera* activeCamera();
  void setupActiveCamera(
      const insight::View& view,
      boost::variant<
         boost::blank,
         double, // scale
         std::pair<double,double> // Lh, Lv
        > scaleOrSize = boost::blank() );

  typedef boost::variant<
      double, // scale
      std::pair<double,double> // Lh, Lv
      > ParallelScale;

  void setParallelScale(
      ParallelScale scaleOrSize
      );

  void fitAll(double mult=1.05);

  void fitInset(double mult=1.05);
  void fitInset(const double bnds[6], double mult=1.05);

  void clearScene();

  template<class Actor>
  void removeActor(Actor* act)
  {
      renderer_->RemoveActor(act);
  }

  // Volumes must be removed via RemoveVolume, not RemoveActor, because
  // vtkRenderer maintains a separate vtkVolumeCollection for them.
  void removeVolume(vtkVolume* vol)
  {
      renderer_->RemoveVolume(vol);
  }

  void removeVolume(vtkSmartPointer<vtkVolume> vol)
  {
      renderer_->RemoveVolume(vol);
  }

  void removeActor2D(vtkActor2D* act);

  void addSnapshotToResults(
      ResultElementCollection& results,
      const boost::filesystem::path& fileTemplate,
      const std::string& shortDesc,
      const std::string& longDesc = std::string()
      ) const;


  void addDiagonalViews(
      ResultElementCollection& results,
      const insight::CoordinateSystem& baseCS,
      double cameraDistance,
      const boost::filesystem::path& basefilename,
      const std::string& viewDescription,
      boost::optional<ParallelScale> parallelScale = boost::none
      );
};



/**
 * @brief extractBlocks
 * extracts blocks by index and returns multiblock algo
 * @param input
 * @param blockIdxs
 * @return
 */
vtkSmartPointer<vtkAlgorithm>
extractBlocks(vtkAlgorithmOutput *input, const std::set<int>& blockIdxs);

/**
 * @brief extractBlocks
 * extracts blocks by hierarchy and regex name pattern
 * @param input
 * @param groupNamePatterns
 * @return
 * extracted blocks, merged into single unstructured grid
 */
vtkSmartPointer<vtkUnstructuredGridAlgorithm>
extractBlocks(vtkAlgorithmOutput *input, const std::vector<std::string>& groupNamePatterns);


vtkSmartPointer<vtkUnstructuredGridAlgorithm> OpenFOAMPatches(
    vtkAlgorithmOutput *input, const std::string& namePattern);

vtkSmartPointer<vtkUnstructuredGridAlgorithm> OpenFOAMPatch(
    vtkAlgorithmOutput *input, const std::string& exactName);

vtkSmartPointer<vtkUnstructuredGridAlgorithm> OpenFOAMInternalMesh(
    vtkAlgorithmOutput *input);


class OpenFOAMCaseScene
  : public VTKOffscreenScene
{
  vtkSmartPointer<vtkOpenFOAMReader> ofcase_;
  std::map<std::string,int> patches_;
  std::vector<double> times_;

public:
  OpenFOAMCaseScene(const boost::filesystem::path& casepath, bool readZones=false, int np=1);

  vtkMultiBlockDataSet* GetOutput();

  const std::vector<double>& times() const;

  /**
   * @brief setTimeValue
   * @param t
   * desired time value
   * @return
   * returns the actually set value. That shall be the closest time step available.
   */
  double setTimeValue(double t);

  void setTimeIndex(vtkIdType timeId);

  vtkSmartPointer<vtkOpenFOAMReader> ofcase() const;
  vtkSmartPointer<vtkUnstructuredGridAlgorithm> internalMeshFilter() const;
  vtkSmartPointer<vtkUnstructuredGrid> internalMesh() const;

  std::vector<std::string> matchingPatchNames(const std::string& patchNamePattern) const;

  vtkPolyData* patch(const std::string& name) const;
  vtkSmartPointer<vtkUnstructuredGridAlgorithm> patchesFilter(const std::string& namePattern) const;
  vtkSmartPointer<vtkUnstructuredGrid> patches(const std::string& namePattern) const;

  vtkSmartPointer<vtkCompositeDataGeometryFilter> extractBlock(int blockIdx) const;
  vtkSmartPointer<vtkCompositeDataGeometryFilter> extractBlock(const std::string& name) const;
  vtkSmartPointer<vtkAlgorithm> extractBlocks(const std::set<int>& blockIdxs) const;
  vtkSmartPointer<vtkCompositeDataGeometryFilter> extractBlock(const std::set<int>& blockIdxs) const;
};


template<class T>
T average(vtkDataArray *arr)
{
    T avg=0.;
    for (int i=0; i<arr->GetNumberOfTuples(); ++i)
    {
        avg += arr->GetTuple1(i);
    }
    avg/=double(arr->GetNumberOfTuples());
    return avg;
}

template<>
arma::mat average(vtkDataArray *arr);


void forEachUnconnectedPart(
    OpenFOAMCaseScene& scene,
    const boost::filesystem::path& exePath,
    ResultSection *section,
    vtkAlgorithm* in,
    std::function<void(vtkAlgorithm*, ResultSection*, int )> displayRegion);

/**
 * @brief arrowGlyphs
 * @param locations
 * one 3D point per row
 * @param vectors
 * one vector per row
 * @param scaleFactor
 * the scale factor
 * @return
 */
vtkSmartPointer<vtkAlgorithm>
arrowGlyphs(
    const std::vector<arma::mat>& locations,
    const std::vector<arma::mat>& vectors,
    double maxArrowLen
);

std::pair<arma::mat,vtkIdType>
dataSetSize(
    vtkAlgorithmOutput* inputPort);

arma::mat
dataSetCenter(
    vtkAlgorithmOutput* inputPort);


std::pair<
 vtkSmartPointer<vtkVolume>,
 vtkSmartPointer<vtkColorTransferFunction>
>
volumeRender(
    vtkAlgorithmOutput *input,
    FieldSelection Tfield
    );

/**
 * @brief volumeRender_fast
 * Faster alternative to volumeRender(): resamples the input onto a fixed-
 * resolution regular grid and ray-casts that instead of tetrahedralizing the
 * whole mesh. Much cheaper on large meshes; tuned to produce opacity levels
 * matching volumeRender()'s output (see implementation for the derivation).
 */
std::pair<
 vtkSmartPointer<vtkVolume>,
 vtkSmartPointer<vtkColorTransferFunction>
>
volumeRender_fast(
    vtkAlgorithmOutput *input,
    FieldSelection Tfield
    );

struct TerminationCriterion
{
    std::string terminationFieldName;
    double terminationLowerThreshold;
};

struct TerminationContext {
    vtkDataSet*   dataset;
    vtkDataArray* scalars;      // the array name
    double        threshold;    // 1e-3
    std::vector<double> weights; // scratch, sized to max cell size
};

class StreamTracerHandle
{
    /**
     * @brief tc_
     * needs to stay alive as long as the vtkStreamTracer
     */
    std::shared_ptr<TerminationContext> tc_;
    vtkSmartPointer<vtkStreamTracer> str_;
public:
    StreamTracerHandle(
        std::shared_ptr<TerminationContext> tc_,
        vtkSmartPointer<vtkStreamTracer>);

    vtkStreamTracer* operator()();
    operator vtkStreamTracer* ();
};

StreamTracerHandle
streamTracer(
    vtkAlgorithmOutput* domain,
    vtkAlgorithmOutput* seeds,
    std::string velocityFieldName,
    int direction = vtkStreamTracer::BOTH,
    double maxLength = DBL_MAX,
    boost::optional<TerminationCriterion> = {}
);

}

#endif // VTKRENDERING_H
