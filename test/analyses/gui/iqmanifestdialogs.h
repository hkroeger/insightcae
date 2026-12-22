#ifndef IQMANIFESTDIALOGS_H
#define IQMANIFESTDIALOGS_H

#include "manifestsession.h"

#include <QDialog>

class QComboBox;
class QLineEdit;
class QListWidget;
class QCheckBox;
class QLabel;
class QTableWidget;
class QStackedWidget;

namespace insight {
namespace featuremanifest {


/**
 * classification of one feature or parameter:
 * feature / value / ignore / no line
 */
class IQFeatureEntryDialog : public QDialog
{
    Q_OBJECT

public:
    enum Mode { AsFeature, AsValue, AsIgnore, NoLine };

private:
    const FeatureRow& row_;
    std::string manifestFile_;

    QComboBox* mode_;
    QStackedWidget* pages_;
    // feature page
    QListWidget* values_;
    QLineEdit* addValue_;
    QCheckBox* open_;
    QLineEdit* restrict_;
    QComboBox* scope_;
    QLineEdit* reason_;
    // value page
    QLineEdit* leafValues_;
    QComboBox* leafScope_;
    // ignore page
    QLineEdit* pattern_;
    QLineEdit* ignoreReason_;

    QLabel* hint_;

    void updateState();

public:
    IQFeatureEntryDialog(const FeatureRow& row, Mode initialMode, QWidget* parent=nullptr);

    Mode mode() const;
    /**
     * the directive (feature, value or ignore line); empty for NoLine
     */
    std::string directive() const;
    std::string ignorePattern() const;

    void accept() override;
};


/**
 * exclude, interact or regression rule
 */
class IQRuleDialog : public QDialog
{
    Q_OBJECT

    Rule::Kind kind_;
    std::map<std::string, std::vector<std::string> > entryValues_; // classified path -> listed values

    QLineEdit* label_ = nullptr;
    QTableWidget* conditions_ = nullptr;
    QListWidget* paths_ = nullptr;

    void addConditionRow(const std::string& path, const std::string& values);

public:
    IQRuleDialog(Rule::Kind kind, const EffectiveManifest& em, const Rule* existing, QWidget* parent=nullptr);

    Rule rule() const;
    void accept() override;
};


/**
 * creation of a manifest skeleton ("generate")
 */
class IQNewManifestDialog : public QDialog
{
    Q_OBJECT

    ManifestContext& ctx_;
    QComboBox* analysis_;
    QLabel* library_;
    QListWidget* inherits_;
    QLineEdit* file_;
    bool fileEdited_ = false;

    void analysisChanged();

public:
    IQNewManifestDialog(ManifestContext& ctx, const std::string& analysis, QWidget* parent=nullptr);

    std::string analysis() const;
    std::string library() const;
    std::vector<std::string> inherits() const;
    boost::filesystem::path file() const;

    void accept() override;
};


/**
 * text of one directive line, checked by the parser before accepting
 */
class IQDirectiveDialog : public QDialog
{
    Q_OBJECT

    QLineEdit* text_;
    boost::filesystem::path manifestFile_;

public:
    IQDirectiveDialog(
        const QString& title,
        const std::string& text,
        const boost::filesystem::path& manifestFile,
        const QString& help,
        QWidget* parent=nullptr );

    std::string directive() const;
    void accept() override;
};


} // namespace featuremanifest
} // namespace insight

#endif // IQMANIFESTDIALOGS_H
