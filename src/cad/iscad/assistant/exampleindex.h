#ifndef INSIGHT_ASSISTANT_EXAMPLEINDEX_H
#define INSIGHT_ASSISTANT_EXAMPLEINDEX_H

#include <QString>
#include <QStringList>
#include <QList>
#include <QMap>

namespace insight {
namespace assistant {


/**
 * a commented example script of the example library
 */
struct ExampleScript
{
    QString name;          ///< file name
    QString description;   ///< from the header line "# Example: ..."
    QStringList keywords;  ///< from the header line "# Keywords: a, b, ..."
    QStringList commands;  ///< feature commands used in the script
    QString script;
};


/**
 * finds the examples, which fit a request best (keyword based ranking, BM25).
 * Weak models copy the syntax of a similar example much more reliably,
 * than they apply the language reference.
 */
class ExampleIndex
{
    struct Doc
    {
        QMap<QString, double> tf; // weighted term frequencies
        double length = 0;
    };
    QList<ExampleScript> examples_;
    QList<Doc> docs_;
    QMap<QString, int> df_;

public:
    /**
     * add an example script. The header lines "# Example:" and "# Keywords:" are evaluated.
     * Returns false (and adds nothing), if there is no "# Example:" line.
     */
    bool addExample(const QString& name, const QString& script);

    inline const QList<ExampleScript>& examples() const { return examples_; }
    inline bool isEmpty() const { return examples_.isEmpty(); }

    struct Match
    {
        int index;    ///< into examples()
        double score;
    };

    /**
     * the best examples for a request (at most n), best first.
     * Only examples with a score of at least minScore and at least
     * relativeMin times the best score are returned.
     */
    QList<Match> find(const QString& request, int n,
                      double minScore = 1.0, double relativeMin = 0.5) const;

    /**
     * the examples as text block for a request (empty, if none fits)
     */
    QString formatted(const QList<Match>& matches) const;

    /**
     * lower case word stems without stop words (English and German)
     */
    static QStringList terms(const QString& text);
};


} // namespace assistant
} // namespace insight

#endif // INSIGHT_ASSISTANT_EXAMPLEINDEX_H
