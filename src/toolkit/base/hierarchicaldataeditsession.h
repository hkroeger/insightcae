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
#ifndef INSIGHT_HIERARCHICALDATAEDITSESSION_H
#define INSIGHT_HIERARCHICALDATAEDITSESSION_H

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>

#include <boost/signals2.hpp>
#include <boost/utility.hpp>

#include "base/hierarchicalelement.h"
#include "base/observer_ptr.h"
#include "base/elementaction.h"

namespace insight {


/**
 * @brief The HierarchicalDataEditSession class
 * GUI-independent state of an editing session on a hierarchical data
 * structure (parameter set or result set):
 * - ownership of the data
 * - editing lock and bulk updates
 * - undo/redo (snapshots of the whole data structure)
 * - check states of the elements (for views, in which elements can be selected)
 * - temporary error marks on elements
 *
 * It is shared by the frontends (Qt item model, web frontend),
 * which only map it to their view classes.
 * Changes of the data itself are notified through the signals of
 * hierarchicalData::Element.
 *
 * Undo states are recorded explicitly by the frontend through
 * recordUndoState() after each change (the frontend knows, what the
 * user did and can provide a meaningful description).
 */
class HierarchicalDataEditSession
    : public boost::noncopyable
{
public:

    enum class CheckState { Unchecked, PartiallyChecked, Checked };

    enum class Severity { Warning, Error };


    /**
     * @brief The DisplayHints struct
     * how an element should be displayed.
     * The frontends map the flags to their means
     * (colors, fonts, CSS classes).
     */
    struct DisplayHints
    {
        /**
         * short text, which summarizes the value
         */
        std::string summaryText;

        /**
         * icon of the current value (e.g. of a selection), empty if none
         */
        std::string iconPath;

        bool necessary = false; ///< has to be set by the user
        bool hidden = false;    ///< normally not displayed
        bool expert = false;    ///< for experts only
        bool modified = false;  ///< differs from the default value
    };


    /**
     * @brief The ErrorMark class
     * marks an element as erroneous, as long as the object exists.
     */
    class ErrorMark
        : public boost::noncopyable
    {
        friend class HierarchicalDataEditSession;
        // null, if the session was deleted before the mark
        HierarchicalDataEditSession* session_;
        std::string path_;
        std::string explanation_;
        Severity severity_;

    public:
        ErrorMark(
            HierarchicalDataEditSession& session,
            const std::string& path,
            const std::string& explanation,
            Severity s );
        ~ErrorMark();

        inline const std::string& path() const { return path_; }
        inline const std::string& explanation() const { return explanation_; }
        inline Severity severity() const { return severity_; }
    };
    typedef std::shared_ptr<ErrorMark> ErrorMarkPtr;


    /**
     * @brief The EditingDisabler class
     * editing is disabled, as long as at least one object of this class exists.
     */
    class EditingDisabler
        : public boost::noncopyable
    {
        HierarchicalDataEditSession& session_;
    public:
        /**
         * executed, after the editing lock of this object was released
         */
        std::function<void()> additionalCleanup;

        EditingDisabler(HierarchicalDataEditSession& session);
        ~EditingDisabler();
    };


    /**
     * @brief The BulkUpdateGuard class
     * while it exists, no undo states are recorded.
     * On destruction, a single undo state is recorded and
     * bulkUpdateFinished is emitted.
     */
    class BulkUpdateGuard
        : public boost::noncopyable
    {
        HierarchicalDataEditSession& session_;
        std::string undoDescription_;
    public:
        BulkUpdateGuard(
            HierarchicalDataEditSession& session,
            const std::string& undoDescription );
        ~BulkUpdateGuard();
    };


    /**
     * @brief The UndoRecordingBlocker class
     * while it exists, changes are not recorded for undo (e.g. loading from file).
     * On destruction, the current state becomes the reference for the next undo state,
     * i.e. the blocked changes cannot be undone.
     */
    class UndoRecordingBlocker
        : public boost::noncopyable
    {
        HierarchicalDataEditSession& session_;
    public:
        UndoRecordingBlocker(HierarchicalDataEditSession& session);
        ~UndoRecordingBlocker();
    };


private:
    std::unique_ptr<hierarchicalData::Element> data_;

    // editing lock
    std::atomic<int> editingLocks_;

    // bulk updates and undo
    int bulkUpdates_;
    int undoRecordingBlocks_;

    struct UndoState
    {
        std::string description;
        std::unique_ptr<hierarchicalData::Element> data;
    };
    std::deque<UndoState> undoStates_, redoStates_;
    std::size_t maxUndoDepth_;
    // state of the data at the time of the last recorded change
    std::unique_ptr<hierarchicalData::Element> dataBeforeLastChange_;

    void refreshUndoReference();
    void pushUndoState(const std::string& description);
    void restore(std::deque<UndoState>& from, std::deque<UndoState>& to);

    // check states
    bool selectableElements_;
    struct CheckEntry
    {
        std::observer_ptr<hierarchicalData::Element> element;
        CheckState state;
    };
    std::map<const hierarchicalData::Element*, CheckEntry> checkStates_;
    void setCheckStateNoPropagation(const hierarchicalData::Element& e, CheckState cs);
    void setChildrenChecked(const hierarchicalData::Element& e, bool checked);
    void updateParentCheckState(const hierarchicalData::Element& e);

    // error marks, in order of creation
    std::vector<ErrorMark*> errorMarks_;

protected:
    /**
     * @brief dataWasReset
     * called after the data structure has been replaced
     * (not during construction of the base class)
     */
    virtual void dataWasReset();

public:

    /**
     * @brief editingStateChanged
     * argument: true, if editing is now enabled
     */
    boost::signals2::signal<void(bool)> editingStateChanged;

    boost::signals2::signal<void()> bulkUpdateFinished;

    /**
     * @brief undoStackChanged
     * the availability or description of the next undo/redo step has changed
     */
    boost::signals2::signal<void()> undoStackChanged;

    /**
     * @brief dataRestored
     * an undo or redo step has been applied to the data
     */
    boost::signals2::signal<void()> dataRestored;

    /**
     * @brief checkStateChanged
     * the check state of the given element has changed
     */
    boost::signals2::signal<void(const hierarchicalData::Element&)> checkStateChanged;

    /**
     * @brief errorMarksChanged
     * an error mark of the element at the given path was added or removed
     */
    boost::signals2::signal<void(const std::string&)> errorMarksChanged;


    HierarchicalDataEditSession(
        std::unique_ptr<hierarchicalData::Element>&& data,
        bool selectableElements = false,
        bool editingDisabled = false );

    virtual ~HierarchicalDataEditSession();


    // ========== data

    inline bool hasData() const { return bool(data_); }
    const hierarchicalData::Element& data() const;
    hierarchicalData::Element& dataRef();

    /**
     * @brief resetData
     * replace the data structure. Null is allowed (no data).
     * The undo/redo history is discarded.
     */
    void resetData(std::unique_ptr<hierarchicalData::Element>&& data);

    /**
     * @brief resetValue
     * assign the values from another data structure
     * (structure is adapted, see hierarchicalData::Element::assignFrom)
     */
    void resetValue(const hierarchicalData::Element& data);


    // ========== editing lock

    bool editingIsEnabled() const;
    std::shared_ptr<EditingDisabler> disableEditing();


    // ========== bulk updates

    std::shared_ptr<BulkUpdateGuard> beginBulkUpdate(
        const std::string& undoDescription = "bulk update" );
    bool isBulkUpdateInProgress() const;


    // ========== undo/redo

    /**
     * @brief recordUndoState
     * to be called after a change of the data.
     * Stores the state before the change for undo.
     * Ignored during bulk updates and while undo recording is blocked.
     */
    void recordUndoState(const std::string& description);

    std::shared_ptr<UndoRecordingBlocker> blockUndoRecording();
    bool isUndoRecordingBlocked() const;

    bool canUndo() const;
    bool canRedo() const;
    /**
     * description of the change, which is reverted by the next undo
     */
    std::string undoDescription() const;
    /**
     * description of the change, which is reapplied by the next redo
     */
    std::string redoDescription() const;
    void undo();
    void redo();

    /**
     * @brief setMaxUndoDepth
     * limit the number of stored undo states (0: unlimited, the default).
     * Each state is a copy of the whole data structure.
     */
    void setMaxUndoDepth(std::size_t n);


    // ========== check states

    inline bool hasSelectableElements() const { return selectableElements_; }

    /**
     * @brief checkState
     * elements are checked by default
     */
    CheckState checkState(const hierarchicalData::Element& e) const;

    /**
     * @brief setChecked
     * set the state of the element and all its children,
     * update the parents (partially checked, if not all children have the same state)
     */
    void setChecked(const hierarchicalData::Element& e, bool checked);


    // ========== error marks

    /**
     * @brief markError
     * mark the element at path as erroneous, until the returned object is deleted
     */
    ErrorMarkPtr markError(
        const std::string& path,
        const std::string& explanation,
        Severity s = Severity::Warning );

    /**
     * @brief errorMark
     * @return
     * the most recent error mark of the element at path, null if there is none
     */
    const ErrorMark* errorMark(const std::string& path) const;

    inline bool hasErrorMarks() const { return !errorMarks_.empty(); }


    // ========== display

    /**
     * @brief displayHints
     * base implementation: summary text only
     */
    virtual DisplayHints displayHints(const hierarchicalData::Element& e) const;

    /**
     * @brief invalidateCachedStates
     * discard cached display states (e.g. after the defaults changed)
     */
    virtual void invalidateCachedStates();


    // ========== actions

    /**
     * @brief actions
     * the actions offered for the element at path
     * (from the ElementActionRegistry).
     * Actions which change the data are disabled, while editing is disabled.
     */
    ElementActions actions(const std::string& path);
};


} // namespace insight

#endif // INSIGHT_HIERARCHICALDATAEDITSESSION_H
