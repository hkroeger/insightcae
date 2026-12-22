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

#include "boost/thread.hpp"
#include <chrono>
#include "astbase.h"
#include "base/exception.h"

namespace insight
{
namespace cad
{

std::mutex ASTBase::cancel_mtx_;
std::set<std::thread::id> ASTBase::cancel_requests_;


namespace
{

// time spent in nested checkForBuildDuringAccess calls of the current thread
thread_local double nestedAccessTime_ = 0.;

/**
 * measures the wall time of a checkForBuildDuringAccess call.
 * The time of nested calls (inputs, which are built from within build())
 * is collected separately, so that the exclusive build time can be determined.
 */
struct AccessTimer
{
  std::chrono::steady_clock::time_point start_;
  double outerNested_;

  AccessTimer()
    : start_(std::chrono::steady_clock::now()),
      outerNested_(nestedAccessTime_)
  {
    nestedAccessTime_=0.;
  }

  double elapsed() const
  {
    return std::chrono::duration<double>(
          std::chrono::steady_clock::now()-start_ ).count();
  }

  double exclusive() const
  {
    return std::max(0., elapsed()-nestedAccessTime_);
  }

  ~AccessTimer()
  {
    nestedAccessTime_ = outerNested_ + elapsed();
  }
};

}


void ASTBase::cancelRebuild(std::thread::id thread_id)
{
  std::lock_guard<std::mutex> l(cancel_mtx_);
  cancel_requests_.insert(thread_id);
}

void ASTBase::clearCancelRequest(std::thread::id thread_id)
{
  std::lock_guard<std::mutex> l(cancel_mtx_);
  cancel_requests_.erase(thread_id);
}

  
ASTBase::ASTBase()
: valid_(false),
  building_(false),
  hash_(0),
  buildTime_(0.)
{}

ASTBase::ASTBase(const ASTBase& o)
: valid_(bool(o.valid_)),
  building_(false),
  hash_(o.hash_),
  buildTime_(o.buildTime_)
{
}


ASTBase::~ASTBase()
{}

void ASTBase::setValid()
{
  valid_=true;
}

bool ASTBase::restoreFromCache()
{
  return false;
}

void ASTBase::storeInCache()
{}

bool ASTBase::valid() const
{
  return valid_;
}

bool ASTBase::building() const
{
    return building_;
}

void ASTBase::invalidate()
{
    valid_=false;
    hash_=0;
}



void ASTBase::checkForBuildDuringAccess() const
{
  {
    std::lock_guard<std::mutex> l(cancel_mtx_);
    auto i = cancel_requests_.find(std::this_thread::get_id());
    if ( i != cancel_requests_.end())
      {
        cancel_requests_.erase(i);
        insight::dbg()<<"issue cancel rebuild request"<<std::endl;
        throw RebuildCancelException();
      }
  }

  {
      // includes the time waiting for a concurrent build of this entity,
      // which is thus not attributed to the build time of the caller
      AccessTimer timer;

      std::lock_guard<std::mutex> l(build_mtx_);
      if (!valid())
      {
          auto nct=const_cast<ASTBase*>(this);

          building_=true;
          if (!nct->restoreFromCache())
          {
            AccessTimer buildTimer;
            nct->build();
            nct->buildTime_=buildTimer.exclusive();
            nct->storeInCache();
          }
          building_=false;
          const_cast<ASTBase*>(this)->setValid();
      }
  }
}




size_t ASTBase::hash() const
{
  if (hash_==0)
    {
      hash_=calcHash();
    }
  return hash_;
}

ASTBase &ASTBase::operator=(const ASTBase &o)
{
  valid_=bool(o.valid_);
  building_=false;
  hash_=o.hash_;
  buildTime_=o.buildTime_;
  return *this;
}


}
}
