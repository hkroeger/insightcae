#include "iqiscadassistantsettings.h"

#include <QSettings>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QStackedWidget>
#include <QLabel>
#include <QPushButton>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <memory>

#include "assistant/anthropicbackend.h"
#include "assistant/httpstream.h"
#include "assistant/openaicompatbackend.h"
#include "assistant/iscadassistantagent.h"
#include "iqiscadassistanthost.h"
#include "base/translations.h"


using namespace insight::assistant;


namespace {
const char* group = "assistant";
}




IQISCADAssistantSettings IQISCADAssistantSettings::load()
{
    IQISCADAssistantSettings r;
    QSettings s;
    s.beginGroup(group);
    r.provider = Provider(s.value("provider", int(Anthropic)).toInt());
    r.reference = Reference(s.value("reference", int(FullReference)).toInt());
    r.basicToolSet = s.value("basic_tool_set", false).toBool();
    r.showSystemPrompt = s.value("show_system_prompt", false).toBool();
    r.includeExamples = s.value("include_examples", true).toBool();

    AnthropicConfig ac;
    r.anthropicModel = s.value("model", ac.model).toString(); // key of phase 1
    r.anthropicEffort = s.value("effort", ac.effort).toString();
    r.anthropicApiKey = s.value("anthropic_api_key").toString();
    r.anthropicBaseUrl = s.value("anthropic_base_url").toString();

    OpenAICompatConfig oc;
    r.openaiBaseUrl = s.value("openai_base_url", oc.baseUrl.toString()).toString();
    r.openaiModel = s.value("openai_model").toString();
    r.openaiApiKey = s.value("openai_api_key").toString();
    r.openaiMaxTokens = s.value("openai_max_tokens", 0).toInt();
    r.openaiContextLength = s.value("openai_context_length", 0).toInt();
    r.openaiPriceInput = s.value("openai_price_input", 0.).toDouble();
    r.openaiPriceOutput = s.value("openai_price_output", 0.).toDouble();
    r.openaiPriceCachedInput = s.value("openai_price_cached_input", 0.).toDouble();
    r.openaiVision = s.value("openai_vision", false).toBool();
    r.openaiExtraRequest = s.value("openai_extra_request").toString();
    return r;
}


void IQISCADAssistantSettings::save() const
{
    QSettings s;
    s.beginGroup(group);
    s.setValue("provider", int(provider));
    s.setValue("reference", int(reference));
    s.setValue("basic_tool_set", basicToolSet);
    s.setValue("show_system_prompt", showSystemPrompt);
    s.setValue("include_examples", includeExamples);

    s.setValue("model", anthropicModel);
    s.setValue("effort", anthropicEffort);
    auto setOrRemove = [&s](const char* key, const QString& v)
    {
        if (v.trimmed().isEmpty()) s.remove(key); else s.setValue(key, v.trimmed());
    };
    setOrRemove("anthropic_api_key", anthropicApiKey);
    setOrRemove("anthropic_base_url", anthropicBaseUrl);

    s.setValue("openai_base_url", openaiBaseUrl);
    s.setValue("openai_model", openaiModel);
    setOrRemove("openai_api_key", openaiApiKey);
    s.setValue("openai_max_tokens", openaiMaxTokens);
    s.setValue("openai_context_length", openaiContextLength);
    s.setValue("openai_price_input", openaiPriceInput);
    s.setValue("openai_price_output", openaiPriceOutput);
    s.setValue("openai_price_cached_input", openaiPriceCachedInput);
    s.setValue("openai_vision", openaiVision);
    s.setValue("openai_extra_request", openaiExtraRequest);
}


QStringList IQISCADAssistantSettings::disabledTools() const
{
    QStringList d;
    if (basicToolSet)
        d=ISCADAssistantAgent::toolsNotIn(ISCADAssistantAgent::basicToolSet());
    if (provider==OpenAICompatible && !openaiVision && !d.contains("view_model"))
        d<<"view_model";
    return d;
}


