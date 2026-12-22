#ifndef IQSIMPLEDIMENSIONEDPARAMETER_H
#define IQSIMPLEDIMENSIONEDPARAMETER_H

#include "toolkit_gui_export.h"

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QDoubleValidator>
#include <QSignalBlocker>

#include <memory>

#include <iqparameter.h>
#include "qtextensions.h"
#include "base/parameters/simpledimensionedparameter.h"
#include "base/unitalternatives.h"


/**
 * @brief Editor for SimpleDimensionedParameter instantiations.
 * The value is entered in a line edit; the unit, in which it is
 * given, is selected from a combo box next to it. The list of
 * units is determined from the dimension of the parameter
 * (see insight::alternativeUnits).
 */
template<class P>
class IQSimpleDimensionedParameter
    : public IQSpecializedParameter<P>
{
public:
    declareType(P::typeName_());

    IQSimpleDimensionedParameter
    (
        QObject* parent,
        IQHierarchicalDataModel* hdmodel,
        insight::hierarchicalData::Element* element
    )
        : IQSpecializedParameter<P>(parent, hdmodel, element)
    {}

    QVBoxLayout* populateEditControls(
            QWidget* editControlsContainer,
            IQCADModel3DViewer *viewer ) override
    {
        auto& p = this->parameterRef();

        auto layout = IQParameter::populateEditControls(editControlsContainer, viewer);

        auto units = insight::alternativeUnits<typename P::unit_type>();

        // index of the parameter's preferred unit in the list of alternatives
        auto preferredUnitIndex = [this, units]()
        {
            const auto& pu = this->parameter().preferredUnit();
            for (int i=0; i<int(units.size()); ++i)
            {
                if (units[i].label==pu) return i;
            }
            return 0;
        };

        QHBoxLayout *layout2=new QHBoxLayout;
        QLabel *promptLabel = new QLabel("Value:", editControlsContainer);
        layout2->addWidget(promptLabel);

        auto lineEdit=new QLineEdit(editControlsContainer);
        lineEdit->setValidator(new QDoubleValidator(lineEdit));
        layout2->addWidget(lineEdit);

        auto unitSelector=new QComboBox(editControlsContainer);
        for (const auto& u: units)
        {
            unitSelector->addItem(QString::fromStdString(u.label), u.factor);
        }
        unitSelector->setCurrentIndex(preferredUnitIndex());
        layout2->addWidget(unitSelector);

        layout->addLayout(layout2);

        QPushButton* apply=new QPushButton("&Apply", editControlsContainer);
        layout->addWidget(apply);

        auto currentFactor = [unitSelector]()
        {
            return unitSelector->currentData().toDouble();
        };

        auto displayValue = [this, lineEdit, currentFactor]()
        {
            QSignalBlocker sb(lineEdit);
            lineEdit->setText(QString::number(
                this->parameter().getInDefaultUnit() / currentFactor() ));
        };

        displayValue();

        // shared editor state
        struct State
        {
            int lastUnitIndex = 0; // unit, in which the line edit content is given
            bool changingUnit = false; // suppress refresh while storing the unit
        };
        auto state = std::make_shared<State>();
        state->lastUnitIndex = unitSelector->currentIndex();

        // convert the currently entered (possibly not yet applied)
        // number into the newly selected unit and store the
        // selection as preferred unit in the parameter
        QObject::connect(
            unitSelector, QOverload<int>::of(&QComboBox::currentIndexChanged),
            lineEdit,
            [this, lineEdit, unitSelector, units, state](int newIndex)
            {
                if (newIndex<0) return;
                double oldFactor = unitSelector->itemData(state->lastUnitIndex).toDouble();
                double newFactor = unitSelector->itemData(newIndex).toDouble();
                bool ok=false;
                double v = lineEdit->text().toDouble(&ok);
                if (ok)
                {
                    lineEdit->setText(QString::number(v*oldFactor/newFactor));
                }
                state->lastUnitIndex = newIndex;

                state->changingUnit=true;
                this->parameterRef().setPreferredUnit(units[newIndex].label);
                state->changingUnit=false;
            }
            );

        auto applyFunction = [this, lineEdit, currentFactor]()
        {
            this->parameterRef().setInDefaultUnit(
                lineEdit->text().toDouble() * currentFactor() );
        };

        QObject::connect(lineEdit, &QLineEdit::returnPressed, applyFunction);
        QObject::connect(apply, &QPushButton::pressed, applyFunction);

        // handle external value change
        ::disconnectAtEOL(
            layout,
            p.valueChanged.connect(
                [displayValue, unitSelector, preferredUnitIndex, state]()
                {
                    DBG_SLOT(valueChanged);
                    if (state->changingUnit) return;

                    // preferred unit may have been changed externally
                    int pui = preferredUnitIndex();
                    if (pui!=unitSelector->currentIndex())
                    {
                        QSignalBlocker sb(unitSelector);
                        unitSelector->setCurrentIndex(pui);
                        state->lastUnitIndex = pui;
                    }
                    displayValue();
                }
                )
            );

        return layout;
    }
};


#endif // IQSIMPLEDIMENSIONEDPARAMETER_H
