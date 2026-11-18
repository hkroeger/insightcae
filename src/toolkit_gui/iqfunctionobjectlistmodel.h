#ifndef IQFUNCTIONOBJECTLISTMODEL_H
#define IQFUNCTIONOBJECTLISTMODEL_H

#include "toolkit_gui_export.h"

#ifndef Q_MOC_RUN
#include "openfoam/openfoamdict.h"
#endif

#include <QAbstractListModel>
#include <QPointer>

#include <memory>
#include <vector>

namespace insight { class OpenFOAMCase; }

class IQOFDictModel;
class IQParameterSetModel;


/**
 * List of the function objects in a controlDict.
 *
 * There are two kinds of rows:
 *  - function objects, which are present in the "functions" subdict.
 *    Their dictionary can be edited through dictModel().
 *  - pending generators: an InsightCAE function object wrapper (subclass of insight::functionObject)
 *    with its parameter set. generate() adds the function object to the controlDict,
 *    after which the row is an ordinary function object row.
 *
 * Entries of the controlDict other than "functions" (and "libs", which is extended
 * by generated function objects) are not touched.
 */
class TOOLKIT_GUI_EXPORT IQFunctionObjectListModel
    : public QAbstractListModel
{
    Q_OBJECT

    insight::OFDictData::dict controlDict_;
    insight::OpenFOAMCase& cm_;

    struct Row
    {
        std::string name;                   ///< key in "functions" (function object rows)
        std::string wrapperType;            ///< wrapper type name (generator rows)
        IQParameterSetModel* parameters = nullptr; ///< generator rows only
        QPointer<IQOFDictModel> dictModel;  ///< function object rows, created on demand

        bool isGenerator() const { return !wrapperType.empty(); }
    };

    std::vector<std::unique_ptr<Row> > rows_;

    insight::OFDictData::dict& functions();
    std::string generatorName(const Row& r) const;
    std::string uniqueName(const std::string& base) const;
    bool nameExists(const std::string& name) const;

public:
    IQFunctionObjectListModel(
        const insight::OFDictData::dict& controlDict,
        insight::OpenFOAMCase& cm,
        QObject* parent = nullptr );
    ~IQFunctionObjectListModel();

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;

    /**
     * the wrapper types, which can be added as generators
     */
    static std::vector<std::string> availableWrapperTypes();

    bool isGenerator(const QModelIndex& index) const;
    bool hasPendingGenerators() const;

    /**
     * add a generator for the given wrapper type
     * @return index of the new row
     */
    QModelIndex addGenerator(const std::string& wrapperType);

    /**
     * generate the function object of a generator row
     * and add it to the controlDict. Throws on error (e.g. name clash).
     */
    void generate(const QModelIndex& index);
    void generateAll();

    void remove(const QModelIndex& index);

    /**
     * parameter set model of a generator row (null for other rows)
     */
    IQParameterSetModel* parameterSetModel(const QModelIndex& index) const;

    /**
     * dictionary model of a function object row (null for generator rows).
     * Changes are written back into the controlDict.
     * If the function object entry is not a dictionary, null is returned.
     */
    IQOFDictModel* dictModel(const QModelIndex& index);

    std::string wrapperType(const QModelIndex& index) const;

    const insight::OFDictData::dict& controlDict() const;

Q_SIGNALS:
    /**
     * emitted, when a generator row became a function object row
     */
    void generated(const QModelIndex& index);
    void controlDictChanged();
};

#endif // IQFUNCTIONOBJECTLISTMODEL_H