int IQISCADAssistantSettings::numberOfExamples() const
{
    return includeExamples ? 2 : 0;
}


std::shared_ptr<const ExampleIndex> IQISCADAssistantSettings::exampleIndex() const
{
    return includeExamples ? IQISCADAssistantHost::exampleIndex() : nullptr;
}


QString IQISCADAssistantSettings::environmentApiKey() const
{
    return qEnvironmentVariable(
        provider==Anthropic ? "ANTHROPIC_API_KEY" : "OPENAI_API_KEY" );
}


LLMBackend* IQISCADAssistantSettings::createBackend() const
{
    QString envKey=environmentApiKey();

    if (provider==OpenAICompatible)
    {
        OpenAICompatConfig c;
        c.baseUrl=QUrl(openaiBaseUrl);
        c.model=openaiModel;
        c.apiKey = envKey.isEmpty() ? openaiApiKey : envKey;
        c.maxTokens=openaiMaxTokens;
        c.contextLength=openaiContextLength;
        c.priceInput=openaiPriceInput;
        c.priceOutput=openaiPriceOutput;
        c.priceCachedInput=openaiPriceCachedInput;
        auto extra=QJsonDocument::fromJson(openaiExtraRequest.toUtf8());
        if (extra.isObject())
            c.extraRequest=extra.object();
        return new OpenAICompatBackend(c);
    }
    else
    {
        AnthropicConfig c;
        c.apiKey = envKey.isEmpty() ? anthropicApiKey : envKey;
        if (!anthropicModel.isEmpty())
            c.model=anthropicModel;
        c.effort=anthropicEffort;
        if (!anthropicBaseUrl.isEmpty())
            c.baseUrl=QUrl(anthropicBaseUrl);
        return new AnthropicBackend(c);
    }
}


QString IQISCADAssistantSettings::systemPrompt() const
{
    return ISCADAssistantAgent::defaultSystemPrompt(
        IQISCADAssistantHost::languageReference(
            reference==FullReference ? IQISCADAssistantHost::Full :
            reference==BasicReference ? IQISCADAssistantHost::Basic :
            reference==OnDemandReference ? IQISCADAssistantHost::OnDemand :
                                        IQISCADAssistantHost::None ) );
}


std::shared_ptr<const ReferenceIndex> IQISCADAssistantSettings::referenceIndex() const
{
    if (reference==OnDemandReference)
        return IQISCADAssistantHost::referenceIndex();
    return nullptr;
}




