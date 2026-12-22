/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2026  Hannes Kroeger <hannes@kroegeronline.net>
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
#include "hierarchicaldataeditsession.h"

#include "base/exception.h"

#include <algorithm>

namespace insight {



// ========== ErrorMark

HierarchicalDataEditSession::ErrorMark::ErrorMark(
    HierarchicalDataEditSession& session,
    const std::string& path,
    const std::string& explanation,
    Severity s )
    : session_(&session),
    path_(path),
    explanation_(explanation),
    severity_(s)
{
    session_->errorMarks_.push_back(this);
    session_->errorMarksChanged(path_);
}


HierarchicalDataEditSession::ErrorMark::~ErrorMark()
{
    if (session_)
    {
        auto& em = session_->errorMarks_;
        em.erase(std::remove(em.begin(), em.end(), this), em.end());
        session_->errorMarksChanged(path_);
    }
}



// ========== EditingDisabler

HierarchicalDataEditSession::EditingDisabler::EditingDisabler(
    HierarchicalDataEditSession& session )
    : session_(session)
{
    if ( (session_.editingLocks_++) == 0 )
    {
        dbg(DetailedBusiness)<<"hierarchical data edit session: editing disabled";
        session_.editingStateChanged(false);
    }
}


HierarchicalDataEditSession::EditingDisabler::~EditingDisabler()
{
    if ( (--session_.editingLocks_) == 0 )
    {
        dbg(DetailedBusiness)<<"hierarchical data edit session: editing enabled";
        session_.editingStateChanged(true);
    }
    if (additionalCleanup) additionalCleanup();
}



// ========== BulkUpdateGuard

HierarchicalDataEditSession::BulkUpdateGuard::BulkUpdateGuard(
    HierarchicalDataEditSession& session,
    const std::string& undoDescription )
    : session_(session),
    undoDescription_(undoDescription)
{
    session_.bulkUpdates_++;
}


HierarchicalDataEditSession::BulkUpdateGuard::~BulkUpdateGuard()
{
    if ( (--session_.bulkUpdates_) == 0 )
    {
        if (!session_.isUndoRecordingBlocked())
        {
            session_.pushUndoState(undoDescription_);
        }
        session_.refreshUndoReference();
        session_.bulkUpdateFinished();
    }
}



// ========== UndoRecordingBlocker

HierarchicalDataEditSession::UndoRecordingBlocker::UndoRecordingBlocker(
    HierarchicalDataEditSession& session )
    : session_(session)
{
    session_.undoRecordingBlocks_++;
}


HierarchicalDataEditSession::UndoRecordingBlocker::~UndoRecordingBlocker()
{
    if ( (--session_.undoRecordingBlocks_) == 0 )
    {
        // the blocked changes are not undoable:
        // the next undo state starts from the current state
        session_.refreshUndoReference();
    }
}



// ========== session

HierarchicalDataEditSession::HierarchicalDataEditSession(
    std::unique_ptr<hierarchicalData::Element>&& data,
    bool selectableElements,
    bool editingDisabled )
    : editingLocks_(editingDisabled ? 1 : 0),
    bulkUpdates_(0),
    undoRecordingBlocks_(0),
    maxUndoDepth_(0),
    selectableElements_(selectableElements)
{
    resetData(std::move(data));
}


HierarchicalDataEditSession::~HierarchicalDataEditSession()
{
    // error marks might outlive the session (e.g. kept by timers):
    // detach them, they must not access the session anymore
    for (auto* em: errorMarks_)
        em->session_ = nullptr;
}


const hierarchicalData::Element& HierarchicalDataEditSession::data() const
{
    insight::assertion(bool(data_), "edit session has no data");
    return *data_;
}


hierarchicalData::Element& HierarchicalDataEditSession::dataRef()
{
    insight::assertion(bool(data_), "edit session has no data");
    return *data_;
}


void HierarchicalDataEditSession::resetData(
    std::unique_ptr<hierarchicalData::Element>&& data )
{
    data_ = std::move(data);

    checkStates_.clear();

    bool hadUndoStates = !undoStates_.empty() || !redoStates_.empty();
    undoStates_.clear();
    redoStates_.clear();
    refreshUndoReference();
    if (hadUndoStates) undoStackChanged();

    dataWasReset();
}


void HierarchicalDataEditSession::dataWasReset()
{}


void HierarchicalDataEditSession::resetValue(
    const hierarchicalData::Element& data )
{
    dataRef().assignFrom(data);
}




bool HierarchicalDataEditSession::editingIsEnabled() const
{
    return editingLocks_ == 0;
}


std::shared_ptr<HierarchicalDataEditSession::EditingDisabler>
HierarchicalDataEditSession::disableEditing()
{
    return std::make_shared<EditingDisabler>(*this);
}




std::shared_ptr<HierarchicalDataEditSession::BulkUpdateGuard>
HierarchicalDataEditSession::beginBulkUpdate(const std::string& undoDescription)
{
    return std::make_shared<BulkUpdateGuard>(*this, undoDescription);
}


bool HierarchicalDataEditSession::isBulkUpdateInProgress() const
{
    return bulkUpdates_ > 0;
}




void HierarchicalDataEditSession::refreshUndoReference()
{
    if (data_)
        dataBeforeLastChange_ = data_->clone();
    else
        dataBeforeLastChange_.reset();
}


void HierarchicalDataEditSession::pushUndoState(const std::string& description)
{
    if (!dataBeforeLastChange_)
        return;

    undoStates_.push_back({ description, std::move(dataBeforeLastChange_) });
    if (maxUndoDepth_>0)
    {
        while (undoStates_.size() > maxUndoDepth_)
            undoStates_.pop_front();
    }
    // a new change invalidates the redo history
    redoStates_.clear();

    undoStackChanged();
}


void HierarchicalDataEditSession::recordUndoState(const std::string& description)
{
    if (isBulkUpdateInProgress() || isUndoRecordingBlocked() || !data_)
        return;

    CurrentExceptionContext ex(
        DetailedBusiness, "store undo state %s", description.c_str() );

    pushUndoState(description);
    refreshUndoReference();
}


std::shared_ptr<HierarchicalDataEditSession::UndoRecordingBlocker>
HierarchicalDataEditSession::blockUndoRecording()
{
    return std::make_shared<UndoRecordingBlocker>(*this);
}


bool HierarchicalDataEditSession::isUndoRecordingBlocked() const
{
    return undoRecordingBlocks_ > 0;
}


bool HierarchicalDataEditSession::canUndo() const
{
    return !undoStates_.empty();
}


bool HierarchicalDataEditSession::canRedo() const
{
    return !redoStates_.empty();
}


std::string HierarchicalDataEditSession::undoDescription() const
{
    return undoStates_.empty() ? std::string() : undoStates_.back().description;
}


std::string HierarchicalDataEditSession::redoDescription() const
{
    return redoStates_.empty() ? std::string() : redoStates_.back().description;
}


void HierarchicalDataEditSession::restore(
    std::deque<UndoState>& from,
    std::deque<UndoState>& to )
{
    if (from.empty() || !data_)
        return;

    auto state = std::move(from.back());
    from.pop_back();

    CurrentExceptionContext ex(
        "restoring data state (%s)", state.description.c_str() );

    to.push_back({ state.description, data_->clone() });

    {
        UndoRecordingBlocker block(*this);
        data_->assignFrom(*state.data);
    }
    refreshUndoReference(); // also, if an outer blocker exists

    undoStackChanged();
    dataRestored();
}


void HierarchicalDataEditSession::undo()
{
    restore(undoStates_, redoStates_);
}


void HierarchicalDataEditSession::redo()
{
    restore(redoStates_, undoStates_);
}


void HierarchicalDataEditSession::setMaxUndoDepth(std::size_t n)
{
    maxUndoDepth_ = n;
    if (maxUndoDepth_>0 && undoStates_.size()>maxUndoDepth_)
    {
        while (undoStates_.size() > maxUndoDepth_)
            undoStates_.pop_front();
        undoStackChanged();
    }
}




HierarchicalDataEditSession::CheckState
HierarchicalDataEditSession::checkState(const hierarchicalData::Element& e) const
{
    auto i = checkStates_.find(&e);
    if (i!=checkStates_.end() && i->second.element.valid())
        return i->second.state;
    return CheckState::Checked;
}


void HierarchicalDataEditSession::setCheckStateNoPropagation(
    const hierarchicalData::Element& e, CheckState cs )
{
    auto& ne = const_cast<hierarchicalData::Element&>(e);
    auto i = checkStates_.find(&e);
    if (i!=checkStates_.end())
    {
        if (!i->second.element.valid())
        {
            // stale entry of a deleted element at the same address
            checkStates_.erase(i);
            i = checkStates_.end();
        }
    }

    if (i==checkStates_.end())
    {
        checkStates_.emplace(&e, CheckEntry{ std::observer_ptr<hierarchicalData::Element>(&ne), cs });
    }
    else
    {
        i->second.state = cs;
    }
    checkStateChanged(e);
}


void HierarchicalDataEditSession::setChildrenChecked(
    const hierarchicalData::Element& e, bool checked )
{
    for (int i=0; i<e.nChildren(); ++i)
    {
        auto& c = e.childElement(i);
        setCheckStateNoPropagation(
            c, checked ? CheckState::Checked : CheckState::Unchecked );
        setChildrenChecked(c, checked);
    }
}


void HierarchicalDataEditSession::updateParentCheckState(
    const hierarchicalData::Element& e )
{
    if ( !e.hasParent() || &e==data_.get() )
        return;

    auto& p = e.parent();
    if (&p == data_.get())
        return; // the root itself is not displayed

    int nChecked=0, nUnchecked=0, nPartChecked=0;
    for (int i=0; i<p.nChildren(); ++i)
    {
        switch (checkState(p.childElement(i)))
        {
        case CheckState::Checked: nChecked++; break;
        case CheckState::Unchecked: nUnchecked++; break;
        case CheckState::PartiallyChecked: nPartChecked++; break;
        }
    }

    CheckState newcs;
    if (nChecked>0 && nUnchecked==0 && nPartChecked==0)
        newcs=CheckState::Checked;
    else if (nUnchecked>0 && nChecked==0 && nPartChecked==0)
        newcs=CheckState::Unchecked;
    else
        newcs=CheckState::PartiallyChecked;

    if (newcs != checkState(p))
    {
        setCheckStateNoPropagation(p, newcs);
        updateParentCheckState(p);
    }
}


void HierarchicalDataEditSession::setChecked(
    const hierarchicalData::Element& e, bool checked )
{
    setCheckStateNoPropagation(
        e, checked ? CheckState::Checked : CheckState::Unchecked );
    setChildrenChecked(e, checked);
    updateParentCheckState(e);
}




HierarchicalDataEditSession::ErrorMarkPtr
HierarchicalDataEditSession::markError(
    const std::string& path,
    const std::string& explanation,
    Severity s )
{
    return std::make_shared<ErrorMark>(*this, path, explanation, s);
}


const HierarchicalDataEditSession::ErrorMark*
HierarchicalDataEditSession::errorMark(const std::string& path) const
{
    for (auto i=errorMarks_.rbegin(); i!=errorMarks_.rend(); ++i)
    {
        if ((*i)->path()==path)
            return *i;
    }
    return nullptr;
}




HierarchicalDataEditSession::DisplayHints
HierarchicalDataEditSession::displayHints(const hierarchicalData::Element& e) const
{
    DisplayHints dh;
    dh.summaryText = e.summaryText();
    return dh;
}


void HierarchicalDataEditSession::invalidateCachedStates()
{}




ElementActions HierarchicalDataEditSession::actions(const std::string& path)
{
    auto acts = ElementActionRegistry::actionsFor(*this, path);
    if (!editingIsEnabled())
    {
        for (auto& a: acts)
        {
            if (!a.readOnly)
                a.enabled = false;
        }
    }
    return acts;
}


} // namespace insight
