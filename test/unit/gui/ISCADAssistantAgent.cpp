/*
 * tests of the ISCAD chat assistant:
 * SSE parsing, Anthropic stream assembly and request format,
 * the agent loop with a scripted model, and the HTTP client against a local server
 */

#include <QtTest/QtTest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonDocument>
#include <QJsonArray>
#include <QTemporaryDir>

#include "assistant/ssestreamparser.h"
#include "assistant/anthropicbackend.h"
#include "assistant/openaicompatbackend.h"
#include "assistant/iscadassistantagent.h"
#include "assistant/evaluation.h"
#include "assistant/referencedocs.h"
#include "assistant/exampleindex.h"
#include "assistant/httpstream.h"

using namespace insight::assistant;

Q_DECLARE_METATYPE(insight::assistant::TurnResult)
Q_DECLARE_METATYPE(insight::assistant::TaskResult)


// ================================================================
// fakes
// ================================================================


/**
 * returns prepared responses and records the requests
 */
class FakeBackend : public LLMBackend
{
public:
    QList<TurnResult> responses;
    QList<QList<ChatMessage> > requests;
    bool failNext=false;
    bool holdResponse=false; // don't answer (to test stop)
    bool busy=false;

    using LLMBackend::LLMBackend;

    QString id() const override { return "fake"; }
    QString description() const override { return "fake"; }

    void sendTurn(const QString&, const QList<ChatMessage>& history, const QList<ToolDefinition>&) override
    {
        requests.append(history);
        busy=true;
        if (holdResponse)
            return;
        QTimer::singleShot(0, this, [this]()
        {
            if (!busy) return;
            busy=false;
            if (failNext || responses.isEmpty())
            {
                failNext=false;
                Q_EMIT turnFailed("fake failure");
                return;
            }
            Q_EMIT turnFinished(responses.takeFirst());
        });
    }
    void cancel() override { busy=false; }
    bool isBusy() const override { return busy; }

    int ctxLen=0;
    int contextLength() const override { return ctxLen; }
};


class FakeHost : public ISCADAssistantHost
{
public:
    QString script;
    int beginCount=0, endCount=0, editCount=0, rebuildCount=0, cancelCount=0;
    bool inTurn=false;
    bool holdRebuild=false;
    RebuildCallback pendingRebuild;

    QString scriptText() const override { return script; }
    QString scriptFileName() const override { return "test.iscad"; }
    void beginAssistantTurn() override { ++beginCount; inTurn=true; }
    void endAssistantTurn() override { ++endCount; inTurn=false; }
    void replaceText(int pos, int length, const QString& text) override
    {
        QVERIFY(inTurn);
        ++editCount;
        script.replace(pos, length, text);
    }
    void rebuild(int upToPos, RebuildCallback done) override
    {
        ++rebuildCount;
        QString s = upToPos>=0 ? script.left(upToPos) : script;
        if (holdRebuild)
        {
            pendingRebuild=done;
            return;
        }
        int e=s.indexOf("Boxx");
        if (e>=0)
            done(false, "unknown command Boxx", e);
        else
            done(true, QString(), -1);
    }
    void cancelRebuild() override { ++cancelCount; pendingRebuild=nullptr; }
    QList<CommandDoc> commandDocumentation() const override
    {
        return {
            {"Box", "( <vector:p0>, <vector:L1>, <vector:L2>, <vector:L3> [, centered] )", "Creates a box."},
            {"Cylinder", "( <vector:p0>, <vector:p1>, <scalar:D> )", "Creates a cylinder."}
        };
    }
    QStringList librarySearchPaths() const override { return {}; }

    /**
     * if set: scripts containing "SYNTAXERR" do not parse
     */
    bool syntaxSupported=false;
    mutable int syntaxChecks=0;
    std::optional<SyntaxCheck> checkSyntax(const QString& script) const override
    {
        if (!syntaxSupported)
            return std::nullopt;
        ++syntaxChecks;
        SyntaxCheck c;
        int e=script.indexOf("SYNTAXERR");
        c.ok = e<0;
        if (!c.ok)
        {
            c.message="expected ';'";
            c.errorPos=e;
        }
        return c;
    }

    SymbolTable symbols() override
    {
        SymbolTable t;
        t.ok=true;
        t.scalars.append({"L", 10.});
        t.scalars.append({"X", std::optional<double>()});
        t.features.append({"b", true, true});
        t.features.append({"tool", false, true});
        t.features.append({"later", false, false});
        return t;
    }
    FeatureProperties featureProperties(const QString& name) override
    {
        FeatureProperties p;
        if (name=="b")
        {
            p.ok=true;
            p.isComponent=true;
            p.nSolids=1; p.nFaces=6;
            p.volume=10.;
            p.surfaceArea=34.;
            p.bbMin=Vec3{0,0,0};
            p.bbMax=Vec3{1,2,5};
            p.cog=Vec3{0.5,1,2.5};
            p.scalars.append({"L1", 1.});
        }
        else if (name=="tool")
        {
            p.ok=true;
            p.volume=3.;
        }
        else
            p.error="Unknown feature";
        return p;
    }
    QString lastRule;
    SelectionInfo testSelection(const QString& feature, const QString& entity, const QString& rule) override
    {
        lastRule=rule;
        SelectionInfo s;
        if (feature!="b") { s.error="Unknown feature"; return s; }
        if (rule=="bad") { s.error="parsing of filtering expression 'bad' failed"; return s; }
        s.ok=true;
        s.total = entity=="edges" ? 12 : 6;
        SelectionInfo::Item a; a.id=1; a.type="line"; a.cog=Vec3{0,0,2.5}; a.size=5; a.direction=Vec3{0,0,1};
        SelectionInfo::Item c; c.id=7; c.type="circle"; c.cog=Vec3{1,1,0}; c.size=6.28; c.radius=1.; c.direction=Vec3{0,0,1};
        s.items<<a<<c;
        return s;
    }

    QString lastDirection, lastHighlight;
    Inspection captureView(const QString& direction, const QString& highlight, QByteArray& png) override
    {
        lastDirection=direction;
        lastHighlight=highlight;
        png=QByteArray("\x89PNG-fake", 9);
        return {true, "View: "+direction};
    }
};


TurnResult toolTurn(const QList<QPair<QString, QJsonObject> >& calls, const QString& text=QString())
{
    TurnResult r;
    r.stopReason="tool_use";
    r.message.role=ChatMessage::Assistant;
    r.message.text=text;
    r.message.providerId="fake";
    static int n=0;
    for (const auto& c: calls)
    {
        ToolCall tc;
        tc.id=QString("call_%1").arg(++n);
        tc.name=c.first;
        tc.input=c.second;
        r.message.toolCalls.append(tc);
    }
    r.usage.inputTokens=100;
    r.usage.outputTokens=10;
    return r;
}


TurnResult textTurn(const QString& text)
{
    TurnResult r;
    r.stopReason="end_turn";
    r.message.role=ChatMessage::Assistant;
    r.message.text=text;
    r.message.providerId="fake";
    return r;
}


/**
 * check, that roles alternate and every tool call is answered by the following message
 */
void checkHistoryConsistency(const QList<ChatMessage>& h)
{
    for (int i=0; i<h.size(); ++i)
    {
        QCOMPARE(int(h[i].role), int(i%2==0 ? ChatMessage::User : ChatMessage::Assistant));
        if (h[i].role==ChatMessage::Assistant && !h[i].toolCalls.isEmpty() && i+1<h.size())
        {
            QCOMPARE(h[i+1].toolResults.size(), h[i].toolCalls.size());
            for (int j=0; j<h[i].toolCalls.size(); ++j)
                QCOMPARE(h[i+1].toolResults[j].toolCallId, h[i].toolCalls[j].id);
        }
    }
}




// ================================================================
// local HTTP server, which answers with prepared responses
// ================================================================

class FakeHttpServer : public QTcpServer
{
public:
    QList<QByteArray> responses;
    QList<QByteArray> requests;

    FakeHttpServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this]()
        {
            while (auto *s=nextPendingConnection())
            {
                auto buf=std::make_shared<QByteArray>();
                connect(s, &QTcpSocket::readyRead, s, [this,s,buf]()
                {
                    buf->append(s->readAll());
                    int he=buf->indexOf("\r\n\r\n");
                    if (he<0) return;
                    QByteArray head=buf->left(he);
                    int cl=0;
                    for (auto l: head.split('\n'))
                        if (l.toLower().startsWith("content-length:"))
                            cl=l.mid(15).trimmed().toInt();
                    if (buf->size()<he+4+cl) return;
                    requests.append(*buf);
                    QByteArray resp = responses.isEmpty() ? QByteArray("HTTP/1.1 500 X\r\nContent-Length: 0\r\n\r\n") : responses.takeFirst();
                    s->write(resp);
                    s->flush();
                    s->disconnectFromHost();
                });
            }
        });
    }
};


QByteArray sseResponse(const QByteArray& body)
{
    return "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n"+body;
}


const QByteArray sampleStream =
    "event: message_start\n"
    "data: {\"type\":\"message_start\",\"message\":{\"id\":\"msg_1\",\"type\":\"message\",\"role\":\"assistant\",\"model\":\"claude-opus-5-5\",\"content\":[],\"usage\":{\"input_tokens\":12,\"cache_read_input_tokens\":3000,\"cache_creation_input_tokens\":50,\"output_tokens\":1}}}\n\n"
    "event: content_block_start\n"
    "data: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"thinking\",\"thinking\":\"\",\"signature\":\"\"}}\n\n"
    "event: content_block_delta\n"
    "data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"Need to read.\"}}\n\n"
    "event: content_block_delta\n"
    "data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"signature_delta\",\"signature\":\"SIG123\"}}\n\n"
    "event: content_block_stop\n"
    "data: {\"type\":\"content_block_stop\",\"index\":0}\n\n"
    "event: ping\n"
    "data: {\"type\":\"ping\"}\n\n"
    "event: content_block_start\n"
    "data: {\"type\":\"content_block_start\",\"index\":1,\"content_block\":{\"type\":\"text\",\"text\":\"\"}}\n\n"
    "event: content_block_delta\n"
    "data: {\"type\":\"content_block_delta\",\"index\":1,\"delta\":{\"type\":\"text_delta\",\"text\":\"Let me \"}}\n\n"
    "event: content_block_delta\n"
    "data: {\"type\":\"content_block_delta\",\"index\":1,\"delta\":{\"type\":\"text_delta\",\"text\":\"look.\"}}\n\n"
    "event: content_block_stop\n"
    "data: {\"type\":\"content_block_stop\",\"index\":1}\n\n"
    "event: content_block_start\n"
    "data: {\"type\":\"content_block_start\",\"index\":2,\"content_block\":{\"type\":\"tool_use\",\"id\":\"toolu_1\",\"name\":\"read_script\",\"input\":{}}}\n\n"
    "event: content_block_delta\n"
    "data: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"from_\"}}\n\n"
    "event: content_block_delta\n"
    "data: {\"type\":\"content_block_delta\",\"index\":2,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"line\\\": 3}\"}}\n\n"
    "event: content_block_stop\n"
    "data: {\"type\":\"content_block_stop\",\"index\":2}\n\n"
    "event: message_delta\n"
    "data: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"tool_use\"},\"usage\":{\"output_tokens\":42}}\n\n"
    "event: message_stop\n"
    "data: {\"type\":\"message_stop\"}\n\n";





QByteArray sseData(const QList<QByteArray>& chunks)
{
    QByteArray r;
    for (const auto& c: chunks)
        r+="data: "+c+"\n\n";
    return r;
}