IQISCADAssistantSettingsDialog::IQISCADAssistantSettingsDialog(
    const IQISCADAssistantSettings& s, QWidget* parent )
    : QDialog(parent)
{
    setWindowTitle(_("Assistant settings"));
    auto* vbox=new QVBoxLayout(this);

    auto* top=new QFormLayout;
    provider_=new QComboBox;
    provider_->addItem(_("Anthropic (Claude)"));
    provider_->addItem(_("OpenAI compatible server (Ollama, vLLM, LM Studio, ...)"));
    top->addRow(_("Provider"), provider_);
    vbox->addLayout(top);

    pages_=new QStackedWidget;
    vbox->addWidget(pages_);

    // ===== Anthropic
    {
        auto* w=new QWidget;
        auto* f=new QFormLayout(w);
        f->setContentsMargins(0, 0, 0, 0);

        aModel_=new QComboBox;
        aModel_->setEditable(true);
        aModel_->addItems({"claude-opus-5-5", "claude-sonnet-5-5", "claude-haiku-5-5", "claude-fable-5-1"});
        aModel_->setCurrentText(s.anthropicModel);
        f->addRow(_("Model"), aModel_);

        aEffort_=new QComboBox;
        aEffort_->addItems({"low", "medium", "high", "xhigh", "max"});
        aEffort_->setCurrentText(s.anthropicEffort);
        f->addRow(_("Effort"), aEffort_);

        aKey_=new QLineEdit(s.anthropicApiKey);
        aKey_->setEchoMode(QLineEdit::Password);
        aKey_->setPlaceholderText(
            qEnvironmentVariableIsEmpty("ANTHROPIC_API_KEY") ?
                _("Anthropic API key (sk-ant-...)") :
                _("using ANTHROPIC_API_KEY from the environment") );
        f->addRow(_("API key"), aKey_);

        auto* note=new QLabel(
            _("API keys are created in the Anthropic Console (platform.claude.com); "
              "usage is billed per token. A Claude Pro/Max subscription does not include API usage. "
              "The environment variable ANTHROPIC_API_KEY takes precedence over the key entered here.") );
        note->setWordWrap(true);
        f->addRow(note);

        pages_->addWidget(w);
    }

    // ===== OpenAI compatible
    {
        auto* w=new QWidget;
        auto* f=new QFormLayout(w);
        f->setContentsMargins(0, 0, 0, 0);

        oPreset_=new QComboBox;
        oPreset_->addItem(_("(custom)"), QString());
        oPreset_->addItem("Ollama", "http://localhost:11434/v1");
        oPreset_->addItem("LM Studio", "http://localhost:1234/v1");
        oPreset_->addItem("vLLM", "http://localhost:8000/v1");
        oPreset_->addItem("llama.cpp server", "http://localhost:8080/v1");
        oPreset_->addItem("OpenAI", "https://api.openai.com/v1");
        f->addRow(_("Server"), oPreset_);

        oUrl_=new QLineEdit(s.openaiBaseUrl);
        f->addRow(_("Base URL"), oUrl_);

        auto* mh=new QHBoxLayout;
        oModel_=new QComboBox;
        oModel_->setEditable(true);
        oModel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        oModel_->setCurrentText(s.openaiModel);
        auto* fetch=new QPushButton(_("Fetch models"));
        mh->addWidget(oModel_);
        mh->addWidget(fetch);
        f->addRow(_("Model"), mh);
        oFetchStatus_=new QLabel;
        oFetchStatus_->setWordWrap(true);
        f->addRow(oFetchStatus_);

        oKey_=new QLineEdit(s.openaiApiKey);
        oKey_->setEchoMode(QLineEdit::Password);
        oKey_->setPlaceholderText(
            qEnvironmentVariableIsEmpty("OPENAI_API_KEY") ?
                _("optional") :
                _("using OPENAI_API_KEY from the environment") );
        f->addRow(_("API key"), oKey_);

        oMaxTokens_=new QSpinBox;
        oMaxTokens_->setRange(0, 1000000);
        oMaxTokens_->setSpecialValueText(_("server default"));
        oMaxTokens_->setValue(s.openaiMaxTokens);
        f->addRow(_("Max. output tokens"), oMaxTokens_);

        oContextLength_=new QSpinBox;
        oContextLength_->setRange(0, 10000000);
        oContextLength_->setSingleStep(1024);
        oContextLength_->setSpecialValueText(_("unknown"));
        oContextLength_->setValue(s.openaiContextLength);
        oContextLength_->setToolTip(
            _("Context window of the model on the server (Ollama: OLLAMA_CONTEXT_LENGTH, shown by \"ollama ps\"). "
              "The assistant warns, when the conversation comes close to it. "
              "Input, which was cut off by the server, is detected without this setting as well.") );
        f->addRow(_("Context length (tokens)"), oContextLength_);

        auto price = [](double v)
        {
            auto* sb=new QDoubleSpinBox;
            sb->setRange(0, 1000);
            sb->setDecimals(3);
            sb->setSuffix(" $/MTok");
            sb->setValue(v);
            return sb;
        };
        oPriceIn_=price(s.openaiPriceInput);
        oPriceOut_=price(s.openaiPriceOutput);
        oPriceCached_=price(s.openaiPriceCachedInput);
        f->addRow(_("Price input"), oPriceIn_);
        f->addRow(_("Price cached input"), oPriceCached_);
        f->addRow(_("Price output"), oPriceOut_);

        oVision_=new QCheckBox(_("The model accepts images (lets the assistant look at the 3D view)"));
        oVision_->setChecked(s.openaiVision);
        f->addRow(oVision_);

        oExtraRequest_=new QLineEdit(s.openaiExtraRequest);
        oExtraRequest_->setPlaceholderText("{\"reasoning_effort\": \"high\"}");
        oExtraRequest_->setToolTip(
            _("Additional parameters as JSON object, which are added to each request, "
              "e.g. {\"temperature\": 0.2} or, for gpt-oss on llama.cpp server, "
              "{\"chat_template_kwargs\": {\"reasoning_effort\": \"high\"}}.") );
        connect(oExtraRequest_, &QLineEdit::textChanged, this, [this](const QString& t)
        {
            bool ok = t.trimmed().isEmpty() || QJsonDocument::fromJson(t.toUtf8()).isObject();
            oExtraRequest_->setStyleSheet(ok ? QString() : QString("color: red"));
        });
        f->addRow(_("Additional request parameters"), oExtraRequest_);

        auto* note=new QLabel(
            _("The model must support tool calling. Local models are much weaker at multi-step "
              "editing than large hosted models. Ollama uses a small context window by default, "
              "which silently cuts off the system prompt: set OLLAMA_CONTEXT_LENGTH (e.g. 32768) "
              "or choose a shorter language reference below (\"On demand\" is recommended).") );
        note->setWordWrap(true);
        f->addRow(note);

        pages_->addWidget(w);

        connect(oPreset_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this](int i)
                {
                    QString u=oPreset_->itemData(i).toString();
                    if (!u.isEmpty())
                        oUrl_->setText(u);
                });
        connect(fetch, &QPushButton::clicked, this, &IQISCADAssistantSettingsDialog::fetchModels);
    }

    // ===== common
    auto* bottom=new QFormLayout;
    reference_=new QComboBox;
    reference_->addItem(_("Full language and command reference (~20k tokens)"));
    reference_->addItem(_("Language reference without command list (~11k tokens)"));
    reference_->addItem(_("None (command_help tool only)"));
    reference_->addItem(_("On demand: essentials and table of contents, the model reads sections (~4k tokens)"));
    reference_->setCurrentIndex(int(s.reference));
    bottom->addRow(_("System prompt"), reference_);
    toolSet_=new QComboBox;
    toolSet_->addItem(_("All tools"));
    toolSet_->addItem(_("Basic tools (read, edit, rebuild, help, inspect) for small models"));
    toolSet_->setCurrentIndex(s.basicToolSet ? 1 : 0);
    bottom->addRow(_("Tools"), toolSet_);
    showPrompt_=new QCheckBox(_("Show the system prompt in the chat"));
    showPrompt_->setChecked(s.showSystemPrompt);
    bottom->addRow(showPrompt_);
    includeExamples_=new QCheckBox(_("Add similar examples from the example library to the first request"));
    includeExamples_->setChecked(s.includeExamples);
    bottom->addRow(includeExamples_);
    vbox->addLayout(bottom);

    auto* bb=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    vbox->addWidget(bb);

    connect(provider_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            pages_, &QStackedWidget::setCurrentIndex);
    provider_->setCurrentIndex(int(s.provider));
    pages_->setCurrentIndex(int(s.provider));
}


