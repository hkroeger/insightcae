#ifndef IQHIERARCHICALDATAMODEL_H
#define IQHIERARCHICALDATAMODEL_H

#include "toolkit_gui_export.h"
#include "base/hierarchicalelement.h"

#include "base/hierarchicaldataeditsession.h"
#include <QPointer>
#include <QAction>

#include <QObject>
#include <QAbstractItemModel>

#include <QMenu>
#include <QAbstractItemDelegate>
#include <QVBoxLayout>
#include <QStyledItemDelegate>



class IQCADModel3DViewer;
class IQHierarchicalDataElement;
class IQHierarchicalDataModel;

/**
 * @brief The ParameterErrorState class
 * only kept for the severity enum.
 * Error marks are managed by insight::HierarchicalDataEditSession.
 */
struct TOOLKIT_GUI_EXPORT ParameterErrorState
{
    enum Severity
    {
        Yellow, Red
    };
};



/**
 * @brief The IQHierarchicalDataModel class
 * Qt item model adapter of an insight::HierarchicalDataEditSession.
 * Editing lock, bulk updates, undo/redo, check states and error marks
 * are managed by the (Qt-free) session.
 */
class IQHierarchicalDataModel
: public QAbstractItemModel
{
    Q_OBJECT

public:
    static const int
        labelCol=0,
        valueCol=1,
        stringPathCol=2,
        iqParamCol=3;

    typedef insight::HierarchicalDataEditSession::EditingDisabler EditingDisabler;
    typedef insight::HierarchicalDataEditSession::BulkUpdateGuard BulkUpdateGuard;
    typedef insight::HierarchicalDataEditSession::UndoRecordingBlocker UndoRecordingBlocker;

private:
    friend class IQHierarchicalDataElement;

    std::unique_ptr<insight::HierarchicalDataEditSession> session_;
    std::vector<boost::signals2::scoped_connection> sessionConnections_;

    mutable std::key_observer_map<IQHierarchicalDataElement, int>
        wrappers_;

    IQHierarchicalDataElement* findWrapper(
        const insight::hierarchicalData::Element& e) const;

    int countDisplayedChildren(const QModelIndex& index) const;

    // undo/redo actions of the GUI
    QPointer<QAction> undoAction_, redoAction_;
    QString initialUndoActionText_, initialRedoActionText_;
    void updateUndoRedoActions();

    void notifyErrorMarkChange(const std::string& path);

    void connectSession();

public:
    bool editingIsEnabled() const;

    insight::HierarchicalDataEditSession& session();
    const insight::HierarchicalDataEditSession& session() const;

    /**
     * @brief addUndoAction
     * connect an action, which triggers undo
     * (its text and enabled state are updated with the undo stack)
     */
    void addUndoAction(QAction* act);
    void addRedoAction(QAction* act);
    void undo();
    void redo();

protected:
    void setCheckState(const QModelIndex &idx, bool checked);

    /**
     * @brief IQHierarchicalDataModel
     * adapter for a ready-made session (e.g. of a derived session class)
     */
    IQHierarchicalDataModel(
        std::unique_ptr<insight::HierarchicalDataEditSession>&& session,
        QObject *parent );

protected Q_SLOTS:
    void handleDataChangeForUndo(
        const QModelIndex &topLeft,
        const QModelIndex &bottomRight,
        const QVector<int> &roles = QVector<int>() );

public:
    std::shared_ptr<UndoRecordingBlocker> blockUndoRecording();

    static insight::hierarchicalData::Element* elementOfIndex(const QModelIndex& idx);

    /**
     * @brief sourceIndex
     * views might show the model through (a chain of) proxy models.
     * Map a view index (column 0) down to the underlying model.
     */
    static QModelIndex sourceIndex(const QModelIndex& index);

    /**
     * @brief wrapperFromIndex
     * the wrapper of the element at a view index.
     * Works also through proxy models, which don't map the hidden columns.
     * @return
     * null, if the index is invalid or does not belong to an IQHierarchicalDataModel
     */
    static IQHierarchicalDataElement* wrapperFromIndex(const QModelIndex& index);
    IQHierarchicalDataElement* iqElementOfIndex(const QModelIndex& idx);
    const IQHierarchicalDataElement* iqElementOfIndex(const QModelIndex& idx) const;

    QModelIndex indexOfElement(const insight::hierarchicalData::Element& e, int col) const;
    QModelIndex indexOfPath(const std::string& pp, int col) const;

    void resetData(
        std::unique_ptr<insight::hierarchicalData::Element>&& data );

    void resetValue(
        const insight::hierarchicalData::Element& data );

    IQHierarchicalDataModel(
        std::unique_ptr<insight::hierarchicalData::Element>&& data,
        QObject *parent = nullptr,
        bool selectableElements=false,
        bool editingIsDisabled=false
    );

    int	columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    int	rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex	index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex	parent(const QModelIndex &index) const override;

    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;

    std::shared_ptr<EditingDisabler> disableEditing();

    std::shared_ptr<BulkUpdateGuard> beginBulkUpdate();
    bool isBulkUpdateInProgress() const;

    /**
   * @brief notifyParameterChange
   * update parameter and redecorate all children, if necessary
   * @param path
   * path (slash separated) to changed parameter
   */
    void notifyElementChange(const insight::hierarchicalData::Element& e);

    /**
   * @brief notifyParameterChange
   * update parameter and redecorate all children, if necessary
   * @param index
   */
    void notifyElementChange(const QModelIndex &index);

    /**
     * @brief notifyElementAppearanceChange
     * trigger repaint of an element, whose value did not change
     * but whose appearance (e.g. font) might have.
     * Does not record an undo state.
     */
    void notifyElementAppearanceChange(const insight::hierarchicalData::Element& e);

    /**
     * @brief invalidateCachedStates
     * discard cached display states of all wrappers and repaint them
     */
    void invalidateCachedStates();

    const insight::hierarchicalData::Element& getHierarchicalData() const;
    bool hasData() const;

    void issueEphemeralError(
        const std::string& parameterPath,
        const QString& explanation,
        ParameterErrorState::Severity s =
            ParameterErrorState::Severity::Yellow );

Q_SIGNALS:
    void bulkUpdateFinished();
};







#endif // IQHIERARCHICALDATAMODEL_H
