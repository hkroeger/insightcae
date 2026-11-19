#ifndef IQOFDICTEDITOR_H
#define IQOFDICTEDITOR_H

#include "toolkit_gui_export.h"

#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QStackedWidget;
class QToolButton;
class QTreeView;
class IQOFDictModel;


/**
 * Editor for an OpenFOAM dictionary (IQOFDictModel),
 * switchable between a tree view and a text editor (OpenFOAM syntax).
 *
 * Text edits are transferred into the model when switching back to the tree view
 * or when applyText() is called. Text, which can not be parsed, is not transferred.
 */
class TOOLKIT_GUI_EXPORT IQOFDictEditor
    : public QWidget
{
    Q_OBJECT

public:
    enum Mode { TreeMode, TextMode };

private:
    IQOFDictModel* model_;
    Mode mode_;

    QToolButton *treeBtn_, *textBtn_;
    QStackedWidget* stack_;
    QTreeView* tree_;
    QPlainTextEdit* text_;
    QLabel* textStatus_;

    void treeContextMenu(const QPoint& pos);
    void updateButtons();

public:
    IQOFDictEditor(IQOFDictModel* model, Mode mode = TreeMode, QWidget* parent = nullptr);

    Mode mode() const;

    /**
     * true, if the text editor contains changes, which were not yet transferred into the model
     */
    bool hasPendingTextChanges() const;

public Q_SLOTS:
    /**
     * Switch the view. When switching from text to tree,
     * the text is parsed first. If this fails, the mode is not changed.
     * @return true, if the requested mode is active afterwards
     */
    bool setMode(Mode mode);

    /**
     * Transfer the text into the model, if it was modified.
     * @return false, if the text could not be parsed (model unchanged)
     */
    bool applyText();

Q_SIGNALS:
    void modeChanged(IQOFDictEditor::Mode mode);
};

#endif // IQOFDICTEDITOR_H