namespace {

struct HttpGetResult
{
    bool answered = false;
    HttpStream::Error error = HttpStream::NoError;
    QString errorString;
    int status = 0;
    QByteArray data;
};

HttpGetResult httpGet(const QUrl& url, const QString& key, int timeoutMs)
{
    QNetworkRequest req(url);
    if (!key.isEmpty())
        req.setRawHeader("Authorization", "Bearer "+key.toUtf8());

    HttpGetResult r;
    std::unique_ptr<HttpStream> reply(HttpStream::start("GET", req, QByteArray()));
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply.get(), &HttpStream::responseStarted, &loop,
            [&r](int s, const QByteArray&) { r.status=s; });
    QObject::connect(reply.get(), &HttpStream::dataReceived, &loop,
            [&r](const QByteArray& d) { r.data.append(d); });
    QObject::connect(reply.get(), &HttpStream::finished, &loop,
            [&](HttpStream::Error e, const QString& msg)
            {
                r.error=e;
                r.errorString=msg;
                loop.quit();
            });
    timeout.start(timeoutMs);
    loop.exec();
    r.answered=reply->isFinished();
    return r; // the destructor aborts, if still running
}

}


void IQISCADAssistantSettingsDialog::fetchModels()
{
    oFetchStatus_->setText(_("Fetching model list..."));

    QUrl baseUrl(oUrl_->text().trimmed());
    QString key=qEnvironmentVariable("OPENAI_API_KEY");
    if (key.isEmpty())
        key=oKey_->text().trimmed();

    auto r=httpGet(StreamingHttpBackend::endpoint(baseUrl, "/models"), key, 10000);

    if (!r.answered)
    {
        oFetchStatus_->setText(_("No answer from the server."));
    }
    else if (r.error!=HttpStream::NoError)
    {
        oFetchStatus_->setText(QString(_("Error: %1")).arg(r.errorString));
    }
    else if (r.status!=200)
    {
        oFetchStatus_->setText(QString(_("Error: %1")).arg(
            StreamingHttpBackend::errorMessageFromBody(r.status, r.data) ));
    }
    else
    {
        auto ids=OpenAICompatBackend::parseModelList(r.data);
        QString cur=oModel_->currentText();
        oModel_->clear();
        oModel_->addItems(ids);
        oModel_->setCurrentText(cur.isEmpty() && !ids.isEmpty() ? ids.first() : cur);
        QString status=QString(_("%1 models available.")).arg(ids.size());

        // llama.cpp server reports its context size
        auto p=httpGet(OpenAICompatBackend::propsUrl(baseUrl), key, 3000);
        if (p.answered && p.error==HttpStream::NoError && p.status==200)
        {
            if (int n=OpenAICompatBackend::parseServerContextLength(p.data))
            {
                oContextLength_->setValue(n);
                status+=" "+QString(_("Context length of the server: %1 tokens.")).arg(n);
            }
        }
        oFetchStatus_->setText(status);
    }
}


