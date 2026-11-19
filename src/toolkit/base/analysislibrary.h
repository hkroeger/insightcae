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



namespace insight {




class AnalysisLibraryLoader
{
public:
  enum LoadableItem
  {
    AnalysisLibrary,
    AnalysisVisualizationLibrary
  };

private:
    LoadableItem item_;
    bool modulesLoaded_;

    void loadConfiguredModules();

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

    static AnalysisLibraryLoader& analysisLibraries();
};






} // namespace insight

#endif // INSIGHT_ANALYSISLIBRARY_H
