#ifndef IQREFERENCERESULTSETSDIALOG_H
#define IQREFERENCERESULTSETSDIALOG_H

#include "toolkit_gui_export.h"

#include <QDialog>

#include "iqresultsetdisplayerwidget.h"

class QLineEdit;
class QTableWidget;
class QPushButton;


/**
 * @brief The IQReferenceResultSetsDialog class
 * edits the list of reference result sets (file and label),
 * which are compared to the current results, and the label of the current results.
 */
class TOOLKIT_GUI_EXPORT IQReferenceResultSetsDialog
    : public QDialog
{
    Q_OBJECT

    ReferenceResultSetList refs_;

    QLineEdit *currentLabel_;
    QTableWidget *table_;
    QPushButton *btnRemove_, *btnUp_, *btnDown_, *btnClear_;

    enum Column { LabelCol=0, FileCol, StatusCol };

    void fillTable();
    void readLabelsFromTable();
    void updateButtons();
    void moveCurrent(int delta);

public:
    IQReferenceResultSetsDialog(
        const ReferenceResultSetList& refs,
        const QString& currentResultsLabel,
        QWidget* parent = nullptr );

    /**
     * add result set files (loads them and assigns default labels)
     */
    void addFiles(const QStringList& files);

    ReferenceResultSetList referenceResults() const;
    QString currentResultsLabel() const;

public Q_SLOTS:
    void onAdd();
    void onRemove();
    void onClear();
};

#endif // IQREFERENCERESULTSETSDIALOG_H
