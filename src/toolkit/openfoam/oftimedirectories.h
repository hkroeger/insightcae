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

#ifndef INSIGHT_OFTIMEDIRECTORIES_H
#define INSIGHT_OFTIMEDIRECTORIES_H

#include <map>
#include <string>

#include <boost/filesystem.hpp>

#ifdef SWIG
%template(TimeDirectoryList) std::map<double, boost::filesystem::path>;
#endif

namespace insight
{

typedef std::map<double, boost::filesystem::path> TimeDirectoryList;

TimeDirectoryList listTimeDirectories(const boost::filesystem::path& dir, const boost::filesystem::path& fileInsideToAppend = "");

// std::string for compat with SWIG wrapper
std::string getLatestTimeDirectory(const boost::filesystem::path& dir);

/**
 * @brief formatTimeName
 * formats a time value like OpenFOAM's Time::timeName(t, precision) with timeFormat general
 */
std::string formatTimeName(double t, int precision);

/**
 * @brief timeNamePrecision
 * the smallest precision (significant digits, "general" time format)
 * under which OpenFOAM's Time::timeName() reproduces the given time directory name.
 * @return 0, if the name cannot be reproduced at any precision up to 18
 */
int timeNamePrecision(const std::string& timeName);

/**
 * @brief requiredTimePrecision
 * the timePrecision, under which OpenFOAM reproduces the name of the latest
 * time directory (in processor0, if parallel): currentPrecision, if that works,
 * else the smallest one that works.
 * @return 0, if there is no time directory or its name cannot be reproduced
 */
int requiredTimePrecision(
    const boost::filesystem::path& caseDir,
    bool parallel,
    int currentPrecision = 6 );

/**
 * @brief ensureTimePrecisionCoversTimeDirectories
 * Sets timePrecision in system/controlDict such that OpenFOAM reproduces the name
 * of the latest time directory (only for timeFormat general).
 *
 * ESI OpenFOAM (checked v2112 to v2606) increases the time precision at runtime when
 * writing at non-round times > 1, but on restart, it doesn't find these directories:
 * the search in Time::setControls only checks the 17/18-digit name (it stops as soon as
 * two precisions give the same name). Also, a re-read of the controlDict resets the
 * precision to the controlDict value.
 *
 * @return true, if the controlDict was modified
 */
bool ensureTimePrecisionCoversTimeDirectories(const boost::filesystem::path& caseDir, bool parallel);

}

#endif // INSIGHT_OFTIMEDIRECTORIES_H
