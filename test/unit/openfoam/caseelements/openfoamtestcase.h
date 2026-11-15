#ifndef OPENFOAMTESTCASE_H
#define OPENFOAMTESTCASE_H

#include <functional>
#include "openfoam/openfoamcase.h"
#include "base/casedirectory.h"

using namespace std;
using namespace boost;
using namespace insight;





enum CaseFeature
{
    Numerics, TransportProperties, TurbulenceModel,
    InletBoundaryCondition, OutletBoundaryCondition, WallBoundaryCondition,
    DefaultBoundaryConditions
};




typedef std::set<CaseFeature> CaseFeatures;




class OpenFOAMTestCase
 : public OpenFOAMCase
{

protected:
    CaseDirectory dir_;
    CaseFeatures exclFeats_;
    std::vector<std::string> solverOutput_;

    /**
     * Executes the solver (or any other OpenFOAM command) in the case
     * directory, captures its stdout and stderr in solverOutput_
     * and checks the output for messages, which indicate a silently
     * ignored configuration (see checkSolverOutput)
     */
    void runAndCheckSolver(const std::string& solverName, const std::vector<std::string>& args = {}, int np=0);

public:
  OpenFOAMTestCase(const string& OFEname, CaseFeatures exclFeats = {});

  virtual void run() =0;

  /**
   * runs the test case. On failure, the contents of all case
   * dictionaries are dumped to stderr.
   *
   * Known solver crashes at exit (OF-1.6.4: segfault in
   * leastSquares-related destructor) are tolerated, if the solver
   * has written at least one time directory beyond the initial one.
   */
  void runTest();

  const boost::filesystem::path& dir() const;
  const std::vector<std::string>& solverOutput() const;
};


/**
 * Throws UnsupportedFeature, if the given executable (solver or utility)
 * is not available in the OpenFOAM environment of the case.
 */
void requireExecutable(const OpenFOAMCase& c, const std::string& exeName);


/**
 * Scan solver output for messages, which indicate that a part of the
 * configuration was ignored by OpenFOAM without a fatal error,
 * e.g. an unknown function object type or a library which could not
 * be loaded. Throws, if any of them is found.
 */
void checkSolverOutput(const std::vector<std::string>& output);



int executeTest(std::function<void(void)> testAlgo);


/**
 * assert, that a function object named foName has written output
 * into the postProcessing directory of the case (or below a time
 * directory in older OpenFOAM versions).
 * Returns the list of files found.
 */
std::vector<boost::filesystem::path> assertFunctionObjectOutput(
    const boost::filesystem::path& caseDir,
    const std::string& foName );


/**
 * read the contents of an OpenFOAM case file, which may be
 * compressed (i.e. file.gz exists instead of file)
 */
std::string readCaseFile(const boost::filesystem::path& file);


/**
 * assert, that a file named fileName exists in the latest time directory
 */
void assertFieldInLatestTimeDirectory(
    const boost::filesystem::path& caseDir,
    const std::string& fieldName );

#endif // OPENFOAMTESTCASE_H
