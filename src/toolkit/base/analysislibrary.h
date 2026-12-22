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

#ifndef INSIGHT_ANALYSISLIBRARY_H
#define INSIGHT_ANALYSISLIBRARY_H




#include <boost/filesystem.hpp>
#include <vector>
#include <string>



namespace insight {




class AnalysisLibraryLoader
{
public:
  enum LoadableItem
  {
    AnalysisLibrary,
    AnalysisVisualizationLibrary
  };

  /**
   * information about a module library, which was requested for loading
   */
  struct LibraryLoadInfo
  {
    enum Status { Loaded, Failed, Filtered };

    std::string module;                    ///< label of the .module file, empty if added directly
    boost::filesystem::path configFile;    ///< the .module file, empty if added directly
    boost::filesystem::path library;       ///< library file passed to the loader
    Status status = Failed;
    std::string message;                   ///< reason of failure
    std::vector<std::string> analyses;     ///< analysis types registered while loading
  };

private:
    LoadableItem item_;
    bool modulesLoaded_;
    std::vector<LibraryLoadInfo> libraryLoadInfo_;
    std::vector<boost::filesystem::path> searchedModuleDirectories_;

    void loadConfiguredModules();

    void addLibrary(const boost::filesystem::path& lib, LibraryLoadInfo info);

    /**
     * assign the registered analysis types to the loaded libraries
     * by the shared object, which contains their registration
     */
    void updateLibraryAnalyses();

protected:
    std::vector<void*> handles_;
    AnalysisLibraryLoader(LoadableItem it = AnalysisLibrary);
    static AnalysisLibraryLoader theAnalysisLibraries;
public:
    ~AnalysisLibraryLoader();

    /**
     * load the module libraries listed in modules.d/ *.module, if not yet done.
     * This happens automatically at static initialization, if libtoolkit is linked
     * into the executable. If libtoolkit is loaded via dlopen (e.g. as a dependency
     * of an OpenFOAM library listed in controlDict libs), loading is deferred until
     * the first call of this function (e.g. through analysisLibraries()).
     */
    void ensureModulesLoaded();

    void addLibrary(const boost::filesystem::path& lib);

    /**
     * all libraries, which were requested for loading so far,
     * in the order of the requests
     */
    const std::vector<LibraryLoadInfo>& libraryLoadInfo() const;

    /**
     * the modules.d directories, which were searched for .module files
     */
    const std::vector<boost::filesystem::path>& searchedModuleDirectories() const;

    static AnalysisLibraryLoader& analysisLibraries();
};






} // namespace insight

#endif // INSIGHT_ANALYSISLIBRARY_H