IQISCADAssistantSettings IQISCADAssistantSettingsDialog::settings() const
{
    IQISCADAssistantSettings s;
    s.provider=IQISCADAssistantSettings::Provider(provider_->currentIndex());
    s.reference=IQISCADAssistantSettings::Reference(reference_->currentIndex());
    s.basicToolSet = toolSet_->currentIndex()==1;
    s.showSystemPrompt = showPrompt_->isChecked();
    s.includeExamples = includeExamples_->isChecked();

    s.anthropicModel=aModel_->currentText().trimmed();
    s.anthropicEffort=aEffort_->currentText();
    s.anthropicApiKey=aKey_->text().trimmed();
    s.anthropicBaseUrl=IQISCADAssistantSettings::load().anthropicBaseUrl; // not editable here

    s.openaiBaseUrl=oUrl_->text().trimmed();
    s.openaiModel=oModel_->currentText().trimmed();
    s.openaiApiKey=oKey_->text().trimmed();
    s.openaiMaxTokens=oMaxTokens_->value();
    s.openaiContextLength=oContextLength_->value();
    s.openaiPriceInput=oPriceIn_->value();
    s.openaiPriceOutput=oPriceOut_->value();
    s.openaiPriceCachedInput=oPriceCached_->value();
    s.openaiVision=oVision_->isChecked();
    s.openaiExtraRequest=oExtraRequest_->text().trimmed();
    return s;
}
