#ifndef IQOFDICTMODEL_H
#define IQOFDICTMODEL_H

#include "toolkit_gui_export.h"

#ifndef Q_MOC_RUN
#include "openfoam/openfoamdict.h"
#endif

#include <QAbstractItemModel>

#include <memory>
#include <vector>


namespace insight {
namespace OFDictTree {


/**
 * Node of an editable tree representation of OpenFOAM dictionary data.
 * Unlike OFDictData, the nodes have stable addresses and parent links,
 * as required for QModelIndex::internalPointer.
 */
struct TOOLKIT_GUI_EXPORT Node
{
    enum Kind { Dict, List, Value };

    Kind kind = Value;
    std::string key;            ///< entry name (children of dicts only)
    OFDictData::data value;     ///< scalar value: string, double, int or dimensionedData (Value nodes only)
    std::vector<std::unique_ptr<Node> > children;
    Node* parent = nullptr;

    int row() const;
    Node* child(int i) const;
    int nChildren() const;

    /**
     * replace content (kind, value, children) by that of d, keep key and parent
     */
    void assign(const OFDictData::data& d);
};


TOOLKIT_GUI_EXPORT std::unique_ptr<Node> fromData(
    const OFDictData::data& d, const std::string& key = std::string() );

TOOLKIT_GUI_EXPORT OFDictData::data toData(const Node& n);

/**
 * Convert a node of kind Dict into OFDictData::dict.
 * If the node contains duplicate keys, the later one wins.
 */
TOOLKIT_GUI_EXPORT OFDictData::dict toDict(const Node& n);

/**
 * Parse the value part of a dictionary entry, as it would appear
 * between key and ";" in a dictionary (e.g. "1", "(0 0 1)", "Gauss linear", "{ a 1; }").
 * @return false, if the text could not be parsed
 */
TOOLKIT_GUI_EXPORT bool parseValue(const std::string& text, OFDictData::data& result);

/**
 * single-line text representation of a value, which can be parsed by parseValue
 */
TOOLKIT_GUI_EXPORT std::string valueText(const OFDictData::data& d);

/**
 * Contents of a dictionary in OpenFOAM syntax (one entry per line,
 * without enclosing braces and without FoamFile header).
 * The result can be read by readOpenFOAMDict.
 */
TOOLKIT_GUI_EXPORT std::string dictText(const OFDictData::dict& d);


} // namespace OFDictTree
} // namespace insight




/**
 * Editable tree model of an OpenFOAM dictionary.
 *
 * Column 0: entry name (list items are shown as [i]), column 1: value.
 * Names of dict entries can be changed, values of scalar entries and lists
 * can be edited as text in OpenFOAM syntax (parsed with the OpenFOAM dict parser).
 */
class TOOLKIT_GUI_EXPORT IQOFDictModel
    : public QAbstractItemModel
{
    Q_OBJECT

    std::unique_ptr<insight::OFDictTree::Node> root_;

    insight::OFDictTree::Node* node(const QModelIndex& index) const;
    QModelIndex indexOf(insight::OFDictTree::Node* n, int column=0) const;

    /**
     * replace content of node n (at index idx) by d, updating the child rows
     */
    void replaceContent(const QModelIndex& idx, const insight::OFDictData::data& d);

public:
    IQOFDictModel(const insight::OFDictData::dict& d, QObject* parent = nullptr);

    QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;

    insight::OFDictData::dict dict() const;

    /**
     * replace the complete contents
     */
    void setDict(const insight::OFDictData::dict& d);

    bool isDict(const QModelIndex& index) const;   ///< invalid index (root) is a dict
    bool isList(const QModelIndex& index) const;

    /**
     * Add an entry to the dict or list at containerIndex.
     * The key is ignored for lists.
     * @return index of the new entry, invalid if the key exists already
     */
    QModelIndex addEntry(
        const QModelIndex& containerIndex,
        const QString& key,
        const insight::OFDictData::data& value );

    void removeEntry(const QModelIndex& index);

Q_SIGNALS:
    void dictChanged();
    void editError(const QString& message);
};


#endif // IQOFDICTMODEL_H
