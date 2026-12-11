#ifndef INSIGHT_RESULTSETCOMPARISON_H
#define INSIGHT_RESULTSETCOMPARISON_H

#include "toolkit_export.h"

#include <memory>
#include <string>
#include <vector>

namespace insight {

namespace hierarchicalData { class Element; }

/**
 * @brief The ComparisonNode struct
 * node of the unified table of contents of several result sets.
 * Elements with the same name at the same position in the hierarchy
 * are merged into one node.
 */
struct TOOLKIT_EXPORT ComparisonNode
{
    std::string name;

    /**
     * slash-separated path of the element below the result set root
     * (empty for the root node)
     */
    std::string path;

    /**
     * per compared set: the element or nullptr, if not present in that set
     */
    std::vector<const hierarchicalData::Element*> elements;

    std::vector<std::unique_ptr<ComparisonNode> > children;
    ComparisonNode* parent = nullptr;

    bool presentIn(size_t i) const;
    size_t nPresent() const;

    /**
     * first present element (never null for nodes created by buildComparisonTree)
     */
    const hierarchicalData::Element* firstPresent() const;

    int indexInParent() const;
};


/**
 * @brief buildComparisonTree
 * creates the unified table of contents of the given roots.
 * The children of each root are taken in their display order (by order(), stable).
 * Children present only in later sets are inserted after the last
 * sibling which was matched before them, so that the report order is kept.
 * @param roots
 * the elements to merge (usually the result sets). Null entries are allowed (absent set).
 */
TOOLKIT_EXPORT std::unique_ptr<ComparisonNode> buildComparisonTree(
    const std::vector<const hierarchicalData::Element*>& roots );


/**
 * @brief distinguishingLabels
 * short labels for a list of file paths: the file stems, extended by
 * parent directories until all labels are unique.
 */
TOOLKIT_EXPORT std::vector<std::string> distinguishingLabels(
    const std::vector<std::string>& filePaths );

} // namespace insight

#endif // INSIGHT_RESULTSETCOMPARISON_H
