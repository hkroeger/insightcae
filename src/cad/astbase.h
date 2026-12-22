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

#ifndef INSIGHT_CAD_ASTBASE_H
#define INSIGHT_CAD_ASTBASE_H

#include <set>
#include <thread>
#include <mutex>
#include <atomic>


namespace insight
{
namespace cad
{


class RebuildCancelException
{
};

/**
 * implements update-on-request framework
 */
class ASTBase
{
  std::atomic<bool> valid_;
  mutable std::atomic<bool> building_;

  
  static std::mutex cancel_mtx_;
  static std::set<std::thread::id> cancel_requests_;

  mutable std::mutex build_mtx_;

protected:
  void setValid();

  mutable size_t hash_;

  /**
   * wall time in seconds, which the last call of build() took,
   * excluding the time spent in building (or waiting for) inputs
   * from within build(). Zero, if the result was restored from cache.
   */
  double buildTime_;

  virtual size_t calcHash() const =0;
  virtual void build() =0;

  /**
   * called before build(). If it returns true, the result was obtained
   * otherwise (e.g. from a cache) and build() is skipped.
   */
  virtual bool restoreFromCache();

  /**
   * called after a successful build()
   */
  virtual void storeInCache();

public:
  static void cancelRebuild(std::thread::id thread_id = std::this_thread::get_id());

  /**
   * remove a pending cancellation request for the given thread
   * (e.g. when a thread ends, before it has reached a cancellation point)
   */
  static void clearCancelRequest(std::thread::id thread_id = std::this_thread::get_id());

  ASTBase();
  ASTBase(const ASTBase& o);
  virtual ~ASTBase();
  
  bool valid() const;
  bool building() const;
  virtual void invalidate();

  virtual void checkForBuildDuringAccess() const;

  /**
   * @brief hash
   * @return
   * returns the hash, if it already computed. Triggers computation otherwise
   */
  size_t hash() const;

  inline double buildTime() const { return buildTime_; }

  ASTBase& operator=(const ASTBase& o);

};


}
}

#endif // INSIGHT_CAD_ASTBASE_H
