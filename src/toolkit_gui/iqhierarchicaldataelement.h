#ifndef IQHIERARCHICALDATAELEMENT_H
#define IQHIERARCHICALDATAELEMENT_H

#include "base/hierarchicalelement.h"
#include "base/objectwithboostsignalconnections.h"
#include "iqhierarchicaldatamodel.h"


class TOOLKIT_GUI_EXPORT IQHierarchicalDataElement
    : public QObject,
      public std::observer_ptr<insight::hierarchicalData::Element>,
      public insight::ObjectWithBoostSignalConnections
{
    Q_OBJECT

protected:
    void invalidate() override;

public:
    declareFactoryTable
        (
            IQHierarchicalDataElement,
            LIST(
                QObject* parent,
                IQHierarchicalDataModel* model,
                insight::hierarchicalData::Element* element ),
            LIST(
                parent,
                model,
                element )
            );

    declareStaticFunctionTableWithArgs
        (
            createIQHierarchicalDataElementGridViewDelegate,
            QAbstractItemDelegate*,
            LIST(QWidget *),
            LIST(QWidget *parent)
            );


    static IQHierarchicalDataElement* create(
        QObject* parent,
        IQHierarchicalDataModel* model,
        insight::hierarchicalData::Element* e );

    virtual IQHierarchicalDataElement* createForChild(
        IQHierarchicalDataModel* model,
        insight::hierarchicalData::Element *ce );


private:
    IQHierarchicalDataModel *model_;


public:
    declareType("IQHierarchicalDataElement");

    IQHierarchicalDataElement
        (
            QObject* parent,
            IQHierarchicalDataModel* hdmodel,
            insight::hierarchicalData::Element* element
            );

    virtual ~IQHierarchicalDataElement();

    virtual void removeFromViews(bool deleteLater=true);

    /**
     * @brief visibleParent
     * return element, which is displayed one hierarchy level above.
     * might not be the elements actual parent element
     * @return
     */
    IQHierarchicalDataElement* visibleParent() const;

    /**
     * @brief parentParameter
     * the elements actual parent
     * @return
     */
    IQHierarchicalDataElement* parentElement() const;

    QList<IQHierarchicalDataElement*> children() const;

    // in separate function for beeing able to call
    // virtual functions
    virtual void connectSignals();


    IQHierarchicalDataModel *model() const;

    QString name() const;

    virtual QVariant value() const;

    virtual bool canSetValue() const;
    /**
   * @brief setValue
   * @param value
   * @return
   * true, if value could be successfully interpreted
   */
    virtual bool setValue(QVariant value);

    Qt::CheckState isChecked() const;
    void setChecked( Qt::CheckState cs );

    /**
     * appearance, default: mapped from the display hints of the session
     */
    virtual QVariant backgroundColor() const;
    virtual QVariant textColor() const;
    virtual QVariant textFont() const;

    /**
     * @brief resetCachedState
     * discard any cached display state of the wrapper,
     * which depends on the element value or on external data
     * (the modification state is cached by the session)
     */
    virtual void resetCachedState();

    /**
     * @brief populateContextMenu
     * default: the element actions of the session
     * (overrides should call the base implementation)
     */
    virtual void populateContextMenu(
        QMenu* m,
        IQCADModel3DViewer *viewer );

    /**
     * @brief executeAction
     * acquire the input of the action (file dialog, input dialog)
     * and execute it
     */
    static void executeAction(
        QWidget* parent,
        const insight::ElementAction& action );

    /**
     * add the session's actions for this element,
     * which shall appear in context menus
     */
    void addActionsToMenu(QMenu* m);

    /**
     * add buttons for the session's actions for this element,
     * which shall appear in the edit controls
     */
    void addActionButtons(
        QVBoxLayout* layout,
        QWidget* editControlsContainer );

    virtual QVBoxLayout* populateEditControls(
        QWidget* editControlsContainer,
        IQCADModel3DViewer *viewer );

    /**
     * @brief activate
     * default action of the element, invoked on double click in views.
     * @return
     * true, if an action was performed. Then the view's default
     * double click behaviour (expand/collapse, inline editing) is suppressed.
     */
    virtual bool activate(IQCADModel3DViewer *viewer);


    static QAbstractItemDelegate* createIQParameterGridViewDelegate(QWidget *parent);

    void checkEnabledOrDisabled();

    template<class E>
    E& elementAs()
    {
        return dynamic_cast<E&>(*get());
    }

    template<class E>
    const E& elementAs() const
    {
        return dynamic_cast<const E&>(*get());
    }

Q_SIGNALS:
    void setControlsEnabled(bool isEnabled);
};




template<class E>
class IQSpecializedHierarchicalDataElement
    : public IQHierarchicalDataElement
{
public:
    using IQHierarchicalDataElement::IQHierarchicalDataElement;

    const E& element() const
    {
        return elementAs<const E&>(*get());
    }

    E& elementRef()
    {
        return elementAs<E&>(*get());
    }
};





class IQHierarchicalDataGridViewDelegateEditorWidget
    : public QObject
{
    QPersistentModelIndex index_;
    QAbstractItemDelegate* delegate_;

public:
    declareStaticFunctionTableWithArgs(
        createDelegate,
        QAbstractItemDelegate*,
        LIST( QObject* ),
        LIST( QObject* parent )
        );

public:
    IQHierarchicalDataGridViewDelegateEditorWidget(
        QObject* parent,
        const IQHierarchicalDataElement& element,
        const QModelIndex& index );

    inline const QAbstractItemDelegate* delegate() const { return delegate_; }
    inline QAbstractItemDelegate* delegate() { return delegate_; }
    inline QModelIndex index() const { return index_; }
};




class IQHierarchicalDataGridViewSelectorDelegate
    : public QStyledItemDelegate
{

    const IQHierarchicalDataGridViewDelegateEditorWidget* delegateWidgetForIndex(
        const QModelIndex& idx ) const;

    inline IQHierarchicalDataGridViewDelegateEditorWidget* delegateWidgetForIndex(
        const QModelIndex& idx )
    {
        return const_cast<IQHierarchicalDataGridViewDelegateEditorWidget*>(
            const_cast<const IQHierarchicalDataGridViewSelectorDelegate*>(this)
                ->delegateWidgetForIndex(idx) );
    }

public:
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void destroyEditor(QWidget *editor, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index) override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void setEditorData(QWidget *editor, const QModelIndex &index) const override;
    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const  override;
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};



#endif // IQHIERARCHICALDATAELEMENT_H
