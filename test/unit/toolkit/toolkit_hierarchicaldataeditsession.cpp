#include "base/exception.h"
#include "base/hierarchicaldataeditsession.h"
#include "base/parameterset.h"
#include "base/parameters/simpleparameter.h"
#include "base/parameters/arrayparameter.h"

#include <iostream>

using namespace std;
using namespace insight;


// test of the GUI-independent edit session state
// (undo/redo, editing lock, bulk updates, check states, error marks),
// which is shared by the Qt workbench and the web frontend


typedef HierarchicalDataEditSession S;


std::unique_ptr<ParameterSet> createSet()
{
    auto ps = ParameterSet::create();
    ps->insert<DoubleParameter>("a", 1.0, "a");
    {
        auto& grp = dynamic_cast<ParameterSet&>(
            ps->insert("grp", *ParameterSet::create("a group")) );
        grp.insert<DoubleParameter>("x", 10.0, "x");
        grp.insert<DoubleParameter>("y", 20.0, "y");
    }
    {
        auto proto = ParameterSet::create("element");
        proto->insert<DoubleParameter>("v", 0.0, "value");
        ps->insert<ArrayParameter>("arr", *proto, 2, "an array");
    }
    return ps;
}


DoubleParameter& dp(S& s, const std::string& path)
{
    return s.dataRef().get<DoubleParameter>(path);
}

double val(S& s, const std::string& path)
{
    return dp(s, path)();
}


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}



void testUndoRedo()
{
    S s(createSet());
    int nStackChanged=0, nRestored=0;
    s.undoStackChanged.connect([&]() { nStackChanged++; });
    s.dataRestored.connect([&]() { nRestored++; });

    check(!s.canUndo() && !s.canRedo(), "initially no undo/redo");

    dp(s, "a").set(2.0);
    s.recordUndoState("set a=2");
    dp(s, "grp/x").set(11.0);
    s.recordUndoState("set x=11");

    check(s.canUndo() && s.undoDescription()=="set x=11", "undo available");

    s.undo();
    check(val(s, "grp/x")==10.0 && val(s, "a")==2.0, "undo reverts last change");
    check(s.canRedo() && s.redoDescription()=="set x=11", "redo available");

    s.undo();
    check(val(s, "a")==1.0, "second undo reverts first change");
    check(!s.canUndo(), "undo stack empty");

    s.redo();
    check(val(s, "a")==2.0 && val(s, "grp/x")==10.0, "redo reapplies first change");
    s.redo();
    check(val(s, "grp/x")==11.0, "redo reapplies second change");
    check(!s.canRedo(), "redo stack empty");

    s.undo();
    dp(s, "grp/y").set(21.0);
    s.recordUndoState("set y=21");
    check(!s.canRedo(), "new change discards redo history");
    s.undo();
    check(val(s, "grp/y")==20.0 && val(s, "grp/x")==10.0, "undo after new change");

    check(nRestored==6, "dataRestored emitted per undo/redo step");
    check(nStackChanged>0, "undoStackChanged emitted");
}



void testStructureUndo()
{
    S s(createSet());
    auto& arr = s.dataRef().get<ArrayParameter>("arr");
    arr.appendEmpty();
    s.recordUndoState("append");
    check(arr.size()==3, "element appended");
    s.undo();
    check(s.dataRef().get<ArrayParameter>("arr").size()==2, "undo removes appended element");
    s.redo();
    check(s.dataRef().get<ArrayParameter>("arr").size()==3, "redo appends again");
}



void testBulkUpdate()
{
    S s(createSet());
    int nFinished=0;
    s.bulkUpdateFinished.connect([&]() { nFinished++; });
    {
        auto g = s.beginBulkUpdate("bulk");
        check(s.isBulkUpdateInProgress(), "bulk update in progress");
        {
            auto g2 = s.beginBulkUpdate("inner"); // nested
            dp(s, "a").set(3.0);
            s.recordUndoState("ignored 1");
        }
        check(nFinished==0, "nested guard does not finish");
        dp(s, "grp/x").set(13.0);
        s.recordUndoState("ignored 2");
    }
    check(!s.isBulkUpdateInProgress() && nFinished==1, "bulk update finished once");
    check(s.undoDescription()=="bulk", "single undo state for bulk update");
    s.undo();
    check(val(s, "a")==1.0 && val(s, "grp/x")==10.0, "bulk update undone at once");
    check(!s.canUndo(), "no further undo states");
}



