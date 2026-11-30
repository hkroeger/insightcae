#ifndef QWIDGETTOINPUTRECEIVERADAPTER_H
#define QWIDGETTOINPUTRECEIVERADAPTER_H

#include "navigationmanager.h"
#include "inventornavigationmanager.h"

#include <QApplication>


template<class Viewer, class Widget>
class QWidgetToInputReceiverAdapter
    : public Widget,
      public ViewWidgetActionHost<Viewer>
{

protected:
    typename NavigationManager<Viewer>::Ptr navigationManager_;
    mutable boost::optional<Qt::MouseButtons> currentDrag_;
    mutable Qt::MouseButtons lastButtonState_;
    bool doubleClickAppeared_;
    // position of the last button press; a move with pressed buttons is only
    // turned into a drag once it exceeds QApplication::startDragDistance().
    // Qt6 reports sub-pixel motion, so without this threshold the slightest
    // jitter during a click starts a drag and the click is never delivered.
    boost::optional<QPoint> pressPosition_;

public:
    QWidgetToInputReceiverAdapter(Viewer& v, QWidget *parent)
        : Widget(parent),
        ViewWidgetActionHost<Viewer>(v, false),
        doubleClickAppeared_(false)
    {}

    virtual void resetNavigationManager(typename NavigationManager<Viewer>::Ptr&& nm)
    {
        navigationManager_.reset();
        navigationManager_=std::move(nm);
    }

    const NavigationManager<Viewer>& currentNavigationManager() const
    {
        return *navigationManager_;
    }

protected:

    /**
     * @brief isInViewArea
     * check, if an event at position p (widget coordinates) is meant for the view.
     * Unhandled events of child widgets (e.g. dock widgets) propagate to this widget
     * and should not be interpreted as view navigation.
     */
    virtual bool isInViewArea(const QPoint& /*p*/) const { return true; }

    template<class Function, typename... Args>
    void call(Function f, Args&&... args)
    {
        bool ret =
            std::bind(f, this, std::forward<Args>(args)...)();
        if (!ret && navigationManager_)
            std::bind(f, navigationManager_.get(), std::forward<Args>(args)...)();
    }


    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        insight::dbg(insight::GUIEvents)<<">>> mouse double click " << e->buttons() <<std::endl;

        Widget::mouseDoubleClickEvent(e);

        doubleClickAppeared_=true;
        call(
            &InputReceiver<Viewer>::onDoubleClick,
            e->buttons(), e->modifiers(), e->pos()
            );
    }


    void mousePressEvent(QMouseEvent* e) override
    {
        insight::dbg(insight::GUIEvents)<<">>> mouse press " << e->buttons() <<std::endl;

        Widget::mousePressEvent(e);

        lastButtonState_=e->buttons();
        if (!currentDrag_)
            pressPosition_=e->pos();
    }


    void mouseReleaseEvent(QMouseEvent* e) override
    {
        insight::dbg(insight::GUIEvents)<<">>> mouse release " << e->buttons() <<std::endl;

        Widget::mouseReleaseEvent(e);

        auto causingButton = lastButtonState_ ^ e->buttons();

        if (!doubleClickAppeared_) // ignore second mouse press/release pair after double click
        {

            if (currentDrag_)
            {
                // btn released => dragging ends
                call(
                    &InputReceiver<Viewer>::onMouseDrag,
                    causingButton, e->modifiers(), e->pos(),
                    InputReceiver<Viewer>::EventType::Final
                    );
                currentDrag_ = boost::none;
            }
            else
            {
                // mouse click
                call(
                    &InputReceiver<Viewer>::onMouseClick,
                    causingButton, e->modifiers(), e->pos() );
            }

        }

        lastButtonState_=e->buttons();
        doubleClickAppeared_=false;
        if (!e->buttons())
            pressPosition_=boost::none;
    }


    void mouseMoveEvent(QMouseEvent* e) override
    {
        Widget::mouseMoveEvent(e);

        auto btn=e->buttons();

        if (btn && !currentDrag_)
        {
            if ( pressPosition_
                && (e->pos()-*pressPosition_).manhattanLength()
                       < QApplication::startDragDistance() )
            {
                // still within click tolerance: neither drag nor plain move
                return;
            }
            // start
            call(
                &InputReceiver<Viewer>::onMouseDrag,
                btn, e->modifiers(), e->pos(),
                InputReceiver<Viewer>::EventType::Begin
                );
            currentDrag_ = btn;

        }
        else if (!btn && currentDrag_)
        {
            // stop
            call(
                &InputReceiver<Viewer>::onMouseDrag,
                btn, e->modifiers(), e->pos(),
                InputReceiver<Viewer>::EventType::Final
                );
            currentDrag_ = boost::none;
        }
        else if (!btn && !currentDrag_)
        {
            // plain move
            call(
                &InputReceiver<Viewer>::onMouseMove,
                e->pos(), e->modifiers()
                );
        }
        else // btn && currentDrag
        {
            if (btn != *currentDrag_)
            {
                // changed btn
                call(
                    &InputReceiver<Viewer>::onMouseDrag,
                    *currentDrag_, e->modifiers(), e->pos(),
                    InputReceiver<Viewer>::EventType::Final
                    );
                call(
                    &InputReceiver<Viewer>::onMouseDrag,
                    btn, e->modifiers(), e->pos(),
                    InputReceiver<Viewer>::EventType::Begin
                    );
                currentDrag_ = btn;
            }
            else
            {
                // continue with btn unchanged
                call(
                    &InputReceiver<Viewer>::onMouseDrag,
                    btn, e->modifiers(), e->pos(),
                    InputReceiver<Viewer>::EventType::Intermediate
                    );
            }
        }
    }


    void wheelEvent(QWheelEvent* e) override
    {
        insight::dbg(insight::GUIEvents)<<"wheel"<<std::endl;

        if (!isInViewArea(e->position().toPoint()))
        {
            e->accept(); // stop propagation, don't navigate
            return;
        }

        Widget::wheelEvent(e);

        call(
            &InputReceiver<Viewer>::onMouseWheel,
            e->angleDelta().x(), e->angleDelta().y()
            );
    }


    void keyPressEvent(QKeyEvent* e) override
    {
        insight::dbg(insight::GUIEvents)<<"key press"<<std::endl;

        Widget::keyPressEvent(e);

        call(
            &InputReceiver<Viewer>::onKeyPress,
            e->modifiers(), e->key()
            );
    }


    void keyReleaseEvent(QKeyEvent* e) override
    {
        insight::dbg(insight::GUIEvents)<<"key release"<<std::endl;

        Widget::keyReleaseEvent(e);

        call(
            &InputReceiver<Viewer>::onKeyRelease,
            e->modifiers(), e->key()
            );
    }

};


#endif // QWIDGETTOINPUTRECEIVERADAPTER_H
