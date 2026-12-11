#ifndef IQRESULTSETCOMPARISONMODEL_H
#define IQRESULTSETCOMPARISONMODEL_H

#include "toolkit_gui_export.h"

#include <memory>
#include <vector>

#include <QAbstractItemModel>
#include <QStringList>

#include "base/resultset.h"
#include "base/resultsetcomparison.h"

class IQHierarchicalDataElement;

namespace insight {

class IQResultSetModel;


/**
 * @brief The IQResultSetComparisonModel class
 * unified table of contents of several result sets.
 * Column 0 shows the element name, the following columns
 * the preview of the element in each result set.
 */
class TOOLKIT_GUI_EXPORT IQResultSetComparisonModel
    : public QAbstractItemModel
{
    Q_OBJECT

    // one model per result set: owns the result set and creates the element wrappers
    std::vector<IQResultSetModel*> models_;
    QStringList labels_;
    std::unique_ptr<ComparisonNode> root_;

public:
    IQResultSetComparisonModel(
        std::vector<std::unique_ptr<ResultSet> >&& results,
        const QStringList& labels,
        QObject* parent = nullptr );
    ~IQResultSetComparisonModel();

    size_t nSets() const;
    const QStringList& labels() const;
    const ResultSet& resultSet(size_t i) const;

    ComparisonNode* nodeOfIndex(const QModelIndex& idx) const;

    /**
     * the wrapper of the node's element in set i, null if not present (or not displayable)
     */
    IQHierarchicalDataElement* wrapper(const ComparisonNode& node, size_t i) const;

    QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
};


} // namespace insight

#endif // IQRESULTSETCOMPARISONMODEL_H
