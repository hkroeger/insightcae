#ifndef INSIGHT_ASSISTANT_ISCADASSISTANTAGENT_H
#define INSIGHT_ASSISTANT_ISCADASSISTANTAGENT_H

#include <functional>
#include <memory>

#include <QObject>
#include <QPointer>
#include <QSet>

#include "llmbackend.h"
#include "iscadassistanthost.h"
#include "referencedocs.h"

namespace insight {
namespace assistant {


/**
 * runs the conversation with the model:
 * sends the user request, executes the requested tool calls on the
 * model script and returns the results, until the model has finished.
 */
class ISCADAssistantAgent
    : public QObject
{
    Q_OBJECT

    ISCADAssistantHost* host_;
    QPointer<LLMBackend> backend_;

    QString systemPrompt_;
    QList<ToolDefinition> tools_;
    QStringList disabledTools_;
    std::shared_ptr<const ReferenceIndex> referenceIndex_;
    QList<ChatMessage> history_;

    /**
     * the offered tools: all minus the disabled ones,
     * read_reference only with a reference index
     */
    void updateTools();

    int maxSteps_ = 50;
    int step_ = 0;
    bool running_ = false;

    /**
     * incremented with each request and stop:
     * invalidates callbacks of outdated tool executions
     */
    quint64 runId_ = 0;

    /**
     * tool calls of the current model response
     */
    QList<ToolCall> pendingCalls_;
    QList<ToolResult> pendingResults_;
    bool rebuildRunning_ = false;

    /**
     * script contents at the end of the last request
     * (to detect user modifications in between)
     */
    QString lastKnownScript_;

    Usage sessionUsage_;

    /**
     * input size of the last model response in this conversation and the maximum in the current request
     */
    qint64 lastPromptTokens_ = 0, maxPromptTokens_ = 0;
    bool truncationSeen_ = false, contextWarned_ = false;

    /**
     * send reminders, if a response ends the turn although the request is apparently not finished
     */
    bool remindersEnabled_ = true;

    /**
     * what the model has done in the current request (for the reminders)
     */
    struct RequestProgress
    {
        bool scriptChanged = false;
        bool changedSinceRebuild = false;
        bool lastRebuildFailed = false;
        bool rebuilt = false;
        bool inspected = false;
        int autoRebuilds = 0;
        QSet<QString> remindersSent;
    } progress_;

    /**
     * maximum number of automatic rebuilds per request
     */
    static const int maxAutoRebuilds = 2;

    void trackToolResult(const ToolCall& call, const ToolResult& result);

    bool toolOffered(const QString& name) const;

    /**
     * rebuilds the changed script, after the model ended its turn without rebuilding,
     * and reports the result to the model (or finishes the request)
     */
    void autoRebuild();

    void sendReminder(const QString& kind, const QString& text);

    /**
     * warn, if the input was probably cut off by the server or is close to the context limit
     */
    void checkContextUsage(const TurnResult& turn);

    void requestNextResponse();
    void onTurnFinished(const insight::assistant::TurnResult& result);
    void onTurnFailed(const QString& msg);
    void executeNextToolCall();
    void finishRequest(const QString& reason);

    /**
     * add results for unanswered tool calls at the end of the history
     */
    void resolveOpenToolCalls(const QString& reason);

public:
    ISCADAssistantAgent(ISCADAssistantHost* host, QObject* parent=nullptr);
    ~ISCADAssistantAgent();

    /**
     * the agent takes ownership
     */
    void setBackend(LLMBackend* backend);
    inline LLMBackend* backend() const { return backend_; }

    void setSystemPrompt(const QString& systemPrompt);
    inline const QString& systemPrompt() const { return systemPrompt_; }

    inline void setMaxSteps(int n) { maxSteps_=n; }

    /**
     * Automatic reminders (default: enabled): if a response ends the turn although the request
     * is apparently not finished (script posted into the chat instead of edited, announced but
     * not executed change, missing or failed rebuild, result not checked), the agent sends a
     * reminder once per kind and request and lets the model continue. If the model ends its turn
     * with a changed script, which was not rebuilt, the agent rebuilds it itself and reports the
     * result to the model (kind autorebuild, at most maxAutoRebuilds times per request).
     * Helps weaker models.
     */
    inline void setRemindersEnabled(bool e) { remindersEnabled_=e; }
    inline bool remindersEnabled() const { return remindersEnabled_; }

    /**
     * the reminder, which is sent after the final response msg of a turn,
     * given what the model did in the request (empty: none)
     * @param kind
     * set to the kind of the reminder (apply, announce, rebuild, verify)
     */
    QString reminderFor(const ChatMessage& msg, QString* kind=nullptr) const;

    /**
     * tools, which are not offered to the model
     * (e.g. view_model for models without image input)
     */
    void setDisabledTools(const QStringList& names);
    inline const QList<ToolDefinition>& tools() const { return tools_; }

    /**
     * sections of the language documentation for the tool read_reference
     * (the tool is only offered, if an index is set)
     */
    void setReferenceIndex(std::shared_ptr<const ReferenceIndex> index);
    inline std::shared_ptr<const ReferenceIndex> referenceIndex() const { return referenceIndex_; }

    /**
     * the default system prompt
     * @param languageReference
     * documentation of the ISCAD language (markdown)
     */
    static QString defaultSystemPrompt(const QString& languageReference);

    static QList<ToolDefinition> toolDefinitions();

    /**
     * a reduced tool set for small (local) models
     */
    static QStringList basicToolSet();

    /**
     * names of all tools, which are not in the given set
     */
    static QStringList toolsNotIn(const QStringList& toolSet);

    static QString formatSymbols(const ISCADAssistantHost::SymbolTable& t);
    static QString formatSelection(
        const QString& feature, const QString& entity, const QString& rule,
        const ISCADAssistantHost::SelectionInfo& s );

    /**
     * compares the properties of a feature with the expected values given to inspect_feature
     * (expected_volume, expected_bbox_size, expected_bbox_min, expected_n_solids).
     * Returns an empty string, if no expected values were given.
     */
    static QString compareWithExpected(
        const ISCADAssistantHost::FeatureProperties& p, const QJsonObject& input );

    static QString formatFeatureProperties(
        const QString& name, const ISCADAssistantHost::FeatureProperties& p );

    inline bool isRunning() const { return running_; }
    inline const QList<ChatMessage>& history() const { return history_; }
    inline const Usage& sessionUsage() const { return sessionUsage_; }

    /**
     * largest input of a model response (tokens) in the current or last request
     */
    inline qint64 maxPromptTokens() const { return maxPromptTokens_; }

    /**
     * execute a single tool call.
     * The callback is called exactly once (possibly synchronously).
     */
    void executeTool(const ToolCall& call, std::function<void(const ToolResult&)> done);

public Q_SLOTS:
    void sendUserMessage(const QString& text);
    void stop();
    void clearConversation();

Q_SIGNALS:
    void requestStarted();

    /**
     * the request has been processed
     * @param reason
     * "end_turn", "max_steps", "stopped", "error", "refusal", ...
     */
    void requestFinished(const QString& reason);

    void assistantTextDelta(const QString& text);
    void assistantThinkingDelta(const QString& text);

    /**
     * a model response has been completed
     */
    void assistantMessageCompleted(const QString& text);

    void toolCallStarted(const QString& name, const QString& description);
    void toolCallFinished(const QString& name, const QString& resultSummary, bool isError);

    /**
     * a tool returned an image (e.g. a view of the model)
     */
    void toolImageProduced(const QString& mediaType, const QByteArray& data);

    void errorOccurred(const QString& message);
    void statusMessage(const QString& message);

    /**
     * the input was probably cut off by the server (context window too small)
     * or is close to the context limit. At most once per request.
     */
    void contextWarning(const QString& message);

    /**
     * an automatic reminder was sent to the model (see setRemindersEnabled)
     */
    void reminderSent(const QString& kind, const QString& message);
    void usageUpdated(const insight::assistant::Usage& sessionUsage);
};


} // namespace assistant
} // namespace insight

#endif // INSIGHT_ASSISTANT_ISCADASSISTANTAGENT_H
