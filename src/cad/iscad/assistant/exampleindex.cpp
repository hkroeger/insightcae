#include "exampleindex.h"

#include <cmath>
#include <algorithm>

#include <QRegularExpression>
#include <QSet>

namespace insight {
namespace assistant {


namespace {

const QSet<QString>& stopWords()
{
    static const QSet<QString> w{
        // English
        "the", "and", "for", "with", "into", "from", "that", "this", "which", "are", "has", "have",
        "its", "all", "one", "two", "three", "four", "five", "six", "each", "add", "make", "create",
        "model", "part", "please", "should", "would", "can", "use", "using", "then", "also", "new",
        "given", "mm", "about", "has", "set", "change", "modify",
        // German
        "der", "die", "das", "und", "mit", "ein", "eine", "einen", "einem", "einer", "von", "für",
        "auf", "aus", "den", "dem", "des", "ist", "sind", "bitte", "erstelle", "erzeuge", "füge",
        "hinzu", "mache", "soll", "sollen", "wird", "werden", "zum", "zur", "beim", "bei", "als"
    };
    return w;
}

/**
 * crude stemming: plural endings (holes -> hole, boxes -> box, Bohrungen -> bohrung)
 */
QString stem(QString t)
{
    if (t.size()>5 && t.endsWith("ungen")) t.chop(2);
    else if (t.size()>4 && (t.endsWith("xes") || t.endsWith("ches") || t.endsWith("shes"))) t.chop(2);
    else if (t.size()>3 && t.endsWith("s") && !t.endsWith("ss")) t.chop(1);
    return t;
}

}


QStringList ExampleIndex::terms(const QString& text)
{
    static const QRegularExpression reSplit("[^\\p{L}\\p{N}]+",
        QRegularExpression::UseUnicodePropertiesOption);
    QStringList r;
    for (const auto& w: text.toLower().split(reSplit, Qt::SkipEmptyParts))
    {
        if (w.size()<3 || stopWords().contains(w))
            continue;
        bool numeric=true;
        for (const auto& c: w)
            if (!c.isDigit()) numeric=false;
        if (numeric)
            continue;
        r<<stem(w);
    }
    return r;
}


bool ExampleIndex::addExample(const QString& name, const QString& script)
{
    static const QRegularExpression
        reDescription("^#\\s*Example:\\s*(.*)$", QRegularExpression::MultilineOption),
        reKeywords("^#\\s*Keywords:\\s*(.*)$", QRegularExpression::MultilineOption),
        reCommand("\\b([A-Z][A-Za-z0-9_]+)\\s*\\(");

    auto md=reDescription.match(script);
    if (!md.hasMatch())
        return false;

    ExampleScript e;
    e.name=name;
    e.description=md.captured(1).trimmed();
    e.script=script;
    auto mk=reKeywords.match(script);
    if (mk.hasMatch())
        for (const auto& k: mk.captured(1).split(',', Qt::SkipEmptyParts))
            e.keywords<<k.trimmed();
    auto it=reCommand.globalMatch(script);
    while (it.hasNext())
    {
        QString c=it.next().captured(1);
        if (!e.commands.contains(c))
            e.commands<<c;
    }

    // weighted terms: keywords are the most specific, then the description, then the commands
    Doc d;
    auto add=[&d](const QStringList& ts, double w)
    {
        for (const auto& t: ts)
        {
            d.tf[t]+=w;
            d.length+=w;
        }
    };
    add(terms(e.keywords.join(' ')), 3.);
    add(terms(e.description), 2.);
    add(terms(e.commands.join(' ')), 1.);

    for (auto t=d.tf.begin(); t!=d.tf.end(); ++t)
        df_[t.key()]++;

    examples_.append(e);
    docs_.append(d);
    return true;
}


QList<ExampleIndex::Match> ExampleIndex::find(
    const QString& request, int n, double minScore, double relativeMin) const
{
    QList<Match> r;
    if (examples_.isEmpty() || n<=0)
        return r;

    double avgLen=0;
    for (const auto& d: docs_)
        avgLen+=d.length;
    avgLen/=docs_.size();

    const double k1=1.2, b=0.75;
    const double N=docs_.size();
    QStringList q=terms(request);
    q.removeDuplicates();

    for (int i=0; i<docs_.size(); ++i)
    {
        const auto& d=docs_[i];
        double s=0;
        for (const auto& t: q)
        {
            auto tf=d.tf.value(t, 0.);
            if (tf<=0)
                continue;
            double idf=std::log(1.+(N-df_.value(t)+0.5)/(df_.value(t)+0.5));
            s+=idf*tf*(k1+1.)/(tf+k1*(1.-b+b*d.length/avgLen));
        }
        if (s>0)
            r.append({i, s});
    }

    std::sort(r.begin(), r.end(), [](const Match& a, const Match& b) { return a.score>b.score; });
    if (r.isEmpty())
        return r;

    double best=r.first().score;
    QList<Match> sel;
    for (const auto& m: r)
    {
        if (sel.size()>=n || m.score<minScore || m.score<relativeMin*best)
            break;
        sel.append(m);
    }
    return sel;
}


QString ExampleIndex::formatted(const QList<Match>& matches) const
{
    if (matches.isEmpty())
        return QString();
    QString s="[Examples from the ISCAD example library with similar content. Use them for the syntax "
              "and the modeling approach; adapt names, dimensions and positions to the request:]\n";
    for (const auto& m: matches)
    {
        const auto& e=examples_[m.index];
        s+=QString("\n--- %1 (%2)\n```\n%3\n```\n").arg(e.name, e.description, e.script.trimmed());
    }
    return s;
}


} // namespace assistant
} // namespace insight
