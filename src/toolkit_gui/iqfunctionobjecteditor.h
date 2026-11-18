#ifndef IQFUNCTIONOBJECTEDITOR_H
#define IQFUNCTIONOBJECTEDITOR_H

#include "toolkit_gui_export.h"

#include <QWidget>
#include <QPointer>

#include "iqofdicteditor.h"

class QListView;
class QPushButton;
class QVBoxLayout;
class IQFunctionObjectListModel;


/**
 * Editor for the function objects of a controlDict:
 * list of function objects (left) and editor for the selected entry (right).
 * Function objects in the controlDict are edited as dictionaries,
 * new function objects are created from InsightCAE wrappers by editing their parameters
 * and generating them.
 */
class TOOLKIT_GUI_EXPORT IQFunctionObjectEditor
    : public QWidget
{
    Q_OBJECT

    IQFunctionObjectListModel* model_;
    QListView* list_;
    QPushButton *addBtn_, *generateBtn_, *removeBtn_;
    QVBoxLayout* editorLayout_;
    QPointer<QWidget> currentEditor_;
    IQOFDictEditor::Mode dictMode_ = IQOFDictEditor::TreeMode; ///< last view mode chosen by the user
    bool reselecting_ = false;

    void showEditorFor(const QModelIndex& index);
    void updateButtons();

public:
    IQFunctionObjectEditor(IQFunctionObjectListModel* model, QWidget* parent = nullptr);

    /**
     * transfer pending text edits of the current dictionary editor into the model
     * @return false, if the text could not be parsed
     */
    bool commitCurrentEditor();

public Q_SLOTS:
    void generateSelected();
    void removeSelected();
};

#endif // IQFUNCTIONOBJECTEDITOR_H
