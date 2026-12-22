#ifndef INSIGHT_INSTALLATIONENVIRONMENT_H
#define INSIGHT_INSTALLATIONENVIRONMENT_H

#include <boost/filesystem/path.hpp>

namespace insight {

/**
 * @brief sharedObjectContaining
 * The shared library (or executable), whose mapped segments contain
 * the given address (code or static data).
 * Returns an empty path, if it cannot be determined.
 */
boost::filesystem::path sharedObjectContaining(const void* addr);

/**
 * @brief installationPrefix
 * Root of the InsightCAE tree (build directory, installation or
 * unpacked archive) from which the toolkit library was loaded.
 * It contains bin/, lib/ and share/insight/.
 * Determined from the location of the loaded library,
 * not from environment variables.
 * Returns an empty path, if it cannot be determined.
 */
const boost::filesystem::path& installationPrefix();

/**
 * @brief installationConfigScript
 * @return path to the insight_setenv.sh of the tree given by installationPrefix()
 */
boost::filesystem::path installationConfigScript();

/**
 * @brief ensureInstallationEnvironment
 * If the environment of the current process was not set up
 * for the tree given by installationPrefix() (i.e. INSIGHT_INSTDIR
 * is unset or points to another tree), source insight_setenv.sh
 * of this tree in a bash subprocess and import the resulting environment
 * into the current process. Thus child processes and PATH lookups
 * behave as if the script had been sourced before starting the process.
 * Does the work only once per process, subsequent calls do nothing.
 */
void ensureInstallationEnvironment();

}

#endif // INSIGHT_INSTALLATIONENVIRONMENT_H