const QByteArray openaiStream = sseData({
    "{\"id\":\"c1\",\"model\":\"qwen3:32b\",\"choices\":[{\"index\":0,\"delta\":{\"role\":\"assistant\",\"reasoning_content\":\"Think.\"},\"finish_reason\":null}]}",
    "{\"id\":\"c1\",\"model\":\"qwen3:32b\",\"choices\":[{\"index\":0,\"delta\":{\"content\":\"I will \"},\"finish_reason\":null}]}",
    "{\"id\":\"c1\",\"model\":\"qwen3:32b\",\"choices\":[{\"index\":0,\"delta\":{\"content\":\"edit.\"},\"finish_reason\":null}]}",
    "{\"id\":\"c1\",\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_a\",\"type\":\"function\",\"function\":{\"name\":\"edit_script\",\"arguments\":\"\"}}]},\"finish_reason\":null}]}",
    "{\"id\":\"c1\",\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"{\\\"old_string\\\":\\\"L=1\"}}]},\"finish_reason\":null}]}",
    "{\"id\":\"c1\",\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\";\\\",\\\"new_string\\\":\\\"L=2;\\\"}\"}}]},\"finish_reason\":null}]}",
    "{\"id\":\"c1\",\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":1,\"id\":\"call_b\",\"type\":\"function\",\"function\":{\"name\":\"rebuild\",\"arguments\":\"{}\"}}]},\"finish_reason\":null}]}",
    "{\"id\":\"c1\",\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"tool_calls\"}]}",
    "{\"id\":\"c1\",\"choices\":[],\"usage\":{\"prompt_tokens\":1000,\"completion_tokens\":50,\"prompt_tokens_details\":{\"cached_tokens\":800}}}",
    "[DONE]"
});


// ================================================================
// tests
// ================================================================

class ISCADAssistantTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    void initTestCase()
    {
        qRegisterMetaType<TurnResult>();
    }


    void sseParserChunked()
    {
        QByteArray stream="event: a\r\ndata: 1\r\n\r\n: comment\nevent: b\ndata: x\ndata: y\n\ndata:z\n\n";
        // feed byte by byte
        SSEStreamParser p;
        QList<SSEStreamParser::Event> evs;
        for (char c: stream)
            evs+=p.feed(QByteArray(1, c));
        evs+=p.finish();
        QCOMPARE(evs.size(), 3);
        QCOMPARE(evs[0].event, QByteArray("a"));
        QCOMPARE(evs[0].data, QByteArray("1"));
        QCOMPARE(evs[1].event, QByteArray("b"));
        QCOMPARE(evs[1].data, QByteArray("x\ny"));
        QCOMPARE(evs[2].event, QByteArray());
        QCOMPARE(evs[2].data, QByteArray("z"));
    }


    void streamAccumulator()
    {
        SSEStreamParser p;
        AnthropicStreamAccumulator acc;
        QString text, thinking;
        acc.onText=[&](const QString& t) { text+=t; };
        acc.onThinking=[&](const QString& t) { thinking+=t; };

        // split at odd positions
        for (int i=0; i<sampleStream.size(); i+=37)
            for (const auto& ev: p.feed(sampleStream.mid(i, 37)))
                acc.processEvent(ev);

        QCOMPARE(int(acc.status()), int(AnthropicStreamAccumulator::Done));
        QCOMPARE(text, QString("Let me look."));
        QCOMPARE(thinking, QString("Need to read."));

        auto r=acc.result("anthropic");
        QCOMPARE(r.stopReason, QString("tool_use"));
        QCOMPARE(r.model, QString("claude-opus-5-5"));
        QCOMPARE(r.usage.outputTokens, qint64(42));
        QCOMPARE(r.usage.cacheReadTokens, qint64(3000));
        QCOMPARE(r.usage.cacheWriteTokens, qint64(50));
        QCOMPARE(r.message.text, QString("Let me look."));
        QCOMPARE(r.message.toolCalls.size(), 1);
        QCOMPARE(r.message.toolCalls[0].id, QString("toolu_1"));
        QCOMPARE(r.message.toolCalls[0].input.value("from_line").toInt(), 3);
        QVERIFY(r.message.toolCalls[0].inputValid);

        // raw content for the history: thinking block with signature, tool input filled in
        auto c=r.message.providerContent.toArray();
        QCOMPARE(c.size(), 3);
        QCOMPARE(c[0].toObject().value("type").toString(), QString("thinking"));
        QCOMPARE(c[0].toObject().value("signature").toString(), QString("SIG123"));
        QCOMPARE(c[2].toObject().value("input").toObject().value("from_line").toInt(), 3);
    }


    void streamAccumulatorInvalidToolInput()
    {
        QByteArray s=
            "data: {\"type\":\"message_start\",\"message\":{\"model\":\"m\",\"usage\":{}}}\n\n"
            "data: {\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"tool_use\",\"id\":\"t\",\"name\":\"edit_script\",\"input\":{}}}\n\n"
            "data: {\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"input_json_delta\",\"partial_json\":\"{\\\"old_string\\\": \\\"abc\"}}\n\n"
            "data: {\"type\":\"content_block_stop\",\"index\":0}\n\n"
            "data: {\"type\":\"message_delta\",\"delta\":{\"stop_reason\":\"max_tokens\"},\"usage\":{\"output_tokens\":5}}\n\n"
            "data: {\"type\":\"message_stop\"}\n\n";
        SSEStreamParser p;
        AnthropicStreamAccumulator acc;
        for (const auto& ev: p.feed(s))
            acc.processEvent(ev);
        auto r=acc.result("anthropic");
        QCOMPARE(r.message.toolCalls.size(), 1);
        QVERIFY(!r.message.toolCalls[0].inputValid);
        // the marker must not be sent back to the API
        QVERIFY(!r.message.providerContent.toArray()[0].toObject().contains("__invalid_input"));
    }


    void streamErrorEvent()
    {
        SSEStreamParser p;
        AnthropicStreamAccumulator acc;
        for (const auto& ev: p.feed("event: error\ndata: {\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}\n\n"))
            acc.processEvent(ev);
        QCOMPARE(int(acc.status()), int(AnthropicStreamAccumulator::Error));
        QCOMPARE(acc.errorType(), QString("overloaded_error"));
    }


    void requestFormat()
    {
        AnthropicConfig cfg;
        cfg.model="claude-opus-5-5";

        QList<ChatMessage> h;
        ChatMessage u; u.role=ChatMessage::User; u.text="make a box";
        h<<u;

        // assistant message from this backend: echoed unchanged
        ChatMessage a; a.role=ChatMessage::Assistant;
        a.providerId="anthropic";
        a.providerContent=QJsonArray{
            QJsonObject{{"type","thinking"},{"thinking","hmm"},{"signature","S"}},
            QJsonObject{{"type","tool_use"},{"id","toolu_1"},{"name","read_script"},{"input",QJsonObject()}}
        };
        ToolCall tc; tc.id="toolu_1"; tc.name="read_script";
        a.toolCalls<<tc;
        h<<a;

        ChatMessage r; r.role=ChatMessage::User;
        r.toolResults<<ToolResult{"toolu_1", "     1\tx=1;", false};
        r.text="also round the edges";
        h<<r;

        auto req=AnthropicBackend::buildRequest(
            cfg, "anthropic", "SYSTEM", h, ISCADAssistantAgent::toolDefinitions());

        QCOMPARE(req.value("model").toString(), QString("claude-opus-5-5"));
        QVERIFY(req.value("stream").toBool());
        QVERIFY(!req.contains("temperature"));
        QCOMPARE(req.value("thinking").toObject().value("type").toString(), QString("adaptive"));
        QCOMPARE(req.value("output_config").toObject().value("effort").toString(), QString("high"));
        QCOMPARE(req.value("fallbacks").toString(), QString("default"));

        auto sys=req.value("system").toArray();
        QCOMPARE(sys.size(), 1);
        QVERIFY(sys[0].toObject().contains("cache_control"));

        auto tools=req.value("tools").toArray();
        QCOMPARE(tools.size(), ISCADAssistantAgent::toolDefinitions().size());
        QVERIFY(tools[0].toObject().value("eager_input_streaming").toBool());

        auto msgs=req.value("messages").toArray();
        QCOMPARE(msgs.size(), 3);
        auto ac=msgs[1].toObject().value("content").toArray();
        QCOMPARE(ac[0].toObject().value("signature").toString(), QString("S"));

        // tool results come first in the user content, the last block is cached
        auto uc=msgs[2].toObject().value("content").toArray();
        QCOMPARE(uc.size(), 2);
        QCOMPARE(uc[0].toObject().value("type").toString(), QString("tool_result"));
        QCOMPARE(uc[0].toObject().value("tool_use_id").toString(), QString("toolu_1"));
        QCOMPARE(uc[1].toObject().value("type").toString(), QString("text"));
        QVERIFY(uc[1].toObject().contains("cache_control"));
        QVERIFY(!uc[0].toObject().contains("cache_control"));

        // other endpoints: no fallback parameter
        cfg.baseUrl=QUrl("http://localhost:1234");
        auto req2=AnthropicBackend::buildRequest(cfg, "anthropic", "S", h, {});
        QVERIFY(!req2.contains("fallbacks"));
        QVERIFY(!req2.contains("tools"));
    }


    void agentEditAndRebuildLoop()
    {
        FakeHost host;
        host.script="# model\nL=10;\nb: Box(O, L*EX, EY, EZ);\n";
        ISCADAssistantAgent agent(&host);
        agent.setRemindersEnabled(false); // tested in agentReminders
        auto* be=new FakeBackend;
        agent.setBackend(be);

        be->responses
            << toolTurn({{"read_script", QJsonObject()}})
            << toolTurn({{"edit_script", QJsonObject{{"old_string","L=10;"},{"new_string","L=20;\nD=5;"}}}})
            << toolTurn({{"edit_script", QJsonObject{{"old_string","Box(O"},{"new_string","Boxx(O"}}},
                         {"rebuild", QJsonObject()}})
            << toolTurn({{"edit_script", QJsonObject{{"old_string","Boxx"},{"new_string","Box"}}},
                         {"rebuild", QJsonObject()}})
            << textTurn("Changed L to 20.");

        QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
        agent.sendUserMessage("make it longer");
        QVERIFY(agent.isRunning());
        QVERIFY(finished.wait(2000));
        QCOMPARE(finished[0][0].toString(), QString("end_turn"));
        QVERIFY(!agent.isRunning());

        QCOMPARE(host.script, QString("# model\nL=20;\nD=5;\nb: Box(O, L*EX, EY, EZ);\n"));
        QCOMPARE(host.beginCount, 1);
        QCOMPARE(host.endCount, 1);
        QCOMPARE(host.editCount, 3);
        QCOMPARE(host.rebuildCount, 2);

        // the first request contains the script
        QVERIFY(be->requests[0][0].text.contains("     2\tL=10;"));
        QVERIFY(be->requests[0][0].text.contains("make it longer"));

        const auto& h=agent.history();
        checkHistoryConsistency(h);
        QCOMPARE(h.size(), 10);
        QVERIFY(h[2].toolResults[0].content.contains("     3\tb: Box"));
        QVERIFY(!h[4].toolResults[0].isError);
        // failed rebuild reports line and column
        QVERIFY(h[6].toolResults[1].isError);
        QVERIFY(h[6].toolResults[1].content.contains("line 4, column 4"));
        QVERIFY(h[6].toolResults[1].content.contains("unknown command Boxx"));
        QVERIFY(!h[8].toolResults[1].isError);

        QCOMPARE(agent.sessionUsage().inputTokens, qint64(400));

        // second request: the user modified the script in between
        host.script+="# user comment\n";
        be->responses << textTurn("ok");
        agent.sendUserMessage("thanks");
        QVERIFY(finished.wait(2000));
        QVERIFY(be->requests.last().last().text.contains("modified the script"));
        QVERIFY(!be->requests.last().last().text.contains("Current script"));
        checkHistoryConsistency(agent.history());
    }


    void agentEditErrors()
    {
        FakeHost host;
        host.script="a=1;\na=1;\n";
        ISCADAssistantAgent agent(&host);
        QList<ToolResult> res;
        auto collect=[&](const ToolResult& r) { res<<r; };

        host.beginAssistantTurn();
        ToolCall tc; tc.id="1"; tc.name="edit_script";
        tc.input={{"old_string","a=1;"},{"new_string","a=2;"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("2 times (lines 1, 2)"));

        tc.input={{"old_string","b=1;"},{"new_string","a=2;"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("not found"));

        tc.input={{"old_string","a=1;"},{"new_string","a=2;"},{"replace_all",true}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QCOMPARE(host.script, QString("a=2;\na=2;\n"));

        tc.name="command_help";
        tc.input={{"name","cylinder"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QVERIFY(res.last().content.startsWith("Cylinder( <vector:p0>"));

        tc.input={{"name","Bo"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("Similar commands: Box"));

        tc.name="read_library_model";
        tc.input={{"name","../../etc/passwd"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);

        tc.name="nonexistent";
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);

        tc.name="edit_script";
        tc.inputValid=false;
        tc.rawInput="{\"old_str";
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("Invalid tool input"));
    }


    void agentStopDuringRebuild()
    {
        FakeHost host;
        host.script="x=1;\n";
        host.holdRebuild=true;
        ISCADAssistantAgent agent(&host);
        auto* be=new FakeBackend;
        agent.setBackend(be);
        be->responses << toolTurn({{"rebuild", QJsonObject()}, {"read_script", QJsonObject()}});

        QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
        agent.sendUserMessage("rebuild");
        QTRY_VERIFY(bool(host.pendingRebuild));

        agent.stop();
        QCOMPARE(finished.size(), 1);
        QCOMPARE(finished[0][0].toString(), QString("stopped"));
        QCOMPARE(host.cancelCount, 1);
        QCOMPARE(host.endCount, 1);
        checkHistoryConsistency(agent.history());
        QVERIFY(agent.history().last().toolResults[0].content.contains("stopped"));

        // the next message continues the conversation with consistent roles
        host.holdRebuild=false;
        be->responses << textTurn("ok");
        agent.sendUserMessage("go on");
        QVERIFY(finished.wait(2000));
        checkHistoryConsistency(agent.history());
        QCOMPARE(agent.history().size(), 4);
        QVERIFY(agent.history()[2].text.contains("go on"));
    }


    void agentBackendFailure()
    {
        FakeHost host;
        ISCADAssistantAgent agent(&host);
        auto* be=new FakeBackend;
        agent.setBackend(be);
        be->failNext=true;

        QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
        QSignalSpy errors(&agent, &ISCADAssistantAgent::errorOccurred);
        agent.sendUserMessage("hello");
        QVERIFY(finished.wait(2000));
        QCOMPARE(finished[0][0].toString(), QString("error"));
        QCOMPARE(errors.size(), 1);
        // the failed prompt is not kept
        QCOMPARE(agent.history().size(), 0);
        QCOMPARE(host.endCount, 1);
    }


    void agentRefusal()
    {
        FakeHost host;
        ISCADAssistantAgent agent(&host);
        auto* be=new FakeBackend;
        agent.setBackend(be);
        auto r=textTurn("");
        r.stopReason="refusal";
        be->responses << r;

        QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
        agent.sendUserMessage("something");
        QVERIFY(finished.wait(2000));
        QCOMPARE(finished[0][0].toString(), QString("refusal"));
        QCOMPARE(agent.history().size(), 0);
    }


    void agentStepLimit()
    {
        FakeHost host;
        host.script="x=1;\n";
        ISCADAssistantAgent agent(&host);
        agent.setMaxSteps(3);
        auto* be=new FakeBackend;
        agent.setBackend(be);
        for (int i=0; i<5; ++i)
            be->responses << toolTurn({{"read_script", QJsonObject()}});

        QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
        agent.sendUserMessage("loop");
        QVERIFY(finished.wait(2000));
        QCOMPARE(finished[0][0].toString(), QString("max_steps"));
        QCOMPARE(be->requests.size(), 3);
        checkHistoryConsistency(agent.history());
    }


    void httpStreamingWithRetry()
    {
        FakeHttpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArray overloaded="{\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overl.\"}}";
        server.responses
            << QByteArray("HTTP/1.1 529 Overloaded\r\nContent-Type: application/json\r\nretry-after: 1\r\nContent-Length: ")
               +QByteArray::number(overloaded.size())+"\r\n\r\n"+overloaded
            << sseResponse(sampleStream);

        AnthropicConfig cfg;
        cfg.apiKey="sk-test";
        cfg.baseUrl=QUrl(QString("http://127.0.0.1:%1").arg(server.serverPort()));
        AnthropicBackend be(cfg);

        QSignalSpy done(&be, &LLMBackend::turnFinished);
        QSignalSpy failed(&be, &LLMBackend::turnFailed);
        QSignalSpy status(&be, &LLMBackend::statusMessage);
        QSignalSpy text(&be, &LLMBackend::textDelta);

        ChatMessage u; u.role=ChatMessage::User; u.text="hi";
        be.sendTurn("sys", {u}, ISCADAssistantAgent::toolDefinitions());
        QVERIFY(done.wait(10000));
        QCOMPARE(failed.size(), 0);
        QCOMPARE(status.size(), 1); // the retry
        QVERIFY(status[0][0].toString().contains("retrying in 1 s"));
        QCOMPARE(text.size(), 2);

        auto r=done[0][0].value<TurnResult>();
        QCOMPARE(r.message.toolCalls.size(), 1);

        QCOMPARE(server.requests.size(), 2);
        const auto& req=server.requests[1];
        QVERIFY(req.startsWith("POST /v1/messages "));
        QVERIFY(req.toLower().contains("x-api-key: sk-test"));
        QVERIFY(req.toLower().contains("anthropic-version: 2026-10-21"));
        // no fallback beta header for other endpoints
        QVERIFY(!req.toLower().contains("anthropic-beta"));
        auto body=QJsonDocument::fromJson(req.mid(req.indexOf("\r\n\r\n")+4)).object();
        QCOMPARE(body.value("messages").toArray().size(), 1);
    }


    void httpErrorNotRetried()
    {
        FakeHttpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArray err="{\"type\":\"error\",\"error\":{\"type\":\"authentication_error\",\"message\":\"invalid x-api-key\"}}";
        server.responses
            << QByteArray("HTTP/1.1 401 Unauthorized\r\nContent-Type: application/json\r\nContent-Length: ")
               +QByteArray::number(err.size())+"\r\n\r\n"+err;

        AnthropicConfig cfg;
        cfg.apiKey="wrong";
        cfg.baseUrl=QUrl(QString("http://127.0.0.1:%1").arg(server.serverPort()));
        AnthropicBackend be(cfg);
        QSignalSpy failed(&be, &LLMBackend::turnFailed);
        ChatMessage u; u.role=ChatMessage::User; u.text="hi";
        be.sendTurn("sys", {u}, {});
        QVERIFY(failed.wait(5000));
        QCOMPARE(failed[0][0].toString(), QString("HTTP 401, authentication_error: invalid x-api-key"));
        QCOMPARE(server.requests.size(), 1);
        QVERIFY(!be.isBusy());
    }


    void httpStreamTransport()
    {
        // chunked response, response header, request headers
        {
            FakeHttpServer server;
            QVERIFY(server.listen(QHostAddress::LocalHost));
            server.responses
                << QByteArray("HTTP/1.1 429 Too Many\r\nRetry-After: 7\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n"
                              "5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n");

            QNetworkRequest req(QUrl(QString("http://127.0.0.1:%1/x").arg(server.serverPort())));
            req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
            req.setRawHeader("x-test", "abc");
            auto* h=HttpStream::start("POST", req, "{\"a\":1}");
            QSignalSpy started(h, &HttpStream::responseStarted);
            QSignalSpy data(h, &HttpStream::dataReceived);
            QSignalSpy fin(h, &HttpStream::finished);
            QVERIFY(fin.wait(5000));
            QCOMPARE(started.size(), 1);
            QCOMPARE(started[0][0].toInt(), 429);
            QCOMPARE(started[0][1].toByteArray(), QByteArray("7"));
            QByteArray all;
            for (const auto& d: data)
                all+=d[0].toByteArray();
            QCOMPARE(all, QByteArray("hello world"));
            QCOMPARE(fin[0][0].value<HttpStream::Error>(), HttpStream::NoError);
            QVERIFY(h->isFinished());

            QCOMPARE(server.requests.size(), 1);
            const auto& r=server.requests[0];
            QVERIFY(r.startsWith("POST /x "));
            QVERIFY(r.toLower().contains("content-type: application/json"));
            QVERIFY(r.toLower().contains("x-test: abc"));
            QVERIFY(r.endsWith("{\"a\":1}"));
            delete h;
        }

        // connection refused
        {
            quint16 port;
            {
                QTcpServer s;
                QVERIFY(s.listen(QHostAddress::LocalHost));
                port=s.serverPort();
            }
            auto* h=HttpStream::start("GET", QNetworkRequest(QUrl(QString("http://127.0.0.1:%1/").arg(port))), {});
            QSignalSpy fin(h, &HttpStream::finished);
            QVERIFY(fin.wait(5000));
            QCOMPARE(fin[0][0].value<HttpStream::Error>(), HttpStream::ConnectionRefused);
            QVERIFY(!fin[0][1].toString().isEmpty());
            delete h;
        }

        // abort while the response is streaming
        {
            QTcpServer server;
            QList<QTcpSocket*> open;
            connect(&server, &QTcpServer::newConnection, &server, [&]()
            {
                auto* s=server.nextPendingConnection();
                open<<s;
                connect(s, &QTcpSocket::readyRead, s, [s]()
                {
                    s->readAll();
                    s->write("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n");
                    s->flush();
                });
            });
            QVERIFY(server.listen(QHostAddress::LocalHost));
            auto* h=HttpStream::start("GET", QNetworkRequest(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort()))), {});
            QSignalSpy data(h, &HttpStream::dataReceived);
            QSignalSpy fin(h, &HttpStream::finished);
            QVERIFY(data.wait(5000));
            h->abort();
            QVERIFY(!fin.wait(1500));
            delete h;
            // deleting a running request is safe as well
            auto* h2=HttpStream::start("GET", QNetworkRequest(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort()))), {});
            QSignalSpy data2(h2, &HttpStream::dataReceived);
            QVERIFY(data2.wait(5000));
            delete h2;
            QTest::qWait(1500);
        }
    }


    void missingApiKey()
    {
        AnthropicConfig cfg;
        AnthropicBackend be(cfg);
        QSignalSpy failed(&be, &LLMBackend::turnFailed);
        be.sendTurn("sys", {}, {});
        QVERIFY(failed.wait(1000));
        QVERIFY(failed[0][0].toString().contains("ANTHROPIC_API_KEY"));
    }


    void openaiStreamAccumulator()
    {
        SSEStreamParser p;
        OpenAICompatStreamAccumulator acc;
        QString text, thinking;
        acc.onText=[&](const QString& t) { text+=t; };
        acc.onThinking=[&](const QString& t) { thinking+=t; };
        for (int i=0; i<openaiStream.size(); i+=23)
            for (const auto& ev: p.feed(openaiStream.mid(i, 23)))
                acc.processEvent(ev);
        QCOMPARE(int(acc.status()), int(StreamAccumulator::Done));
        QCOMPARE(text, QString("I will edit."));
        QCOMPARE(thinking, QString("Think."));

        auto r=acc.result("openai-compat");
        QCOMPARE(r.stopReason, QString("tool_use"));
        QCOMPARE(r.model, QString("qwen3:32b"));
        QCOMPARE(r.usage.inputTokens, qint64(200));
        QCOMPARE(r.usage.cacheReadTokens, qint64(800));
        QCOMPARE(r.usage.outputTokens, qint64(50));
        QCOMPARE(r.message.toolCalls.size(), 2);
        QCOMPARE(r.message.toolCalls[0].id, QString("call_a"));
        QCOMPARE(r.message.toolCalls[0].name, QString("edit_script"));
        QCOMPARE(r.message.toolCalls[0].input.value("new_string").toString(), QString("L=2;"));
        QCOMPARE(r.message.toolCalls[1].name, QString("rebuild"));

        auto pc=r.message.providerContent.toObject();
        QCOMPARE(pc.value("role").toString(), QString("assistant"));
        QCOMPARE(pc.value("content").toString(), QString("I will edit."));
        QCOMPARE(pc.value("tool_calls").toArray().size(), 2);
        // reasoning is not sent back
        QVERIFY(!pc.contains("reasoning_content"));
    }


    void openaiStreamVariants()
    {
        // tool call reported with finish_reason "stop", no index, arguments as object,
        // stream closed without [DONE]
        QByteArray s=sseData({
            "{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"id\":\"x1\",\"function\":{\"name\":\"read_script\",\"arguments\":{\"from_line\":2}}}]},\"finish_reason\":null}]}",
            "{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"id\":\"x2\",\"function\":{\"name\":\"rebuild\",\"arguments\":\"\"}}]},\"finish_reason\":null}]}",
            "{\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"stop\"}]}"
        });
        SSEStreamParser p;
        OpenAICompatStreamAccumulator acc;
        for (const auto& ev: p.feed(s))
            acc.processEvent(ev);
        QCOMPARE(int(acc.status()), int(StreamAccumulator::InProgress));
        QCOMPARE(int(acc.finishStream()), int(StreamAccumulator::Done));
        auto r=acc.result("openai-compat");
        QCOMPARE(r.stopReason, QString("tool_use"));
        QCOMPARE(r.message.toolCalls.size(), 2);
        QCOMPARE(r.message.toolCalls[0].input.value("from_line").toInt(), 2);
        QCOMPARE(r.message.toolCalls[1].id, QString("x2"));
        QVERIFY(r.message.toolCalls[1].inputValid);
        // content is null for a pure tool call message
        QVERIFY(r.message.providerContent.toObject().value("content").isNull());

        // invalid arguments, truncated output
        QByteArray s2=sseData({
            "{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"y\",\"function\":{\"name\":\"edit_script\",\"arguments\":\"{\\\"old_str\"}}]},\"finish_reason\":\"length\"}]}",
            "[DONE]"
        });
        SSEStreamParser p2;
        OpenAICompatStreamAccumulator acc2;
        for (const auto& ev: p2.feed(s2))
            acc2.processEvent(ev);
        auto r2=acc2.result("openai-compat");
        QCOMPARE(r2.stopReason, QString("max_tokens"));
        QVERIFY(!r2.message.toolCalls[0].inputValid);

        // error in stream
        SSEStreamParser p3;
        OpenAICompatStreamAccumulator acc3;
        for (const auto& ev: p3.feed(sseData({"{\"error\":{\"message\":\"boom\",\"type\":\"server_error\"}}"})))
            acc3.processEvent(ev);
        QCOMPARE(int(acc3.status()), int(StreamAccumulator::Error));
        QCOMPARE(acc3.errorMessage(), QString("server_error: boom"));
    }


    void openaiRequestFormat()
    {
        OpenAICompatConfig cfg;
        cfg.model="qwen3:32b";

        QList<ChatMessage> h;
        ChatMessage u; u.role=ChatMessage::User; u.text="make a box";
        h<<u;

        // produced by another backend (Anthropic): converted from text and tool calls
        ChatMessage a; a.role=ChatMessage::Assistant;
        a.providerId="anthropic";
        a.providerContent=QJsonArray{ QJsonObject{{"type","thinking"},{"thinking","x"},{"signature","S"}} };
        a.text="Reading.";
        ToolCall tc; tc.id="toolu_1"; tc.name="read_script"; tc.input=QJsonObject{{"from_line",1}};
        a.toolCalls<<tc;
        h<<a;

        ChatMessage r; r.role=ChatMessage::User;
        r.toolResults<<ToolResult{"toolu_1", "failed", true};
        r.text="go on";
        h<<r;

        auto req=OpenAICompatBackend::buildRequest(cfg, "openai-compat", "SYS", h, ISCADAssistantAgent::toolDefinitions());
        QCOMPARE(req.value("model").toString(), QString("qwen3:32b"));
        QVERIFY(req.value("stream").toBool());
        QVERIFY(req.value("stream_options").toObject().value("include_usage").toBool());
        QVERIFY(!req.contains("max_tokens"));

        auto tools=req.value("tools").toArray();
        QCOMPARE(tools[0].toObject().value("type").toString(), QString("function"));
        QCOMPARE(tools[0].toObject().value("function").toObject().value("name").toString(), QString("read_script"));
        QVERIFY(tools[0].toObject().value("function").toObject().contains("parameters"));

        auto m=req.value("messages").toArray();
        QCOMPARE(m.size(), 5);
        QCOMPARE(m[0].toObject().value("role").toString(), QString("system"));
        QCOMPARE(m[1].toObject().value("role").toString(), QString("user"));
        auto am=m[2].toObject();
        QCOMPARE(am.value("role").toString(), QString("assistant"));
        QCOMPARE(am.value("content").toString(), QString("Reading."));
        auto tcf=am.value("tool_calls").toArray()[0].toObject().value("function").toObject();
        QCOMPARE(tcf.value("arguments").toString(), QString("{\"from_line\":1}"));
        QCOMPARE(m[3].toObject().value("role").toString(), QString("tool"));
        QCOMPARE(m[3].toObject().value("tool_call_id").toString(), QString("toolu_1"));
        QCOMPARE(m[3].toObject().value("content").toString(), QString("ERROR: failed"));
        QCOMPARE(m[4].toObject().value("content").toString(), QString("go on"));

        // and back: an OpenAI message in an Anthropic request
        ChatMessage o; o.role=ChatMessage::Assistant;
        o.providerId="openai-compat";
        o.providerContent=QJsonObject{{"role","assistant"}};
        o.toolCalls<<tc;
        QList<ChatMessage> h2{u, o, r};
        auto areq=AnthropicBackend::buildRequest(AnthropicConfig(), "anthropic", "S", h2, {});
        auto ac=areq.value("messages").toArray()[1].toObject().value("content").toArray();
        QCOMPARE(ac.size(), 1);
        QCOMPARE(ac[0].toObject().value("type").toString(), QString("tool_use"));
        QCOMPARE(ac[0].toObject().value("input").toObject().value("from_line").toInt(), 1);
    }


    void errorBodies()
    {
        QCOMPARE(StreamingHttpBackend::errorMessageFromBody(404, "{\"error\":\"model 'x' not found\"}"),
                 QString("HTTP 404: model 'x' not found"));
        QCOMPARE(StreamingHttpBackend::errorMessageFromBody(400, "{\"error\":{\"message\":\"bad\",\"type\":\"invalid_request_error\"}}"),
                 QString("HTTP 400, invalid_request_error: bad"));
        QCOMPARE(StreamingHttpBackend::errorMessageFromBody(502, ""), QString("HTTP 502"));
        QCOMPARE(StreamingHttpBackend::endpoint(QUrl("http://h:1/v1/"), "/models").toString(),
                 QString("http://h:1/v1/models"));
        QCOMPARE(OpenAICompatBackend::parseModelList("{\"object\":\"list\",\"data\":[{\"id\":\"b\"},{\"id\":\"a\"}]}"),
                 QStringList({"a","b"}));
    }


    void pricing()
    {
        auto p=AnthropicBackend::pricingOf("claude-opus-5-5");
        QVERIFY(p.known);
        Usage u;
        u.inputTokens=1000000; u.outputTokens=100000; u.cacheReadTokens=1000000; u.cacheWriteTokens=1000000;
        // 4 + 2 + 0.2 + 5
        QCOMPARE(p.cost(u), 11.2);
        QVERIFY(!AnthropicBackend::pricingOf("unknown-model").known);

        OpenAICompatConfig c;
        QVERIFY(!OpenAICompatBackend(c).pricing().known);
        c.priceInput=1;
        QVERIFY(OpenAICompatBackend(c).pricing().known);
    }


    void textToolCalls()
    {
        QList<ToolDefinition> tools{
            { "read_script", "read",
              QJsonObject{ {"type", "object"}, {"properties", QJsonObject{
                  {"from_line", QJsonObject{ {"type", "integer"} }},
                  {"to_line", QJsonObject{ {"type", "integer"} }} }} } },
            { "edit_script", "edit",
              QJsonObject{ {"type", "object"}, {"properties", QJsonObject{
                  {"old_string", QJsonObject{ {"type", "string"} }},
                  {"new_string", QJsonObject{ {"type", "string"} }} }} } }
        };

        // opening tool_call tag missing (as written by qwen3-coder), typed parameters
        QString t=
            "I will fix it.\n\n"
            "<function=edit_script>\n<parameter=old_string>\nSphere(R, O);\n</parameter>\n"
            "<parameter=new_string>\nSphere(O, 2*R);\n</parameter>\n</function>\n</tool_call>\n"
            "<tool_call>\n<function=read_script>\n<parameter=from_line>\n2\n</parameter>\n"
            "<parameter=to_line>\nx\n</parameter>\n</function>\n</tool_call>";
        auto calls=extractTextToolCalls(t, tools);
        QCOMPARE(calls.size(), 2);
        QCOMPARE(t, QString("I will fix it."));
        QCOMPARE(calls[0].name, QString("edit_script"));
        QCOMPARE(calls[0].input.value("old_string").toString(), QString("Sphere(R, O);"));
        QCOMPARE(calls[0].input.value("new_string").toString(), QString("Sphere(O, 2*R);"));
        QCOMPARE(calls[1].name, QString("read_script"));
        QVERIFY(calls[1].input.value("from_line").isDouble());
        QCOMPARE(calls[1].input.value("from_line").toInt(), 2);
        QCOMPARE(calls[1].input.value("to_line").toString(), QString("x")); // not convertible: kept as string

        // no parameters, truncated output
        QString t2="<function=rebuild>\n</function>\n<function=read_script>\n<parameter=from_line>\n3";
        auto c2=extractTextToolCalls(t2, tools);
        QCOMPARE(c2.size(), 2);
        QCOMPARE(c2[0].name, QString("rebuild"));
        QVERIFY(c2[0].input.isEmpty());
        QCOMPARE(c2[1].input.value("from_line").toInt(), 3);
        QVERIFY(t2.isEmpty());

        // plain text is left alone
        QString t3="The volume is 389.8 cm3 <b>.</b>";
        QVERIFY(extractTextToolCalls(t3, tools).isEmpty());
        QCOMPARE(t3, QString("The volume is 389.8 cm3 <b>.</b>"));
    }


    void jsonTextToolCalls()
    {
        QList<ToolDefinition> tools{
            { "write_script", "write",
              QJsonObject{ {"type", "object"}, {"properties", QJsonObject{
                  {"content", QJsonObject{ {"type", "string"} }} }} } },
            { "inspect_feature", "inspect",
              QJsonObject{ {"type", "object"}, {"properties", QJsonObject{
                  {"name", QJsonObject{ {"type", "string"} }} }} } }
        };

        // Devstral style: a bare JSON array, the content escaped twice
        QString t=
            "[{\"name\":\"write_script\",\"arguments\":{\"content\": \"L = 1;\\\\nb: Box(O, L*EX, EY, EZ);\\\\n\"}}]";
        auto calls=extractTextToolCalls(t, tools);
        QCOMPARE(calls.size(), 1);
        QCOMPARE(calls[0].name, QString("write_script"));
        QCOMPARE(calls[0].input.value("content").toString(), QString("L = 1;\nb: Box(O, L*EX, EY, EZ);\n"));
        QVERIFY(t.isEmpty());

        // with [TOOL_CALLS] token and text before, arguments as string, in a code fence
        QString t2=
            "Let me check.\n```json\n[TOOL_CALLS][{\"name\": \"inspect_feature\", "
            "\"arguments\": \"{\\\"name\\\": \\\"flange\\\"}\"}]\n```";
        auto c2=extractTextToolCalls(t2, tools);
        QCOMPARE(c2.size(), 1);
        QCOMPARE(c2[0].name, QString("inspect_feature"));
        QCOMPARE(c2[0].input.value("name").toString(), QString("flange"));
        QCOMPARE(t2, QString("Let me check."));

        // real line breaks are kept unchanged
        QString t3="{\"name\": \"write_script\", \"arguments\": {\"content\": \"a = 1;\\nx = '\\\\n';\"}}";
        auto c3=extractTextToolCalls(t3, tools);
        QCOMPARE(c3.size(), 1);
        QCOMPARE(c3[0].input.value("content").toString(), QString("a = 1;\nx = '\\n';"));

        // unknown tools and other JSON are left alone
        QString t4="Example: {\"name\": \"foo\", \"arguments\": {}} and {\"a\": 1}";
        QVERIFY(extractTextToolCalls(t4, tools).isEmpty());
        QCOMPARE(t4, QString("Example: {\"name\": \"foo\", \"arguments\": {}} and {\"a\": 1}"));
    }


    void agentReminders()
    {
        // script posted into the chat, then applied; rebuild missing; result not checked
        {
            FakeHost host;
            host.script="b: Box(O, EX, EY, EZ);\n";
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            agent.setBackend(be);
            be->responses
                << textTurn("I will change it:\n```\nb: Box(O, 2*EX, EY, EZ);\n```")
                << toolTurn({{"edit_script", QJsonObject{{"old_string","O, EX"},{"new_string","O, 2*EX"}}}})
                << textTurn("Done.")
                << toolTurn({{"inspect_feature", QJsonObject{{"name","b"}}}})
                << textTurn("Done, b is 2 long.");

            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            QSignalSpy reminders(&agent, &ISCADAssistantAgent::reminderSent);
            agent.sendUserMessage("make b longer");
            QVERIFY(finished.wait(2000));
            QCOMPARE(finished[0][0].toString(), QString("end_turn"));
            QCOMPARE(reminders.size(), 2);
            QCOMPARE(reminders[0][0].toString(), QString("apply"));
            // edited but not rebuilt: the agent rebuilds and asks to check the result
            QCOMPARE(reminders[1][0].toString(), QString("autorebuild"));
            QVERIFY(reminders[1][1].toString().contains("built successfully"));
            QVERIFY(reminders[1][1].toString().contains("inspect_feature"));
            QCOMPARE(host.rebuildCount, 1);
            QCOMPARE(host.script, QString("b: Box(O, 2*EX, EY, EZ);\n"));
            QVERIFY(be->responses.isEmpty());
            const auto& h=agent.history();
            checkHistoryConsistency(h);
            QVERIFY(h[2].text.startsWith("[Automatic message from ISCAD"));
        }

        // announced step without tool call; each kind only once; failed rebuild
        {
            FakeHost host;
            host.script="b: Box(O, EX, EY, EZ);\n";
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            agent.setBackend(be);
            be->responses
                << textTurn("The script has an error. I'll fix it now.")
                << toolTurn({{"edit_script", QJsonObject{{"old_string","Box"},{"new_string","Boxx"}}},
                             {"rebuild", QJsonObject()}})
                << textTurn("Fixed.")
                << textTurn("I cannot fix it.");
            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            QSignalSpy reminders(&agent, &ISCADAssistantAgent::reminderSent);
            agent.sendUserMessage("fix it");
            QVERIFY(finished.wait(2000));
            QCOMPARE(finished[0][0].toString(), QString("end_turn"));
            QCOMPARE(reminders.size(), 2);
            QCOMPARE(reminders[0][0].toString(), QString("announce"));
            QCOMPARE(reminders[1][0].toString(), QString("rebuild"));
            QVERIFY(reminders[1][1].toString().contains("failed"));
            checkHistoryConsistency(agent.history());
        }

        // edits without rebuild, the automatic rebuild fails twice, then the model gives up
        {
            FakeHost host;
            host.script="b: Box(O, EX, EY, EZ);\n";
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            agent.setBackend(be);
            be->responses
                << toolTurn({{"edit_script", QJsonObject{{"old_string","Box"},{"new_string","Boxx"}}}})
                << textTurn("Done.")
                << toolTurn({{"edit_script", QJsonObject{{"old_string","EY"},{"new_string","2*EY"}}}})
                << textTurn("Fixed.")
                << textTurn("Fixed!")
                << textTurn("I cannot fix it.");
            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            QSignalSpy reminders(&agent, &ISCADAssistantAgent::reminderSent);
            agent.sendUserMessage("change it");
            QVERIFY(finished.wait(2000));
            QCOMPARE(finished[0][0].toString(), QString("end_turn"));
            QCOMPARE(reminders.size(), 3);
            QCOMPARE(reminders[0][0].toString(), QString("autorebuild"));
            QVERIFY(reminders[0][1].toString().contains("unknown command Boxx"));
            QCOMPARE(reminders[1][0].toString(), QString("autorebuild"));
            QCOMPARE(reminders[2][0].toString(), QString("rebuild"));
            QCOMPARE(host.rebuildCount, 2);
            QVERIFY(be->responses.isEmpty());
            checkHistoryConsistency(agent.history());
        }

        // the model only rebuilt the user's broken script and stops
        {
            FakeHost host;
            host.script="b: Boxx(O, EX, EY, EZ);\n";
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            agent.setBackend(be);
            be->responses
                << toolTurn({{"rebuild", QJsonObject()}})
                << textTurn("There is an error.")
                << toolTurn({{"edit_script", QJsonObject{{"old_string","Boxx"},{"new_string","Box"}}},
                             {"rebuild", QJsonObject()},
                             {"inspect_feature", QJsonObject{{"name","b"}}}})
                << textTurn("Fixed.")
                // an inspection without expected values does not count as a check
                << toolTurn({{"inspect_feature", QJsonObject{{"name","b"},{"expected_n_solids",1}}}})
                << textTurn("Fixed and checked.");
            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            QSignalSpy reminders(&agent, &ISCADAssistantAgent::reminderSent);
            agent.sendUserMessage("fix it");
            QVERIFY(finished.wait(2000));
            QCOMPARE(reminders.size(), 2);
            QCOMPARE(reminders[0][0].toString(), QString("rebuild"));
            QCOMPARE(reminders[1][0].toString(), QString("verify"));
            QCOMPARE(host.script, QString("b: Box(O, EX, EY, EZ);\n"));
            QVERIFY(be->responses.isEmpty());
        }

        // checked with expected values: no verify reminder
        {
            FakeHost host;
            host.script="b: Box(O, EX, EY, EZ);\n";
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            agent.setBackend(be);
            be->responses
                << toolTurn({{"edit_script", QJsonObject{{"old_string","O, EX"},{"new_string","O, 2*EX"}}},
                             {"rebuild", QJsonObject()},
                             {"inspect_feature", QJsonObject{{"name","b"},{"expected_volume",10.0}}}})
                << textTurn("Done.");
            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            QSignalSpy reminders(&agent, &ISCADAssistantAgent::reminderSent);
            agent.sendUserMessage("make b longer");
            QVERIFY(finished.wait(2000));
            QCOMPARE(reminders.size(), 0);
        }

        // questions without changes need no reminders; reminders can be disabled
        {
            FakeHost host;
            host.script="b: Box(O, EX, EY, EZ);\n";
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            agent.setBackend(be);
            be->responses
                << toolTurn({{"inspect_feature", QJsonObject{{"name","b"}}}})
                << textTurn("The volume is 10 mm3.");
            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            QSignalSpy reminders(&agent, &ISCADAssistantAgent::reminderSent);
            agent.sendUserMessage("volume?");
            QVERIFY(finished.wait(2000));
            QCOMPARE(reminders.size(), 0);

            agent.setRemindersEnabled(false);
            be->responses << textTurn("Like this:\n```\nb: Box(O, 2*EX, EY, EZ);\n```");
            agent.sendUserMessage("make it longer");
            QVERIFY(finished.wait(2000));
            QCOMPARE(finished.size(), 2);
            QCOMPARE(reminders.size(), 0);
        }
    }


    void openaiTextToolCallFallback()
    {
        QByteArray s=sseData({
            "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Let me read.\\n\\n<function=read_script>\\n\"},\"finish_reason\":null}]}",
            "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"<parameter=from_line>\\n4\\n</parameter>\\n</function>\\n</tool_call>\"},\"finish_reason\":\"stop\"}]}",
            "[DONE]" });
        SSEStreamParser p;
        OpenAICompatStreamAccumulator acc(ISCADAssistantAgent::toolDefinitions());
        for (const auto& ev: p.feed(s))
            acc.processEvent(ev);
        QCOMPARE(int(acc.status()), int(StreamAccumulator::Done));
        auto r=acc.result("openai-compat");
        QCOMPARE(r.stopReason, QString("tool_use"));
        QCOMPARE(r.message.text, QString("Let me read."));
        QCOMPARE(r.message.toolCalls.size(), 1);
        QCOMPARE(r.message.toolCalls[0].name, QString("read_script"));
        QVERIFY(r.message.toolCalls[0].inputValid);
        QCOMPARE(r.message.toolCalls[0].input.value("from_line").toInt(), 4);
        // replayed as a regular tool call
        auto pc=r.message.providerContent.toObject();
        QCOMPARE(pc.value("content").toString(), QString("Let me read."));
        QCOMPARE(pc.value("tool_calls").toArray().size(), 1);

        // mixed: the server recognized only the second call, the first one stayed in the text
        QByteArray s2=sseData({
            "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Fix.\\n<function=edit_script>\\n<parameter=old_string>\\na\\n</parameter>\\n<parameter=new_string>\\nb\\n</parameter>\\n</function>\\n</tool_call>\"},\"finish_reason\":null}]}",
            "{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_x\",\"function\":{\"name\":\"rebuild\",\"arguments\":\"{}\"}}]},\"finish_reason\":\"tool_calls\"}]}",
            "[DONE]" });
        SSEStreamParser p2;
        OpenAICompatStreamAccumulator acc2(ISCADAssistantAgent::toolDefinitions());
        for (const auto& ev: p2.feed(s2))
            acc2.processEvent(ev);
        auto r2=acc2.result("openai-compat");
        QCOMPARE(r2.message.text, QString("Fix."));
        QCOMPARE(r2.message.toolCalls.size(), 2);
        QCOMPARE(r2.message.toolCalls[0].name, QString("edit_script"));
        QCOMPARE(r2.message.toolCalls[0].input.value("new_string").toString(), QString("b"));
        QCOMPARE(r2.message.toolCalls[1].name, QString("rebuild"));
        QCOMPARE(r2.message.toolCalls[1].id, QString("call_x"));
        QCOMPARE(r2.message.providerContent.toObject().value("tool_calls").toArray().size(), 2);
    }


    void openaiToolParserErrorFallback()
    {
        FakeHttpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArray err="{\"error\":{\"message\":\"XML syntax error on line 3: unexpected EOF\",\"type\":\"api_error\"}}";
        server.responses
            << QByteArray("HTTP/1.1 500 Internal Server Error\r\nContent-Type: application/json\r\nContent-Length: ")
               +QByteArray::number(err.size())+"\r\n\r\n"+err
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"<function=rebuild>\\n</function>\\n</tool_call>\"},\"finish_reason\":\"stop\"}]}",
                   "[DONE]" }));

        OpenAICompatConfig cfg;
        cfg.baseUrl=QUrl(QString("http://127.0.0.1:%1/v1").arg(server.serverPort()));
        cfg.model="qwen3-coder:30b";
        OpenAICompatBackend be(cfg);

        QSignalSpy done(&be, &LLMBackend::turnFinished);
        QSignalSpy failed(&be, &LLMBackend::turnFailed);
        ChatMessage u; u.role=ChatMessage::User; u.text="rebuild";
        be.sendTurn("SYS", {u}, ISCADAssistantAgent::toolDefinitions());
        QVERIFY(done.wait(10000));
        QCOMPARE(failed.size(), 0);
        auto r=done[0][0].value<TurnResult>();
        QCOMPARE(r.message.toolCalls.size(), 1);
        QCOMPARE(r.message.toolCalls[0].name, QString("rebuild"));

        QCOMPARE(server.requests.size(), 2);
        auto body1=QJsonDocument::fromJson(server.requests[0].mid(server.requests[0].indexOf("\r\n\r\n")+4)).object();
        auto body2=QJsonDocument::fromJson(server.requests[1].mid(server.requests[1].indexOf("\r\n\r\n")+4)).object();
        QVERIFY(body1.contains("tools"));
        QVERIFY(!body2.contains("tools"));
        QString sys=body2.value("messages").toArray()[0].toObject().value("content").toString();
        QVERIFY(sys.startsWith("SYS"));
        QVERIFY(sys.contains("<function=TOOL_NAME>"));
        QVERIFY(sys.contains("- rebuild:"));
        QVERIFY(r.alternativeRequest);

        // other HTTP 500 errors: normal retries, tools stay in the request
        FakeHttpServer server2;
        QVERIFY(server2.listen(QHostAddress::LocalHost));
        server2.responses
            << QByteArray("HTTP/1.1 500 X\r\nretry-after: 1\r\nContent-Length: 0\r\n\r\n")
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"ok\"},\"finish_reason\":\"stop\"}]}",
                   "[DONE]" }));
        cfg.baseUrl=QUrl(QString("http://127.0.0.1:%1/v1").arg(server2.serverPort()));
        OpenAICompatBackend be2(cfg);
        QSignalSpy done2(&be2, &LLMBackend::turnFinished);
        be2.sendTurn("SYS", {u}, ISCADAssistantAgent::toolDefinitions());
        QVERIFY(done2.wait(10000));
        QCOMPARE(server2.requests.size(), 2);
        auto body3=QJsonDocument::fromJson(server2.requests[1].mid(server2.requests[1].indexOf("\r\n\r\n")+4)).object();
        QVERIFY(body3.contains("tools"));
        QVERIFY(!done2[0][0].value<TurnResult>().alternativeRequest);
        // gpt-oss on Ollama: reasoning text in the tool call arguments -> the call is recovered
        // from the error message, without another request
        FakeHttpServer server3;
        QVERIFY(server3.listen(QHostAddress::LocalHost));
        QJsonObject eo{{"error", QJsonObject{{"type","api_error"}, {"message",
            "error parsing tool call: raw='We should check. Volume 200*100*10 - 4*pi*36*10 = 195476. "
            "Let's run inspect.{\"name\":\"plate\",\"expected_volume\":195476,\"expected_bbox_size\":[200,100,10]}', "
            "err=invalid character 'W' looking for beginning of value"}}}};
        QByteArray err3=QJsonDocument(eo).toJson(QJsonDocument::Compact);
        server3.responses
            << QByteArray("HTTP/1.1 500 Internal Server Error\r\nContent-Type: application/json\r\nContent-Length: ")
               +QByteArray::number(err3.size())+"\r\n\r\n"+err3;
        cfg.baseUrl=QUrl(QString("http://127.0.0.1:%1/v1").arg(server3.serverPort()));
        OpenAICompatBackend be3(cfg);
        QSignalSpy done3(&be3, &LLMBackend::turnFinished);
        QSignalSpy failed3(&be3, &LLMBackend::turnFailed);
        be3.sendTurn("SYS", {u}, ISCADAssistantAgent::toolDefinitions());
        QVERIFY(done3.wait(10000));
        QCOMPARE(failed3.size(), 0);
        QCOMPARE(server3.requests.size(), 1);
        auto r3=done3[0][0].value<TurnResult>();
        QCOMPARE(r3.stopReason, QString("tool_use"));
        QCOMPARE(r3.message.toolCalls.size(), 1);
        QCOMPARE(r3.message.toolCalls[0].name, QString("inspect_feature"));
        QCOMPARE(r3.message.toolCalls[0].input.value("expected_volume").toDouble(), 195476.);
    }


    void streamEndedRetried()
    {
        // the first response stream breaks off (no finish_reason, no [DONE]): the request is sent again
        FakeHttpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        server.responses
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"partial\"},\"finish_reason\":null}]}" }))
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"complete\"},\"finish_reason\":\"stop\"}]}",
                   "[DONE]" }));
        OpenAICompatConfig cfg;
        cfg.baseUrl=QUrl(QString("http://127.0.0.1:%1/v1").arg(server.serverPort()));
        cfg.model="m";
        OpenAICompatBackend be(cfg);
        QSignalSpy done(&be, &LLMBackend::turnFinished);
        QSignalSpy failed(&be, &LLMBackend::turnFailed);
        ChatMessage u; u.role=ChatMessage::User; u.text="hi";
        be.sendTurn("SYS", {u}, {});
        QVERIFY(done.wait(15000));
        QCOMPARE(failed.size(), 0);
        QCOMPARE(server.requests.size(), 2);
        QCOMPARE(done[0][0].value<TurnResult>().message.text, QString("complete"));
    }


    void parseErrorAfterContentRestarted()
    {
        // llama.cpp server could not parse the model output after streaming a part:
        // the response is requested again, the partial output is void
        FakeHttpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        server.responses
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"reasoning_content\":\"We need\"},\"finish_reason\":null}]}",
                   "{\"error\":{\"code\":500,\"message\":\"Failed to parse input at pos 18: <|channel|>x\",\"type\":\"server_error\"}}" }))
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"complete\"},\"finish_reason\":\"stop\"}]}",
                   "[DONE]" }));
        OpenAICompatConfig cfg;
        cfg.baseUrl=QUrl(QString("http://127.0.0.1:%1/v1").arg(server.serverPort()));
        cfg.model="m";
        OpenAICompatBackend be(cfg);
        QSignalSpy done(&be, &LLMBackend::turnFinished);
        QSignalSpy failed(&be, &LLMBackend::turnFailed);
        QSignalSpy restarted(&be, &LLMBackend::turnRestarted);
        ChatMessage u; u.role=ChatMessage::User; u.text="hi";
        be.sendTurn("SYS", {u}, {});
        QVERIFY(done.wait(15000));
        QCOMPARE(failed.size(), 0);
        QCOMPARE(restarted.size(), 1);
        QVERIFY(restarted[0][0].toString().contains("Failed to parse input"));
        QCOMPARE(server.requests.size(), 2);
        QCOMPARE(done[0][0].value<TurnResult>().message.text, QString("complete"));

        // parse error before any content: repeated as well, nothing to void
        server.responses
            << sseResponse(sseData({
                   "{\"error\":{\"code\":500,\"message\":\"Failed to parse input at pos 18: <|channel|>x\",\"type\":\"server_error\"}}" }))
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"again\"},\"finish_reason\":\"stop\"}]}",
                   "[DONE]" }));
        be.sendTurn("SYS", {u}, {});
        QVERIFY(done.wait(15000));
        QCOMPARE(failed.size(), 0);
        QCOMPARE(restarted.size(), 1);
        QCOMPARE(server.requests.size(), 4);
        QCOMPARE(done[1][0].value<TurnResult>().message.text, QString("again"));

        // other errors after content still fail the turn
        server.responses
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"x\"},\"finish_reason\":null}]}",
                   "{\"error\":{\"message\":\"out of memory\",\"type\":\"server_error\"}}" }));
        be.sendTurn("SYS", {u}, {});
        QVERIFY(failed.wait(15000));
        QCOMPARE(restarted.size(), 1);
    }


    void recoverToolCall()
    {
        auto tools=ISCADAssistantAgent::toolDefinitions();
        auto body=[](const QString& raw)
        {
            QJsonObject eo{{"error", QJsonObject{{"message",
                "error parsing tool call: raw='"+raw+"', err=invalid character"}}}};
            return QJsonDocument(eo).toJson();
        };
        TextToolCall c;
        QVERIFY(recoverToolCallFromError(body("Write it.{\"content\":\"a = {1};\"}"), tools, c));
        QCOMPARE(c.name, QString("write_script"));
        QCOMPARE(c.input.value("content").toString(), QString("a = {1};"));
        QVERIFY(recoverToolCallFromError(body("x {\"old_string\":\"a\",\"new_string\":\"b\"}"), tools, c));
        QCOMPARE(c.name, QString("edit_script"));
        // ambiguous: name only (inspect_feature, command_help, read_library_model)
        QVERIFY(!recoverToolCallFromError(body("x {\"name\":\"plate\"}"), tools, c));
        // empty arguments, unknown parameter, no JSON at the end, other errors
        QVERIFY(!recoverToolCallFromError(body("x {}"), tools, c));
        QVERIFY(!recoverToolCallFromError(body("x {\"foo\":1}"), tools, c));
        QVERIFY(!recoverToolCallFromError(body("{\"content\":\"a\"} and more text"), tools, c));
        QVERIFY(!recoverToolCallFromError(QByteArray("{\"error\":{\"message\":\"XML syntax error\"}}"), tools, c));
    }


    void referenceSections()
    {
        const QString doc=
            "# Doc\n\nintro\n\n## Basic Concept\n\ntext\n\n```cpp\n# comment in code\n## not a heading\n```\n\n"
            "### Scalars\n\ns text\n\n## Edges\n\ne\n\n#### Line\n\nl\n\n#### Arc\n\na\n";
        auto secs=splitMarkdownSections(doc);
        QCOMPARE(secs.size(), 5);
        QCOMPARE(secs[0].title, QString("Basic Concept"));
        QVERIFY(secs[0].text.contains("# comment in code"));
        QVERIFY(secs[0].text.contains("s text")); // with subsections
        QVERIFY(!secs[0].text.contains("Edges"));
        QCOMPARE(secs[1].path, QString("Doc > Basic Concept > Scalars"));
        QCOMPARE(secs[3].path, QString("Doc > Edges > Line"));
        QCOMPARE(secs[3].text, QString("#### Line\n\nl"));

        ReferenceIndex idx;
        idx.addDocument(doc);
        idx.addDocument("# Ref\n\n## Edges\n\nmore edges\n");

        auto r=idx.lookup("edges"); // in both documents
        QCOMPARE(r.sections.size(), 2);
        r=idx.lookup("Doc > Edges");
        QCOMPARE(r.sections.size(), 1);
        QVERIFY(r.sections[0]->text.contains("#### Arc"));
        r=idx.lookup("Edges > Line"); // path without document title
        QCOMPARE(r.sections.size(), 1);
        r=idx.lookup("## scal"); // partial, heading marks tolerated
        QCOMPARE(r.sections.size(), 1);
        QCOMPARE(r.sections[0]->title, QString("Scalars"));
        r=idx.lookup("a"); // ambiguous
        QVERIFY(r.sections.isEmpty());
        QCOMPARE(r.candidates.size(), 3);
        r=idx.lookup("xyz");
        QVERIFY(r.sections.isEmpty() && r.candidates.isEmpty());

        QString toc=idx.tableOfContents();
        QVERIFY(toc.contains("# Doc\n- Basic Concept\n  - Scalars\n- Edges: Line, Arc\n# Ref\n- Edges\n"));

        ReferenceIndex idx2;
        idx2.addDocument(doc, {"edges"});
        QCOMPARE(idx2.sections().size(), 2);
        QVERIFY(idx2.lookup("Line").sections.isEmpty());
    }


    void readReferenceTool()
    {
        FakeHost host;
        ISCADAssistantAgent agent(&host);
        auto hasTool=[&]() { for (const auto& t: agent.tools()) if (t.name=="read_reference") return true; return false; };
        QVERIFY(!hasTool());

        QList<ToolResult> res;
        auto collect=[&](const ToolResult& r) { res.append(r); };
        ToolCall tc;
        tc.id="r1";
        tc.name="read_reference";
        tc.input={{"section", "Scalars"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("not available"));

        auto idx=std::make_shared<ReferenceIndex>();
        idx->addDocument("# Doc\n\n## Scalars\n\ns text\n\n## Edges\n\ne text\n");
        idx->addDocument("# Ref\n\n## Edges\n\nmore edges\n");
        agent.setReferenceIndex(idx);
        QVERIFY(hasTool());
        agent.setDisabledTools({"view_model"}); // stays available
        QVERIFY(hasTool());

        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QCOMPARE(res.last().content, QString("## Scalars\n\ns text"));

        tc.input={{"section", "Edges"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QVERIFY(res.last().content.contains("[Doc > Edges]\n## Edges\n\ne text"));
        QVERIFY(res.last().content.contains("[Ref > Edges]\n## Edges\n\nmore edges"));

        tc.input={{"section", "e"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("matches several sections"));

        tc.input={{"section", "Faces"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("There is no section"));
        QVERIFY(res.last().content.contains("- Scalars"));

        // empty index: tool not offered
        agent.setReferenceIndex(std::make_shared<ReferenceIndex>());
        QVERIFY(!hasTool());
    }


    void contextWarning()
    {
        auto withUsage=[](TurnResult t, qint64 in, qint64 cached)
        {
            t.usage.inputTokens=in;
            t.usage.cacheReadTokens=cached;
            return t;
        };

        // truncation detected by a shrinking input (context length unknown)
        {
            FakeHost host;
            host.script="x=1;\n";
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            agent.setBackend(be);
            be->responses
                << withUsage(toolTurn({{"read_script", QJsonObject()}}), 1000, 0)
                << withUsage(toolTurn({{"read_script", QJsonObject()}}), 200, 1000)
                << withUsage(toolTurn({{"read_script", QJsonObject()}}), 100, 800)
                << withUsage(textTurn("done"), 100, 850);
            QSignalSpy warn(&agent, &ISCADAssistantAgent::contextWarning);
            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            agent.sendUserMessage("go");
            QVERIFY(finished.wait(2000));
            QCOMPARE(warn.size(), 1); // once per request
            QVERIFY(warn[0][0].toString().contains("900 instead of at least 1200"));
            QCOMPARE(agent.maxPromptTokens(), qint64(1200));

            // next request of the conversation: warned again
            be->responses << withUsage(textTurn("ok"), 50, 900);
            agent.sendUserMessage("more");
            QVERIFY(finished.wait(2000));
            QCOMPARE(warn.size(), 2);
            QCOMPARE(agent.maxPromptTokens(), qint64(950));

            // new conversation: no warning
            agent.clearConversation();
            be->responses << withUsage(textTurn("ok"), 300, 0);
            agent.sendUserMessage("new");
            QVERIFY(finished.wait(2000));
            QCOMPARE(warn.size(), 2);
        }

        // a shorter input with an alternative request format (tools in the text) is no truncation
        {
            FakeHost host;
            host.script="x=1;\n";
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            agent.setBackend(be);
            auto alt=withUsage(toolTurn({{"read_script", QJsonObject()}}), 900, 0);
            alt.alternativeRequest=true;
            be->responses
                << withUsage(toolTurn({{"read_script", QJsonObject()}}), 1000, 0)
                << alt
                << withUsage(textTurn("done"), 100, 1100);
            QSignalSpy warn(&agent, &ISCADAssistantAgent::contextWarning);
            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            agent.sendUserMessage("go");
            QVERIFY(finished.wait(2000));
            QCOMPARE(warn.size(), 0);
        }

        // close to the configured context length
        {
            FakeHost host;
            host.script="x=1;\n";
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            be->ctxLen=1000;
            agent.setBackend(be);
            be->responses
                << withUsage(toolTurn({{"read_script", QJsonObject()}}), 500, 0)
                << withUsage(toolTurn({{"read_script", QJsonObject()}}), 50, 800)
                << withUsage(toolTurn({{"read_script", QJsonObject()}}), 50, 900)
                << withUsage(textTurn("done"), 10, 960)
                ;
            QSignalSpy warn(&agent, &ISCADAssistantAgent::contextWarning);
            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            agent.sendUserMessage("go");
            QVERIFY(finished.wait(2000));
            QCOMPARE(warn.size(), 1);
            QVERIFY(warn[0][0].toString().contains("950 of 1000 tokens"));
        }

        // usage not reported: nothing
        {
            FakeHost host;
            ISCADAssistantAgent agent(&host);
            auto* be=new FakeBackend;
            be->ctxLen=10;
            agent.setBackend(be);
            be->responses << textTurn("a");
            QSignalSpy warn(&agent, &ISCADAssistantAgent::contextWarning);
            QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
            agent.sendUserMessage("go");
            QVERIFY(finished.wait(2000));
            QCOMPARE(warn.size(), 0);
        }
    }


    void openaiAgentOverHttp()
    {
        FakeHttpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        server.responses
            << QByteArray("HTTP/1.1 503 Busy\r\nContent-Length: 0\r\nretry-after: 1\r\n\r\n")
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"c1\",\"function\":{\"name\":\"edit_script\",\"arguments\":\"{\\\"old_string\\\":\\\"L=1;\\\",\\\"new_string\\\":\\\"L=2;\\\"}\"}}]},\"finish_reason\":\"tool_calls\"}]}",
                   "[DONE]" }))
            << sseResponse(sseData({
                   "{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Done.\"},\"finish_reason\":\"stop\"}]}",
                   "[DONE]" }));

        OpenAICompatConfig cfg;
        cfg.baseUrl=QUrl(QString("http://127.0.0.1:%1/v1").arg(server.serverPort()));
        cfg.model="local-model";
        cfg.apiKey="secret";

        FakeHost host;
        host.script="L=1;\n";
        ISCADAssistantAgent agent(&host);
        agent.setRemindersEnabled(false);
        agent.setSystemPrompt("SYS");
        agent.setBackend(new OpenAICompatBackend(cfg));

        QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
        agent.sendUserMessage("set L to 2");
        QVERIFY(finished.wait(10000));
        QCOMPARE(finished[0][0].toString(), QString("end_turn"));
        QCOMPARE(host.script, QString("L=2;\n"));

        QCOMPARE(server.requests.size(), 3);
        const auto& req=server.requests[2];
        QVERIFY(req.startsWith("POST /v1/chat/completions "));
        QVERIFY(req.toLower().contains("authorization: bearer secret"));
        auto body=QJsonDocument::fromJson(req.mid(req.indexOf("\r\n\r\n")+4)).object();
        auto msgs=body.value("messages").toArray();
        // system, user, assistant (tool call), tool result
        QCOMPARE(msgs.size(), 4);
        QCOMPARE(msgs[3].toObject().value("role").toString(), QString("tool"));
        QCOMPARE(msgs[3].toObject().value("tool_call_id").toString(), QString("c1"));
        checkHistoryConsistency(agent.history());
    }


    void agentInspectionTools()
    {
        FakeHost host;
        host.script="b: Box(O, EX, EY, EZ);\n";
        ISCADAssistantAgent agent(&host);
        QList<ToolResult> res;
        auto collect=[&](const ToolResult& r) { res<<r; };
        QSignalSpy images(&agent, &ISCADAssistantAgent::toolImageProduced);

        ToolCall tc; tc.id="1";
        tc.name="list_symbols";
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QVERIFY(res.last().content.contains("L = 10"));
        QVERIFY(res.last().content.contains("X = (not evaluated)"));
        QVERIFY(res.last().content.contains("later (not built)"));

        tc.name="inspect_feature";
        tc.input={{"name","b"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QVERIFY(res.last().content.contains("Volume: 10"));
        QVERIFY(res.last().content.contains("size [1, 2, 5]"));
        QVERIFY(res.last().content.contains("Scalars (b$<name>): L1=1"));

        // comparison with expected values
        tc.input={{"name","b"}, {"expected_volume", 10.02}, {"expected_bbox_size", QJsonArray{1, 2, 6}},
                  {"expected_n_solids", 1}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QVERIFY(res.last().content.contains("- volume: 10, expected 10.02, -0.2 % -> OK"));
        QVERIFY(res.last().content.contains("- bounding box size y: 2, expected 2"));
        QVERIFY(res.last().content.contains("- bounding box size z: 5, expected 6, -16.7 % -> DIFFERENT"));
        QVERIFY(res.last().content.contains("- number of solids: 1, expected 1"));
        QVERIFY(res.last().content.contains("Some values differ"));
        tc.input={{"name","b"}, {"expected_bbox_min", QJsonArray{0, 0, 0}}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().content.contains("All checked values match."));
        tc.input={{"name","b"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().content.contains("Comparison"));
        // 0 is a placeholder for unknown values
        tc.input={{"name","b"}, {"expected_volume", 0}, {"expected_n_solids", 0}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().content.contains("Comparison"));

        tc.input={{"name","x"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);

        // selection preview
        tc.name="test_selection";
        tc.input={{"feature","b"}, {"entity","edges"}, {"rule","'isLine'"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QCOMPARE(host.lastRule, QString("isLine")); // quotes removed
        QVERIFY(res.last().content.contains("b?edges('isLine') selects 2 of 12 edges."));
        QVERIFY(res.last().content.contains("#1 line, center [0, 0, 2.5], length 5, direction [0, 0, 1]"));
        QVERIFY(res.last().content.contains("#7 circle, center [1, 1, 0], length 6.28, radius 1, axis [0, 0, 1]"));
        tc.input={{"feature","b"}, {"entity","faces"}, {"rule","bad"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("parsing of filtering expression"));
        tc.input={{"feature","b"}, {"entity","solids"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);

        tc.name="view_model";
        tc.input={{"highlight","b"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QCOMPARE(host.lastDirection, QString("iso"));
        QCOMPARE(host.lastHighlight, QString("b"));
        QCOMPARE(res.last().images.size(), 1);
        QCOMPARE(res.last().images[0].mediaType, QString("image/png"));
        QCOMPARE(images.size(), 1);

        tc.input={{"direction","sideways"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);

        // disabled for models without image input
        agent.setDisabledTools({"view_model"});
        for (const auto& t: agent.tools())
            QVERIFY(t.name!="view_model");
        // -2: view_model and read_reference (no reference index set)
        QCOMPARE(agent.tools().size(), ISCADAssistantAgent::toolDefinitions().size()-2);
        tc.input={{"direction","top"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("not available"));
        QCOMPARE(host.lastDirection, QString("iso"));
    }


    void imagesInRequests()
    {
        ChatMessage u; u.role=ChatMessage::User; u.text="look";
        ChatMessage a; a.role=ChatMessage::Assistant;
        ToolCall tc; tc.id="t1"; tc.name="view_model";
        a.toolCalls<<tc;
        ChatMessage r; r.role=ChatMessage::User;
        ToolResult tr{"t1", "View: iso", false, {ToolImage{"image/png", QByteArray("PNGDATA")}}};
        r.toolResults<<tr;
        r.text="and now?";
        QList<ChatMessage> h{u, a, r};

        // Anthropic: image inside the tool result
        auto areq=AnthropicBackend::buildRequest(AnthropicConfig(), "anthropic", "S", h, {});
        auto ac=areq.value("messages").toArray()[2].toObject().value("content").toArray();
        auto trc=ac[0].toObject().value("content").toArray();
        QCOMPARE(trc.size(), 2);
        QCOMPARE(trc[0].toObject().value("text").toString(), QString("View: iso"));
        auto src=trc[1].toObject().value("source").toObject();
        QCOMPARE(trc[1].toObject().value("type").toString(), QString("image"));
        QCOMPARE(src.value("media_type").toString(), QString("image/png"));
        QCOMPARE(QByteArray::fromBase64(src.value("data").toString().toLatin1()), QByteArray("PNGDATA"));

        // OpenAI compatible: tool message (text) followed by a user message with the image
        OpenAICompatConfig oc; oc.model="m";
        auto oreq=OpenAICompatBackend::buildRequest(oc, "openai-compat", "S", h, {});
        auto om=oreq.value("messages").toArray();
        QCOMPARE(om.size(), 5); // system, user, assistant, tool, user(image+text)
        QCOMPARE(om[3].toObject().value("role").toString(), QString("tool"));
        QVERIFY(om[3].toObject().value("content").toString().contains("1 image(s) attached"));
        auto parts=om[4].toObject().value("content").toArray();
        QCOMPARE(om[4].toObject().value("role").toString(), QString("user"));
        QCOMPARE(parts[1].toObject().value("type").toString(), QString("image_url"));
        QCOMPARE(parts[1].toObject().value("image_url").toObject().value("url").toString(),
                 QString("data:image/png;base64,")+QString::fromLatin1(QByteArray("PNGDATA").toBase64()));
        QCOMPARE(parts.last().toObject().value("text").toString(), QString("and now?"));
    }


    void evalTaskLoading()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto write=[&](const QString& fn, const QByteArray& c)
        {
            QFile f(dir.filePath(fn));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(c);
        };
        write("start.iscad", "b: Box(O, EX, EY, EZ);\n");
        write("01_a.json", "{\"id\":\"a\",\"category\":\"create\",\"prompt\":\"make\",\"checks\":[{\"type\":\"builds\"}],"
                           "\"solution\":\"x\",\"start_builds\":false}");
        write("02_b.json", "[{\"id\":\"b\",\"prompt\":\"p\",\"script_file\":\"start.iscad\",\"checks\":[{\"type\":\"builds\"}]},"
                           " {\"id\":\"c\",\"prompt\":\"p\",\"checks\":[{\"type\":\"builds\"}],\"max_steps\":7}]");
        QString err;
        auto tasks=EvalTask::loadDirectory(dir.path(), &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(tasks.size(), 3);
        QCOMPARE(tasks[0].id, QString("a"));
        QVERIFY(!tasks[0].startBuilds);
        QCOMPARE(tasks[0].solution, QString("x"));
        QCOMPARE(tasks[1].script, QString("b: Box(O, EX, EY, EZ);\n"));
        QCOMPARE(tasks[1].fileName, QString("start.iscad"));
        QCOMPARE(tasks[2].maxSteps, 7);

        write("03_dup.json", "{\"id\":\"a\",\"prompt\":\"p\",\"checks\":[{\"type\":\"builds\"}]}");
        EvalTask::loadDirectory(dir.path(), &err);
        QVERIFY(err.contains("duplicate"));

        err.clear();
        write("03_dup.json", "{\"id\":\"d\",\"prompt\":\"p\"}");
        EvalTask::loadDirectory(dir.path(), &err);
        QVERIFY(err.contains("no checks"));
    }


    void evalChecks()
    {
        FakeHost host;
        host.script="L = 10;\nb: Box(O, EX, 2*EY, 5*EZ);\n";
        EvalContext ctx;
        ctx.host=&host;
        ctx.initialScript=host.script;
        ctx.finalBuildOk=true;
        ctx.finalAnswer="The volume is 1,234.5 mm³, i.e. about 1.23 cm³.";

        auto check=[&](const QByteArray& json)
        {
            auto r=evaluateChecks(QJsonArray{QJsonDocument::fromJson(json).object()}, ctx);
            return r.first();
        };

        QVERIFY(check("{\"type\":\"builds\"}").passed);
        QVERIFY(check("{\"type\":\"script_contains\",\"text\":\"Box(\"}").passed);
        QVERIFY(!check("{\"type\":\"script_not_contains\",\"text\":\"Box(\"}").passed);
        QVERIFY(check("{\"type\":\"script_matches\",\"regex\":\"^\\\\s*L\\\\s*=\\\\s*10;\"}").passed);
        QVERIFY(check("{\"type\":\"script_unchanged\"}").passed);
        QVERIFY(check("{\"type\":\"scalar\",\"name\":\"L\",\"value\":10.01}").passed);
        QVERIFY(!check("{\"type\":\"scalar\",\"name\":\"L\",\"value\":11}").passed);
        QVERIFY(check("{\"type\":\"scalar\",\"name\":\"X\",\"value\":1}").message.contains("not evaluated"));
        QVERIFY(check("{\"type\":\"scalar\",\"name\":\"Q\",\"value\":1}").message.contains("not found"));

        QVERIFY(check("{\"type\":\"feature\",\"feature\":\"b\",\"volume\":10,\"bbox_size\":[1,2,5],"
                      "\"bbox_min\":[0,0,0],\"cog\":[0.5,1,2.5],\"n_solids\":1,\"n_faces\":6,\"area\":34}").passed);
        auto r=check("{\"type\":\"feature\",\"feature\":\"b\",\"volume\":12,\"bbox_size\":[1,2,6]}");
        QVERIFY(!r.passed);
        QVERIFY(r.message.contains("volume is 10, expected 12"));
        QVERIFY(r.message.contains("bbox_size is [1, 2, 5], expected [1, 2, 6]"));
        QVERIFY(check("{\"type\":\"feature\",\"feature\":\"b\",\"volume\":10.04,\"rel_tol\":0.01}").passed);
        QVERIFY(!check("{\"type\":\"feature\",\"feature\":\"b\",\"volume\":10.5,\"rel_tol\":0.01}").passed);
        QVERIFY(!check("{\"type\":\"feature\",\"feature\":\"nothere\",\"volume\":1}").passed);

        // any feature
        r=check("{\"type\":\"feature\",\"feature\":\"*\",\"volume\":3}");
        QVERIFY(r.passed);
        QCOMPARE(r.message, QString("matched by tool"));
        QVERIFY(!check("{\"type\":\"feature\",\"feature\":\"*\",\"component\":true,\"volume\":3}").passed);
        QVERIFY(check("{\"type\":\"feature_count\",\"min\":2,\"max\":2}").passed);
        QVERIFY(check("{\"type\":\"feature_count\",\"component\":true,\"min\":1,\"max\":1}").passed);

        QVERIFY(check("{\"type\":\"answer_number\",\"value\":1234.5}").passed);
        QVERIFY(check("{\"type\":\"answer_number\",\"value\":1.234,\"rel_tol\":0.01}").passed);
        QVERIFY(!check("{\"type\":\"answer_number\",\"value\":5}").passed);
        QVERIFY(check("{\"type\":\"answer_contains\",\"text\":\"VOLUME\"}").passed);
        QVERIFY(!check("{\"type\":\"unknown_type\"}").passed);

        r=check("{\"type\":\"builds\",\"description\":\"must build\"}");
        QCOMPARE(r.description, QString("must build"));
        ctx.finalBuildOk=false;
        ctx.finalBuildMessage="boom";
        QVERIFY(check("{\"type\":\"builds\"}").message.contains("boom"));

        host.script+="#x\n";
        QVERIFY(!check("{\"type\":\"script_unchanged\"}").passed);
    }


    void evalRunner()
    {
        qRegisterMetaType<TaskResult>();

        EvalTask t1;
        t1.id="edit"; t1.category="modify";
        t1.prompt="change L";
        t1.script="L = 10;\n";
        t1.checks=QJsonArray{
            QJsonObject{{"type","builds"}},
            QJsonObject{{"type","script_contains"},{"text","L = 20;"}}
        };
        t1.solution="L = 20;\n";

        EvalTask t2;
        t2.id="broken"; t2.category="fix";
        t2.prompt="fix";
        t2.script="b: Boxx();\n";
        t2.startBuilds=false;
        t2.checks=QJsonArray{ QJsonObject{{"type","builds"}} };
        t2.solution="b: Boxx();\n"; // wrong on purpose

        // the scripted model edits t1 and gives up on t2
        int backendCalls=0;
        EvalRunner::BackendFactory bf = [&backendCalls]()
        {
            auto* be=new FakeBackend;
            if (backendCalls++==0)
            {
                be->responses
                    << toolTurn({{"edit_script", QJsonObject{{"old_string","L = 10;"},{"new_string","L = 20;"}}}})
                    << textTurn("Done, L is 20.");
            }
            else
            {
                be->responses << textTurn("I cannot fix it.");
            }
            return be;
        };
        EvalRunner::HostFactory hf = [](const EvalTask& t)
        {
            auto* h=new FakeHost;
            h->script=t.script;
            return h;
        };
        EvalRunner::Config cfg;
        cfg.reminders=false; // the scripted responses do not check their results
        cfg.systemPrompt="SYS";
        cfg.disabledTools=QStringList{"view_model"};
        cfg.timeoutSeconds=10;
        EvalRunner runner(hf, bf, cfg);

        QSignalSpy finished(&runner, &EvalRunner::taskFinished);
        auto results=runner.run({t1, t2});
        QCOMPARE(results.size(), 2);
        QCOMPARE(finished.size(), 2);

        const auto& r1=results[0];
        QVERIFY(r1.passed);
        QCOMPARE(r1.finishReason, QString("end_turn"));
        QCOMPARE(r1.modelResponses, 2);
        QCOMPARE(r1.toolCalls, 1);
        QCOMPARE(r1.finalScript, QString("L = 20;\n"));
        QCOMPARE(r1.finalAnswer, QString("Done, L is 20."));
        QCOMPARE(r1.transcript.size(), 4);

        const auto& r2=results[1];
        QVERIFY(!r2.passed);
        QVERIFY(r2.checks[0].message.contains("unknown command Boxx"));

        auto rep=EvalRunner::report(results, QJsonObject{{"model","fake"}});
        QCOMPARE(rep.value("summary").toObject().value("passed").toInt(), 1);
        QCOMPARE(rep.value("results").toArray().size(), 2);
        QVERIFY(!rep.value("summary").toObject().contains("cost_usd")); // unknown pricing

        auto md=EvalRunner::markdownReport(results, QJsonObject{{"model","fake"}});
        QVERIFY(md.contains("**Passed 1 of 2 (50 %)**"));
        QVERIFY(md.contains("| modify | 1/1 |"));
        QVERIFY(md.contains("| broken | 1 | **FAIL** |"));

        // validation of the task definitions with the reference solutions
        QVERIFY(runner.validateTask(t1).isEmpty());
        auto pr=runner.validateTask(t2);
        QCOMPARE(pr.size(), 1);
        QVERIFY(pr[0].startsWith("solution fails check builds"));
        t2.startBuilds=true;
        QVERIFY(runner.validateTask(t2).first().startsWith("the initial script does not build"));
    }


    void evalTimeout()
    {
        EvalTask t;
        t.id="slow"; t.prompt="p";
        t.checks=QJsonArray{ QJsonObject{{"type","builds"}} };
        EvalRunner::Config cfg;
        cfg.timeoutSeconds=1;
        EvalRunner runner(
            [](const EvalTask&) { return new FakeHost; },
            []() { auto* b=new FakeBackend; b->holdResponse=true; return b; },
            cfg );
        auto r=runner.runTask(t);
        QCOMPARE(r.finishReason, QString("timeout"));
        QVERIFY(!r.passed || r.checks.size()==1);
    }


    void agentSyntaxCheckedEdits()
    {
        FakeHost host;
        host.syntaxSupported=true;
        host.script="L=1;\nb: Box(O, L*EX, EY, EZ);\n";
        ISCADAssistantAgent agent(&host);
        QList<ToolResult> res;
        auto collect=[&](const ToolResult& r) { res<<r; };
        host.beginAssistantTurn();

        // an edit, which breaks a parsing script, is rejected
        ToolCall tc; tc.id="1"; tc.name="edit_script";
        tc.input={{"old_string","L*EX"},{"new_string","L*EX SYNTAXERR"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("Edit rejected, the script was not changed"));
        QVERIFY(res.last().content.contains("line 2, column 16: expected ';'"));
        QVERIFY(res.last().content.contains("     2\tb: Box(O, L*EX SYNTAXERR, EY, EZ);"));
        QCOMPARE(host.script, QString("L=1;\nb: Box(O, L*EX, EY, EZ);\n"));
        QCOMPARE(host.editCount, 0);

        // the same for write_script
        tc.name="write_script";
        tc.input={{"content","SYNTAXERR"}};
        agent.executeTool(tc, collect);
        QVERIFY(res.last().isError);
        QVERIFY(res.last().content.contains("Edit rejected"));
        QCOMPARE(host.editCount, 0);

        // a valid edit is applied
        tc.name="edit_script";
        tc.input={{"old_string","L=1;"},{"new_string","L=2;"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QVERIFY(res.last().content.contains("(syntax OK)"));
        QCOMPARE(host.script, QString("L=2;\nb: Box(O, L*EX, EY, EZ);\n"));

        // a script, which did not parse before, is changed anyway
        host.script="L=2 SYNTAXERR\nM=1;\n";
        tc.input={{"old_string","M=1;"},{"new_string","M=3;"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QVERIFY(res.last().content.contains("still does not parse: line 1, column 5: expected ';'"));
        QCOMPARE(host.script, QString("L=2 SYNTAXERR\nM=3;\n"));
        tc.input={{"old_string","L=2 SYNTAXERR"},{"new_string","L=2;"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QVERIFY(res.last().content.contains("parses again"));

        // without support by the host, edits are applied unchecked
        host.syntaxSupported=false;
        tc.input={{"old_string","M=3;"},{"new_string","M=3 SYNTAXERR"}};
        agent.executeTool(tc, collect);
        QVERIFY(!res.last().isError);
        QVERIFY(!res.last().content.contains("syntax"));
        QVERIFY(host.script.contains("SYNTAXERR"));
    }


    void agentDiffersReminder()
    {
        FakeHost host;
        host.script="b: Box(O, EX, EY, EZ);\n";
        ISCADAssistantAgent agent(&host);
        auto* be=new FakeBackend;
        agent.setBackend(be);

        // the inspection finds a different volume (10 instead of 20), the model ends anyway
        be->responses
            << toolTurn({{"inspect_feature", QJsonObject{{"name","b"},{"expected_volume",20}}}})
            << textTurn("The box is finished.")
            << textTurn("The expected volume was wrong: the box is 1x2x5.");

        QSignalSpy reminders(&agent, &ISCADAssistantAgent::reminderSent);
        QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
        agent.sendUserMessage("check the box");
        QVERIFY(finished.wait(2000));
        QCOMPARE(reminders.size(), 1);
        QCOMPARE(reminders[0][0].toString(), QString("differs"));
        QVERIFY(be->requests.last().last().text.contains("differ from the expected ones"));
        QCOMPARE(be->requests.size(), 3);

        // matching values: no reminder
        be->responses
            << toolTurn({{"inspect_feature", QJsonObject{{"name","b"},{"expected_volume",10}}}})
            << textTurn("Checked.");
        agent.sendUserMessage("check again");
        QVERIFY(finished.wait(2000));
        QCOMPARE(reminders.size(), 1);
    }


    void namelessTextToolCalls()
    {
        QList<ToolDefinition> tools{
            { "read_script", "read",
              QJsonObject{ {"type", "object"}, {"properties", QJsonObject{
                  {"from_line", QJsonObject{ {"type", "integer"} }},
                  {"to_line", QJsonObject{ {"type", "integer"} }} }} } },
            { "write_script", "write",
              QJsonObject{ {"type", "object"}, {"properties", QJsonObject{
                  {"content", QJsonObject{ {"type", "string"} }} }},
                  {"required", QJsonArray{"content"}} } },
            { "inspect_feature", "inspect",
              QJsonObject{ {"type", "object"}, {"properties", QJsonObject{
                  {"name", QJsonObject{ {"type", "string"} }},
                  {"expected_volume", QJsonObject{ {"type", "number"} }} }},
                  {"required", QJsonArray{"name"}} } }
        };

        QString t="{\"from_line\": 1, \"to_line\": 20}";
        auto c=extractTextToolCalls(t, tools);
        QCOMPARE(c.size(), 1);
        QCOMPARE(c[0].name, QString("read_script"));
        QCOMPARE(c[0].input.value("to_line").toInt(), 20);
        QVERIFY(t.isEmpty());

        // in a code fence; a "name" key that is no tool name
        QString t2="```json\n{\"name\": \"flange\", \"expected_volume\": 1200}\n```";
        auto c2=extractTextToolCalls(t2, tools);
        QCOMPARE(c2.size(), 1);
        QCOMPARE(c2[0].name, QString("inspect_feature"));
        QCOMPARE(c2[0].input.value("name").toString(), QString("flange"));

        // unknown keys, text around the JSON or an empty object: an answer, no tool call
        for (QString a: {QString("{\"volume\": 1200}"), QString("The result: {\"from_line\": 1}"), QString("{}")})
        {
            QString orig=a;
            QVERIFY(extractTextToolCalls(a, tools).isEmpty());
            QCOMPARE(a, orig);
        }
    }


    void exampleIndex()
    {
        ExampleIndex ex;
        QVERIFY(!ex.addExample("no_header.iscad", "b: Box(O, EX, EY, EZ);\n"));
        QVERIFY(ex.addExample("01_plate.iscad",
            "# Example: rectangular plate with a centred through hole\n"
            "# Keywords: plate, hole, bore, Bohrung\n"
            "b: Box(O, 10*EX, 5*EY, EZ) - Cylinder(O, ax EZ, 2);\n"));
        QVERIFY(ex.addExample("02_bolt_circle.iscad",
            "# Example: disc with a bolt hole circle\n"
            "# Keywords: disc, flange, bolt circle, circular pattern, holes, Lochkreis\n"
            "d: Cylinder(O, ax EZ, 10) - CircularPattern(Cylinder(4*EX, ax EZ, 1), O, 1*EZ, 6);\n"));
        QVERIFY(ex.addExample("03_shaft.iscad",
            "# Example: stepped shaft\n"
            "# Keywords: shaft, axle, Welle\n"
            "s: Cylinder(O, ax 10*EX, 3) | Cylinder(10*EX, ax 5*EX, 2);\n"));
        QCOMPARE(ex.examples().size(), 3);
        QVERIFY(ex.examples()[1].commands.contains("CircularPattern"));

        auto m=ex.find("Create a flange with 6 holes on a bolt circle of 120 mm", 2);
        QVERIFY(!m.isEmpty());
        QCOMPARE(ex.examples()[m[0].index].name, QString("02_bolt_circle.iscad"));
        QVERIFY(m.size()<=2);

        // German request
        auto m2=ex.find("Erstelle eine Welle mit zwei Absätzen", 2);
        QCOMPARE(m2.size(), 1);
        QCOMPARE(ex.examples()[m2[0].index].name, QString("03_shaft.iscad"));

        QVERIFY(ex.find("what is the weather", 2).isEmpty());
        QVERIFY(ex.formatted(m).contains("--- 02_bolt_circle.iscad (disc with a bolt hole circle)"));

        // added to the first request of a conversation only
        FakeHost host;
        ISCADAssistantAgent agent(&host);
        auto* be=new FakeBackend;
        agent.setBackend(be);
        agent.setRemindersEnabled(false);
        agent.setExampleIndex(std::make_shared<ExampleIndex>(ex), 2, 1.0); // small index: small scores
        QSignalSpy added(&agent, &ISCADAssistantAgent::examplesAdded);
        QSignalSpy finished(&agent, &ISCADAssistantAgent::requestFinished);
        be->responses << textTurn("ok") << textTurn("ok");
        agent.sendUserMessage("a shaft with two steps");
        QVERIFY(finished.wait(2000));
        QCOMPARE(added.size(), 1);
        QCOMPARE(added[0][0].toStringList(), QStringList{"03_shaft.iscad"});
        QVERIFY(be->requests[0][0].text.contains("--- 03_shaft.iscad"));
        QVERIFY(be->requests[0][0].text.contains("[Request:]\na shaft with two steps"));
        agent.sendUserMessage("another shaft");
        QVERIFY(finished.wait(2000));
        QCOMPARE(added.size(), 1);
    }


    void openaiExtraRequestAndProps()
    {
        OpenAICompatConfig cfg;
        cfg.model="m";
        cfg.extraRequest=QJsonObject{
            {"temperature", 0.2},
            {"chat_template_kwargs", QJsonObject{{"reasoning_effort", "high"}}} };
        ChatMessage u; u.role=ChatMessage::User; u.text="x";
        auto req=OpenAICompatBackend::buildRequest(cfg, "openai", "sys", {u}, {});
        QCOMPARE(req.value("temperature").toDouble(), 0.2);
        QCOMPARE(req.value("chat_template_kwargs").toObject().value("reasoning_effort").toString(), QString("high"));
        QCOMPARE(req.value("model").toString(), QString("m"));

        QCOMPARE(OpenAICompatBackend::propsUrl(QUrl("http://helios:8080/v1")).toString(),
                 QString("http://helios:8080/props"));
        QCOMPARE(OpenAICompatBackend::propsUrl(QUrl("http://h:8080/v1/")).toString(),
                 QString("http://h:8080/props"));
        QCOMPARE(OpenAICompatBackend::parseServerContextLength(
                     "{\"default_generation_settings\":{\"n_ctx\":32768},\"total_slots\":1}"), 32768);
        QCOMPARE(OpenAICompatBackend::parseServerContextLength("{\"error\":\"x\"}"), 0);
        QCOMPARE(OpenAICompatBackend::parseServerContextLength("not json"), 0);
    }


    void basicToolSet()
    {
        auto disabled=ISCADAssistantAgent::toolsNotIn(ISCADAssistantAgent::basicToolSet());
        QVERIFY(disabled.contains("view_model"));
        QVERIFY(disabled.contains("list_library_models"));
        QVERIFY(!disabled.contains("edit_script"));
        QCOMPARE(disabled.size()+ISCADAssistantAgent::basicToolSet().size(),
                 ISCADAssistantAgent::toolDefinitions().size());
    }
};


QTEST_GUILESS_MAIN(ISCADAssistantTest)
#include "ISCADAssistantAgent.moc"
