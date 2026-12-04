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

#ifndef INSIGHT_CAD_BATCHSCREENSHOT_H
#define INSIGHT_CAD_BATCHSCREENSHOT_H

#include <string>
#include <vector>

#include "boost/filesystem/path.hpp"
#include "boost/optional.hpp"
#include <armadillo>

namespace insight {
namespace cad {

class Model;


/**
 * @brief The ScreenshotRequest struct
 * one off-screen rendered image of a model
 */
struct ScreenshotRequest
{
  boost::filesystem::path file;

  /// view preset name or "custom", for messages only
  std::string viewName;

  /// unit viewing direction (from camera towards focal point)
  arma::mat viewDir;

  /// unit upward direction on screen, orthogonal to viewDir
  arma::mat upDir;

  /// focal point (image centre), bounding box centre if unset
  boost::optional<arma::mat> focus;

  /// half of the image height in model units, fitted to the bounding box if unset
  boost::optional<double> parallelScale;
};


/**
 * @brief parseScreenshotSpec
 * parses a screenshot specification of the form
 *   FILE[,view=NAME][,dir=X:Y:Z][,up=X:Y:Z][,focus=X:Y:Z][,scale=S]
 * view presets: iso (default), front, back, top, bottom, left, right.
 * dir and up override the preset.
 * Throws insight::Exception on invalid input.
 */
ScreenshotRequest parseScreenshotSpec(const std::string& spec);


/**
 * @brief parseImageSize
 * parses "WxH"
 */
std::pair<int,int> parseImageSize(const std::string& sizeSpec);


/**
 * @brief screenshotFeatureNames
 * the modelsteps which will be displayed:
 * the explicitly selected ones, if given (each has to exist),
 * otherwise the model components,
 * or all modelsteps, if the model has no components.
 */
std::vector<std::string> screenshotFeatureNames(
    const Model& model,
    const std::vector<std::string>& selectedFeatures = {} );


/**
 * @brief renderModelScreenshots
 * renders the selected features (see screenshotFeatureNames)
 * of a built model off-screen and writes one image file per request.
 */
void renderModelScreenshots(
    const Model& model,
    const std::vector<ScreenshotRequest>& requests,
    int width, int height,
    const std::vector<std::string>& selectedFeatures = {},
    std::ostream* log = nullptr );


} // namespace cad
} // namespace insight

#endif // INSIGHT_CAD_BATCHSCREENSHOT_H