void testUndoBlocking()
{
    S s(createSet());
    {
        auto b = s.blockUndoRecording();
        dp(s, "a").set(5.0);
        s.recordUndoState("blocked");
        check(!s.canUndo(), "no undo state while blocked");
    }
    dp(s, "grp/x").set(15.0);
    s.recordUndoState("after block");
    s.undo();
    check(val(s, "a")==5.0 && val(s, "grp/x")==10.0,
          "undo after block returns to the state after the blocked changes");
}



void testMaxUndoDepth()
{
    S s(createSet());
    s.setMaxUndoDepth(2);
    for (int i=2; i<=5; ++i)
    {
        dp(s, "a").set(i);
        s.recordUndoState("a="+std::to_string(i));
    }
    s.undo(); s.undo();
    check(val(s, "a")==3.0 && !s.canUndo(), "undo depth limited");
}



void testEditingLock()
{
    S s(createSet());
    std::vector<bool> states;
    s.editingStateChanged.connect([&](bool e) { states.push_back(e); });

    check(s.editingIsEnabled(), "editing initially enabled");
    bool cleanedUp=false;
    {
        auto l1 = s.disableEditing();
        l1->additionalCleanup = [&]() { cleanedUp=true; };
        {
            auto l2 = s.disableEditing();
            check(!s.editingIsEnabled(), "editing disabled");
        }
        check(!s.editingIsEnabled(), "still disabled while outer lock exists");
    }
    check(s.editingIsEnabled() && cleanedUp, "editing enabled again, cleanup executed");
    check(states==std::vector<bool>({false, true}), "editingStateChanged only on transitions");

    S s2(createSet(), false, true);
    check(!s2.editingIsEnabled(), "session created with editing disabled");
}



void testCheckStates()
{
    S s(createSet(), true);
    auto& grp = s.data().get<ParameterSet>("grp");
    auto& x = s.data().get<DoubleParameter>("grp/x");
    auto& y = s.data().get<DoubleParameter>("grp/y");
    int nChanged=0;
    s.checkStateChanged.connect([&](const hierarchicalData::Element&) { nChanged++; });

    check(s.checkState(x)==S::CheckState::Checked, "checked by default");

    s.setChecked(x, false);
    check(s.checkState(grp)==S::CheckState::PartiallyChecked, "parent partially checked");
    s.setChecked(y, false);
    check(s.checkState(grp)==S::CheckState::Unchecked, "parent unchecked");
    s.setChecked(grp, true);
    check(s.checkState(x)==S::CheckState::Checked
          && s.checkState(y)==S::CheckState::Checked, "children follow parent");
    check(nChanged>0, "checkStateChanged emitted");

    // removed and re-created element: no stale state
    auto& arr = s.dataRef().get<ArrayParameter>("arr");
    s.setChecked(arr.element(1), false);
    check(s.checkState(arr)==S::CheckState::PartiallyChecked, "array partially checked");
    arr.eraseValue(1);
    arr.appendEmpty();
    check(s.checkState(arr.element(1))==S::CheckState::Checked,
          "re-created element is checked");
}



void testErrorMarks()
{
    S::ErrorMarkPtr outliving;
    {
        S s(createSet());
        std::vector<std::string> changed;
        s.errorMarksChanged.connect([&](const std::string& p) { changed.push_back(p); });

        {
            auto m1 = s.markError("grp/x", "first", S::Severity::Warning);
            auto m2 = s.markError("grp/x", "second", S::Severity::Error);
            check(s.hasErrorMarks(), "error marks present");
            check(s.errorMark("grp/x")->explanation()=="second", "most recent mark returned");
            check(!s.errorMark("a"), "no mark on other element");
            m2.reset();
            check(s.errorMark("grp/x")->explanation()=="first", "earlier mark after removal");
        }
        check(!s.hasErrorMarks(), "all marks removed");
        check(changed.size()==4, "errorMarksChanged on add and remove");

        outliving = s.markError("a", "outliving");
    }
    outliving.reset(); // must not access the deleted session
    check(true, "error mark outliving the session");
}



int main()
{
    try
    {
        testUndoRedo();
        testStructureUndo();
        testBulkUpdate();
        testUndoBlocking();
        testMaxUndoDepth();
        testEditingLock();
        testCheckStates();
        testErrorMarks();
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }
    return 0;
}
