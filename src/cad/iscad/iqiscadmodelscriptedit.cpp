/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2014  Hannes Kroeger <hannes@kroegeronline.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#include "cadtypes.h"
#include "parser.h"
#include "iqcaditemmodel.h"
#include "iqiscadmodelscriptedit.h"
#include "iqiscadsyntaxhighlighter.h"
#include "insertdrawingdialog.h"

//#include "qmodeltree.h"
//#include "qmodelstepitem.h"
//#include "qvariableitem.h"
//#include "qdatumitem.h"
//#include "qevaluationitem.h"
//#include "occtools.h"
#include "iqiscadfoldingmargin.h"

//#include "base/boost_include.h"

#include <QDebug>
#include <QAction>
#include <QTimer>
#include <QMenu>
#include <QSignalMapper>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGroupBox>
#include <QPushButton>
#include <QCheckBox>
#include <QFileDialog>
#include <QSettings>
#include <QMessageBox>
#include <QPointer>
#include <QApplication>
#include <QClipboard>
#include <QPainter>
#include <QTextBlock>
#include <QScrollBar>
#include <QKeyEvent>
#include <QToolTip>
#include <QAbstractItemView>
#include <QRegularExpression>

#include <sstream>

#include "base/tools.h"
#include "base/exceptionhandling.h"
//#include "base/qt5_helper.h"
#include "base/translations.h"

#include "cadfeature.h"
#include "cadfeatures/modelfeature.h"
#include "cadfeatures/subfeature.h"
#include "sketch.h"
#include "constrainedsketch.h"
#include "cadfeatures/parametricsketch.h"
#include "cadfunctions/splinefunction.h"
#include "iqsplinefunctioneditor.h"
#include "iqcadmodel3dviewer.h"
#include "iqvtkconstrainedsketcheditor.h"
#include "modelcomponentselectordlg.h"
#include "insertfeaturedlg.h"
#include "loadmodeldialog.h"

#include "datum.h"

#include "qtextensions.h"




IQISCADModelScriptEdit::IQISCADModelScriptEdit(QWidget* parent, bool dobgparsing)
: QPlainTextEdit(parent),
  highlighter_(nullptr),
  margin_(nullptr),
  completer_(nullptr),
  unsaved_(false),
  cur_model_(nullptr),
  viewer_(nullptr),
  skipPostprocActions_(true),
  hasBeenRebuilt_(false),
  inSelectionChanged_(false)
{

    QFont defaultFont("Courier New");
    defaultFont.setStyleHint(QFont::TypeWriter);
    document()->setDefaultFont(defaultFont);
    setFont(defaultFont);

    // this fixes issue with font info vanishing in empty doc
    QTextCursor editorCursor = textCursor();
    editorCursor.movePosition(QTextCursor::Start);
    setTextCursor(editorCursor);

    setContextMenuPolicy(Qt::CustomContextMenu);

    QSettings settings("silentdynamics", "iscad");
    auto fs=settings.value("fontSize", this->font().pointSize()).toInt();

    setFontSize(fs);

    auto f=this->font();
    f.setPointSize(fs);
    QFontMetrics fm(f);
    sizehint_=QSize(
          3*fm.horizontalAdvance("abcdefghijklmnopqrstuvwxyz_-+*"),
          fm.height()
        );

    
    connect
        (
          this, &IQISCADModelScriptEdit::selectionChanged,
          this, &IQISCADModelScriptEdit::onEditorSelectionChanged
        );

    connect
        (
          this, &IQISCADModelScriptEdit::customContextMenuRequested,
          this, &IQISCADModelScriptEdit::showEditorContextMenu
        );

    highlighter_=new IQISCADSyntaxHighlighter(document());

    margin_=new IQISCADFoldingMargin(this);
    connect(this, &QPlainTextEdit::blockCountChanged,
            this, &IQISCADModelScriptEdit::updateMarginWidth);
    connect(this, &QPlainTextEdit::updateRequest,
            this, &IQISCADModelScriptEdit::updateMarginArea);
    updateMarginWidth();

    completer_=new IQISCADCompleter(this);
    completer_->setWidget(this);
    connect(completer_, QOverload<const QModelIndex&>::of(&QCompleter::activated),
            this, &IQISCADModelScriptEdit::insertCompletion);
    updateKnownCommands();

    // display the feature, which is highlighted in the completion popup
    exposeTimer_=new QTimer(this);
    exposeTimer_->setSingleShot(true);
    exposeTimer_->setInterval(200);
    connect(exposeTimer_, &QTimer::timeout, this,
            [this]()
            {
                auto chain=pendingExposeChain_;
                int pos=textCursor().position();
                if (!tryFocus([this,chain,pos]() { return resolveFeature(chain, pos); }))
                {
                    Q_EMIT unfocus();
                }
            });
    connect(completer_, QOverload<const QModelIndex&>::of(&QCompleter::highlighted),
            this, &IQISCADModelScriptEdit::onCompletionHighlighted);
    completer_->popup()->installEventFilter(this);

    connect(this, &QPlainTextEdit::cursorPositionChanged,
            this, [this]()
            {
                revealCursor();
                updateCalltip();
            });

    // adapt positions of tokens and fold regions
    connect(document(), &QTextDocument::contentsChange,
            this, &IQISCADModelScriptEdit::onContentsChange);

    scheduler_ = new IQISCADScriptJobScheduler(
        [this]() { return toPlainText().toStdString(); },
        nullptr,
        bgparseInterval,
        this );
    scheduler_->setBackgroundParsingEnabled(dobgparsing);

    connect(scheduler_, &IQISCADScriptJobScheduler::jobStarted,
            this, [this](IQISCADScriptModelGenerator::Task task, bool)
            {
                if (task==IQISCADScriptModelGenerator::Parse)
                    Q_EMIT displayStatusMessage(_("Background model parsing in progress..."));
            });
    connect(scheduler_, &IQISCADScriptJobScheduler::waitingForBackgroundParse,
            this, [this]()
            {
                Q_EMIT displayStatusMessage(
                    _("Waiting for background parsing to finish, rebuild will start afterwards..."));
            });
    connect(scheduler_, &IQISCADScriptJobScheduler::parsed,
            this, &IQISCADModelScriptEdit::onScriptParsed);
    connect(scheduler_, &IQISCADScriptJobScheduler::statusMessage,
            this, &IQISCADModelScriptEdit::displayStatusMessage);
    connect(scheduler_, &IQISCADScriptJobScheduler::statusProgress,
            this, &IQISCADModelScriptEdit::statusProgress);
    connect(scheduler_, &IQISCADScriptJobScheduler::jobEnded,
            this, [this](IQISCADScriptModelGenerator::Task task)
            {
                Q_EMIT statusProgress(1, 1);

                // delivered before the next job is started:
                // the built model can be accessed safely
                if (task>=IQISCADScriptModelGenerator::Rebuild)
                    harvestBuiltMembers();
            });
    connect(scheduler_, &IQISCADScriptJobScheduler::scriptError,
            this, &IQISCADModelScriptEdit::onScriptError);
    connect(scheduler_, &IQISCADScriptJobScheduler::modelRebuilt,
            this, [this]() {
            if (!hasBeenRebuilt_)
            {
                Q_EMIT displayNeedsRefit();
                hasBeenRebuilt_=true;
            }
    });

    // cancel running background parse and restart after a while
    connect(document(), &QTextDocument::contentsChange,
            scheduler_, &IQISCADScriptJobScheduler::requestUpdate);
    connect(document(), &QTextDocument::contentsChange,
            this, &IQISCADModelScriptEdit::setUnsavedState);

}


IQISCADModelScriptEdit::~IQISCADModelScriptEdit()
{
    // stop all jobs, before the editor contents vanish
    delete scheduler_;
}



bool IQISCADModelScriptEdit::writeScriptTo(const boost::filesystem::path& fn)
{
    std::ofstream out(fn.c_str());
    out << toPlainText().toStdString();
    out.close();

    if (!out.good())
    {
        QMessageBox::critical(
            this, _("Save failed"),
            QString(_("The model could not be written to file %1!"))
                .arg(QString::fromStdString(fn.string()))
            );
        return false;
    }
    return true;
}




bool IQISCADModelScriptEdit::saveModel()
{
    if (filename_.empty())
    {
        return false;
    }

    if (!writeScriptTo(filename_))
    {
        return false;
    }

    unsetUnsavedState();
    return true;
}




// TODO: this persists the raw editor text verbatim and never rebases any
// relative PathParameters embedded in sketch entities onto the new
// directory (see insight::Parameter::resolveRelativePaths). Harmless today
// since no shipped ConstrainedSketchEntity has a file-backed parameter, but
// must be revisited (regenerate the script via generateScriptCommand()
// after calling resolveRelativePaths() on the affected parameter sets)
// before adding one.
bool IQISCADModelScriptEdit::saveModelAs()
{
    if (auto fn = getFileName(
        this, _("Select location"),
        GetFileMode::Save,
        {{ "iscad", _("ISCAD Model Files") }} ) )
    {
        // keep the previous file name, if the new file cannot be written
        if (!writeScriptTo(fn))
        {
            return false;
        }

        setFilename(fn);
        unsetUnsavedState();
        return true;
    }
    else
    {
        return false;
    }
}




void IQISCADModelScriptEdit::setFontSize(int fontSize)
{
  fontSize_=std::max(2, fontSize);

  auto f=document()->defaultFont();
  f.setPointSize(fontSize_);
  document()->setDefaultFont(f);
  setFont(f);

  if (margin_)
  {
    margin_->setFont(f);
    updateMarginWidth();
  }

  QSettings settings("silentdynamics", "iscad");
  settings.setValue("fontSize", fontSize_);
}


void IQISCADModelScriptEdit::clearDerivedData()
{
  // output of running jobs belongs to the old script
  scheduler_->stop();
  scheduler_->discardParseResult();
  clear();
  syn_elem_dir_.reset();
  syn_elem_pos_=ScriptPositionMap();
  builtMembers_.clear();
  highlighter_->setErrorRange(-1, -1);
  calltipCommand_.clear();
  emit clearData();
}


void IQISCADModelScriptEdit::loadFile(const boost::filesystem::path& file)
{
    if (!boost::filesystem::exists(file))
    {
        QMessageBox::critical(
            this, _("File error"),
            QString(_("The file %1 does not exists!")).arg(QString::fromStdString(file.string()))
            );
        return;
    }

    setFilename(file);
    std::string contents_raw;
    insight::readFileIntoString(file, contents_raw);

    setScript(contents_raw);
}


void IQISCADModelScriptEdit::setScript(const std::string& contents)
{
    clearDerivedData();
    hasBeenRebuilt_=false;

    disconnect
        (
          document(), &QTextDocument::contentsChange,
          this, &IQISCADModelScriptEdit::setUnsavedState
        );

    setPlainText(contents.c_str());
    collapseSketchesOnNextParse_=true;

    connect
        (
          document(), &QTextDocument::contentsChange,
          this, &IQISCADModelScriptEdit::setUnsavedState
        );
}


void IQISCADModelScriptEdit::onEditorSelectionChanged()
{
    if (inSelectionChanged_)
        return;

    // reset also in case of exceptions
    struct Guard
    {
        bool& flag;
        Guard(bool& f) : flag(f) { flag=true; }
        ~Guard() { flag=false; }
    } guard(inSelectionChanged_);

    highlightOccurrences(textCursor().selectedText());

    focusElementAtCursor();
}




bool IQISCADModelScriptEdit::tryFocus(std::function<insight::cad::FeaturePtr()> getFeature)
{
    // the entity is built on demand for display. Build errors must not
    // propagate: cursor movement should not raise dialogs
    try
    {
        auto f=getFeature();
        if (!f) return false;
        Q_EMIT focus(f);
        return true;
    }
    catch (...)
    {
        auto desc = insight::describeCurrentException();
        Q_EMIT displayStatusMessage(
            QString(_("Could not display the selected entity: %1"))
                .arg(QString::fromStdString(std::string(*desc))) );
    }
    return false;
}




void IQISCADModelScriptEdit::focusElementAtCursor()
{
    if (!syn_elem_dir_)
        return;

    bool somethingFocussed=false;
    auto sde=syn_elem_dir_->findElement( parserPosition(textCursor().position()) );

    if (auto fp=boost::get<insight::cad::FeaturePtr>(&sde))
    {
        if (*fp)
        {
            auto f=*fp;
            somethingFocussed=tryFocus([f]() { return f; });
        }
    }
    else if (auto fsp=boost::get<insight::cad::FeatureSetPtr>(&sde))
    {
        if (*fsp)
        {
            auto fs=*fsp;
            somethingFocussed=tryFocus(
                [fs]() -> insight::cad::FeaturePtr { return insight::cad::Import::create(fs); });
        }
    }

    if (!somethingFocussed)
    {
        Q_EMIT unfocus();
    }
}




void IQISCADModelScriptEdit::highlightOccurrences(const QString& word)
{
    QList<QTextEdit::ExtraSelection> selections;

    static const QRegularExpression identifier("^[A-Za-z_][A-Za-z0-9_]*$");
    if (identifier.match(word).hasMatch())
    {
        QTextCharFormat fmt;
        fmt.setBackground(Qt::yellow);

        QRegularExpression re("\\b"+word+"\\b");
        QTextCursor c(document());
        const int maxOccurrences=1000;
        while (selections.size()<maxOccurrences)
        {
            c=document()->find(re, c);
            if (c.isNull()) break;
            QTextEdit::ExtraSelection sel;
            sel.cursor=c;
            sel.format=fmt;
            selections.append(sel);
        }
    }

    setExtraSelections(selections);
}


void IQISCADModelScriptEdit::jumpTo(const QString& name)
{
    highlightOccurrences(name);

    QRegularExpression expression("\\b("+QRegularExpression::escape(name)+")\\b");
    int i=toPlainText().indexOf(expression);

    if (i>=0)
    {
        QTextCursor tmpCursor = textCursor();
        tmpCursor.setPosition(i);
        setTextCursor(tmpCursor);
        centerCursor();
    }
}




void IQISCADModelScriptEdit::onScriptParsed(
    ISCADParseResultPtr parseResult,
    IQISCADScriptModelGenerator::Task )
{
    if (!parseResult->syntaxElements)
        return;

    // the result is outdated, if the script has been changed in the meantime
    // (a newer parse is scheduled then).
    // The parsed script may be a part of the editor content (rebuild up to cursor).
    const auto& script = parseResult->script;
    std::string current = toPlainText().toStdString();
    if (current.compare(0, script.size(), script)!=0)
        return;

    ScriptPositionMap pm(current);
    const auto& sd = *parseResult->syntaxElements;

    syn_elem_dir_ = parseResult->syntaxElements;
    syn_elem_pos_ = pm;
    updateKnownCommands();

    // range of the script, for which the parse result is valid
    long validBytes = script.size();
    if (!parseResult->success)
    {
        if (parseResult->failpos>=0)
        {
            validBytes = parseResult->failpos;
        }
        else
        {
            // no location information: trust everything that was recognized
            validBytes = 0;
            for (const auto& t: sd.tokens)
                validBytes = std::max(validBytes, t.second.range.second);
            for (const auto& f: sd.foldRanges)
                validBytes = std::max(validBytes, f.second.range.second);
        }
    }
    updateAnnotations(sd, pm, pm.toChar(validBytes));

    if (!parseResult->success && parseResult->failpos>=0)
    {
        highlighter_->setErrorRange(
            pm.toChar(parseResult->failpos),
            pm.toChar(parseResult->failpos+std::max(1, parseResult->errorRange)) );
    }
    else
    {
        highlighter_->setErrorRange(-1, -1);
    }

    highlighter_->rehighlight();

    // only the first parse result after loading collapses the sketches
    collapseSketchesOnNextParse_=false;

    emit modelUpdated();
}




long IQISCADModelScriptEdit::parserPosition(int editorPosition) const
{
    return syn_elem_pos_.toByte(editorPosition);
}




void IQISCADModelScriptEdit::updateAnnotations(
    const insight::cad::parser::SyntaxElementDirectory& sd,
    const ScriptPositionMap& pm,
    int validChars )
{
    // ===== tokens
    std::vector<IQISCADToken> tokens;
    int lastEnd=0;
    for (const auto& t: sd.tokens)
    {
        int b=pm.toChar(t.second.range.first);
        int e=pm.toChar(t.second.range.second);
        if (b<validChars && e>b && b>=lastEnd)
        {
            tokens.push_back(IQISCADToken{b, e, t.second.kind});
            lastEnd=e;
        }
    }
    // keep the previous information behind the valid range
    for (const auto& t: highlighter_->tokens())
    {
        if (t.begin>=std::max(validChars, lastEnd))
        {
            tokens.push_back(t);
        }
    }
    highlighter_->setTokens(std::move(tokens));

    // ===== fold regions
    std::vector<FoldRegion> regions;
    for (const auto& f: sd.foldRanges)
    {
        FoldRegion r{
            pm.toChar(f.second.range.first),
            pm.toChar(f.second.range.second),
            QString::fromStdString(f.second.command),
            false };

        if (r.begin<validChars && r.end>r.begin)
        {
            // keep the state of previously known regions
            bool known=false;
            for (const auto& o: foldRegions_)
            {
                if (o.begin==r.begin && o.command==r.command)
                {
                    r.collapsed=o.collapsed;
                    known=true;
                    break;
                }
            }

            // sketch arguments are collapsed after loading
            if ( !known && collapseSketchesOnNextParse_
                 && r.command=="ParametricSketch"
                 && isFoldable(r)
                 && !hidesPosition(r, textCursor().position()) )
            {
                r.collapsed=true;
            }

            regions.push_back(r);
        }
    }
    for (const auto& o: foldRegions_)
    {
        if (o.begin>=validChars)
            regions.push_back(o);
    }
    std::sort(regions.begin(), regions.end(),
              [](const FoldRegion& a, const FoldRegion& b)
              { return a.begin<b.begin || (a.begin==b.begin && a.end>b.end); } );
    foldRegions_=std::move(regions);

    applyFolding();
    margin_->update();
}




void IQISCADModelScriptEdit::onContentsChange(int pos, int removed, int added)
{
    highlighter_->adaptToContentsChange(pos, removed, added);

    const int delta=added-removed;
    bool collapsedRegionRemoved=false;
    std::vector<FoldRegion> adapted;
    adapted.reserve(foldRegions_.size());
    for (auto r: foldRegions_)
    {
        if (r.end<=pos)
        {
            adapted.push_back(r);
        }
        else if (r.begin>=pos+removed)
        {
            r.begin+=delta;
            r.end+=delta;
            adapted.push_back(r);
        }
        else if ( pos >= r.begin+std::max(1, int(r.command.size()))
                  && pos+removed <= r.end-1 )
        {
            // edit inside the argument list or block
            r.end+=delta;
            adapted.push_back(r);
        }
        else
        {
            // the begin or end of the region has been edited
            collapsedRegionRemoved = collapsedRegionRemoved || r.collapsed;
        }
    }
    foldRegions_=std::move(adapted);

    if (collapsedRegionRemoved)
    {
        // a later applyFolding is required (not while the document is being changed)
        QTimer::singleShot(0, this, &IQISCADModelScriptEdit::applyFolding);
    }
}


//void ISCADModel::allShaded()
//{
//    modeltree_->setUniformDisplayMode(AIS_Shaded);
//}

//void ISCADModel::allWireframe()
//{
//    modeltree_->setUniformDisplayMode(AIS_WireFrame);
//}




//void IQISCADModelScriptEdit::populateClipPlaneMenu(QMenu* clipplanemenu, QoccViewWidget* viewer)
//{
//    clipplanemenu->clear();
    
//    if (cur_model_)
//    {
//        int added=0;
//        insight::cad::Model::DatumTableContents datums = cur_model_->datums();
//        for (insight::cad::Model::DatumTableContents::value_type const& v: datums)
//        {
//            insight::cad::DatumPtr d = v.second;
//            if (d->providesPlanarReference())
//            {
//                QAction *act = new QAction( v.first.c_str(), this );
                
////                QSignalMapper *signalMapper = new QSignalMapper(this);
////                signalMapper->setMapping( act, reinterpret_cast<QObject*>(d.get()) );
////                connect
////                    (
////                      signalMapper, QOverload<QObject*>::of(&QSignalMapper::mapped),
////                      viewer, &QoccViewWidget::onSetClipPlane
////                    );
//                connect
//                    (
//                      act, &QAction::triggered,
////                      signalMapper, QOverload<>::of(&QSignalMapper::map)
//                      [d,&viewer]()
//                      {
//                        viewer->onSetClipPlane(reinterpret_cast<QObject*>(d.get()));
//                      }
//                    );
//                clipplanemenu->addAction(act);
                
//                added++;
//            }
//        }
        
//        if (added)
//        {
//            clipplanemenu->setEnabled(true);
//        }
//        else
//        {
//            clipplanemenu->setDisabled(true);
//        }
//    }
//}



//void IQISCADModelScriptEdit::connectModelTree(QModelTree* mt) const
//{
//  connect(&bgparsethread_, QOverload<const QString&,insight::cad::ScalarPtr>::of(&BGParsingThread::createdVariable),
//          mt, &QModelTree::onAddScalar);
//  connect(&bgparsethread_, QOverload<const QString&,insight::cad::VectorPtr,insight::cad::VectorVariableType>::of(&BGParsingThread::createdVariable),
//          mt, &QModelTree::onAddVector);
//  connect(&bgparsethread_, &IQISCADBackgroundThread::createdFeature,
//          mt, &QModelTree::onAddFeature);
//  connect(&bgparsethread_, &IQISCADBackgroundThread::createdDatum,
//          mt, &QModelTree::onAddDatum);
//  connect(&bgparsethread_, &IQISCADBackgroundThread::createdEvaluation,
//          mt, &QModelTree::onAddEvaluation );

//  connect(&bgparsethread_, &IQISCADBackgroundThread::removedScalar,
//          mt, &QModelTree::onRemoveScalar);
//  connect(&bgparsethread_, &IQISCADBackgroundThread::removedVector,
//          mt, &QModelTree::onRemoveVector);
//  connect(&bgparsethread_, &IQISCADBackgroundThread::removedFeature,
//          mt, &QModelTree::onRemoveFeature);
//  connect(&bgparsethread_, &BGParsingThread::removedDatum,
//          mt, &QModelTree::onRemoveDatum);
//  connect(&bgparsethread_, &BGParsingThread::removedEvaluation,
//          mt, &QModelTree::onRemoveEvaluation);

//  connect(mt, &QModelTree::jumpTo,
//          this, &IQISCADModelScriptEdit::jumpTo);
//  connect(mt, &QModelTree::insertParserStatementAtCursor,
//          this, &IQISCADModelScriptEdit::insertTextAtCursor);

//}

void IQISCADModelScriptEdit::setModel(IQCADItemModel* model)
{
    hasBeenRebuilt_=false;
    cur_model_=model;
    connect(cur_model_, &IQCADItemModel::jumpToDefinition,
            this, &IQISCADModelScriptEdit::jumpTo);
    connect(cur_model_, &IQCADItemModel::insertParserStatementAtCursor,
            this, &IQISCADModelScriptEdit::insertTextAtCursor);
    connect(cur_model_, &IQCADItemModel::statusMessage,
            this, &IQISCADModelScriptEdit::displayStatusMessage);
    scheduler_->setModel(model);
}


void IQISCADModelScriptEdit::setViewer(IQCADModel3DViewer* viewer)
{
    viewer_=viewer;
}


QSize IQISCADModelScriptEdit::sizeHint() const
{
  return sizehint_;
}



void IQISCADModelScriptEdit::editSketch(QObject* skPtr)
{
    auto sk = reinterpret_cast<insight::cad::Sketch*>(skPtr);
    sk->executeEditor();
}


void IQISCADModelScriptEdit::editParametricSketch(
    std::shared_ptr<insight::cad::ParametricSketch> ps )
{
    if (!viewer_) return;

    // the parser positions are byte offsets in the UTF-8 encoded script,
    // convert them into character positions in the editor
    std::string script = toPlainText().toStdString();
    auto range = ps->scriptRange();
    QString text = toPlainText();

    bool ok = (range.first<=range.second) && (range.second<=script.size());
    int b=0, e=0;
    if (ok)
    {
        ScriptPositionMap pm(script);
        b = pm.toChar(range.first);
        e = pm.toChar(range.second);
        // replace up to the closing bracket
        while (e<text.size() && text[e].isSpace()) ++e;
        ok = (e<text.size()) && (text[e]==')');
    }
    if (!ok)
    {
        QMessageBox::warning(
            this, _("Edit Parametric Sketch"),
            _("The script has been modified since it was parsed last."
              " Please wait for the background parsing to complete and try again.") );
        return;
    }

    if (ps->hasScriptArgument())
    {
        // replace everything after the comma
        int i=b;
        while (i>0 && text[i-1].isSpace()) --i;
        if (i>0 && text[i-1]==',') b=i;
    }

    QString orgText = text.mid(b, e-b);
    bool hasScriptArgument = ps->hasScriptArgument();

    QPointer<IQISCADModelScriptEdit> self(this);
    viewer_->editSketch(
        *ps->sketch(),
        insight::cad::noParametersDelegate,
        defaultGUIConstrainedSketchPresentationDelegate,
        [self,b,e,orgText,hasScriptArgument](insight::cad::ConstrainedSketchPtr editedSk)
        {
            if (self)
            {
                self->replaceParametricSketchScript(
                    b, e, orgText, hasScriptArgument, *editedSk );
            }
        }
        );
}


void IQISCADModelScriptEdit::replaceParametricSketchScript(
    int begin, int end,
    const QString& orgText,
    bool hasScriptArgument,
    const insight::cad::ConstrainedSketch& sketch )
{
    std::ostringstream os;
    sketch.generateScript(os);
    QString sketchScript = QString::fromStdString(os.str()).trimmed();

    QString replacement;
    if (sketchScript.isEmpty())
        replacement = hasScriptArgument ? " " : ", ";
    else
        replacement = (hasScriptArgument ? "\n" : ",\n") + sketchScript + "\n";

    if (toPlainText().mid(begin, end-begin) != orgText)
    {
        auto answer = QMessageBox::warning(
            this, _("Edit Parametric Sketch"),
            _("The script has been modified during sketch editing."
              " The sketch script cannot be inserted automatically.\n"
              "Copy the sketch script to the clipboard?"),
            QMessageBox::Yes|QMessageBox::No );
        if (answer==QMessageBox::Yes)
        {
            QApplication::clipboard()->setText(sketchScript);
        }
        return;
    }

    QTextCursor c = textCursor();
    c.beginEditBlock();
    c.setPosition(begin);
    c.setPosition(end, QTextCursor::KeepAnchor);
    c.insertText(replacement);
    c.endEditBlock();
}


void IQISCADModelScriptEdit::editSplineFunction(
    std::shared_ptr<insight::cad::SplineFunction1D> sf )
{
    if (assistantActive_)
    {
        emit displayStatusMessage(_("The assistant is editing the script. Please wait or stop it."));
        return;
    }

    // the parser positions are byte offsets in the UTF-8 encoded script,
    // convert them into character positions in the editor
    std::string script = toPlainText().toStdString();
    QString text = toPlainText();
    auto range = sf->argumentScriptRange();

    bool ok = (range.first<range.second) && (range.second<=script.size());
    int b=0, e=0;
    if (ok)
    {
        ScriptPositionMap pm(script);
        b = pm.toChar(range.first);
        e = pm.toChar(range.second);
        ok = (b<e) && (e<=text.size()) && (text[b]=='(') && (text[e-1]==')');
    }
    if (!ok)
    {
        QMessageBox::warning(
            this, _("Edit Spline Function"),
            _("The script has been modified since it was parsed last."
              " Please wait for the background parsing to complete and try again.") );
        return;
    }

    struct ReplacementState
    {
        int begin, end;
        QString orgText;
        bool explicitKeyword;
    };
    auto rs = std::make_shared<ReplacementState>();
    rs->begin = b;
    rs->end = e;
    rs->orgText = text.mid(b, e-b);
    rs->explicitKeyword = rs->orgText.contains(
        QRegularExpression("^\\(\\s*(linear|cubic)\\s*,") );

    QPointer<IQISCADModelScriptEdit> self(this);
    auto apply = [self,rs](
            const insight::cad::SplineFunction1D::Points& points, bool linear ) -> bool
    {
        if (!self) return false;

        QString replacement = QString::fromStdString(
            insight::cad::SplineFunction1D::generateArgumentsScript(
                linear, points, rs->explicitKeyword ) );

        if (self->toPlainText().mid(rs->begin, rs->end-rs->begin) != rs->orgText)
        {
            auto answer = QMessageBox::warning(
                self, _("Edit Spline Function"),
                _("The script has been modified during editing of the spline function."
                  " The support points cannot be inserted automatically.\n"
                  "Copy the arguments to the clipboard?"),
                QMessageBox::Yes|QMessageBox::No );
            if (answer==QMessageBox::Yes)
            {
                QApplication::clipboard()->setText("SplineFunction"+replacement);
            }
            return false;
        }

        QTextCursor c = self->textCursor();
        c.beginEditBlock();
        c.setPosition(rs->begin);
        c.setPosition(rs->end, QTextCursor::KeepAnchor);
        c.insertText(replacement);
        c.endEditBlock();

        // allow repeated application
        rs->end = rs->begin + replacement.size();
        rs->orgText = replacement;
        return true;
    };

    int line = document()->findBlock(b).blockNumber()+1;
    auto *ed = new IQSplineFunctionEditor(
        sf->points(), sf->isLinear(), apply,
        QString(_("Edit Spline Function (line %1)[*]")).arg(line),
        window() );
    ed->show();
    ed->raise();
    ed->activateWindow();
}


void IQISCADModelScriptEdit::editModel(QObject* mPtr)
{
    auto sk = reinterpret_cast<insight::cad::ModelFeature*>(mPtr);
    emit openModel(sk->modelfile());
}




void IQISCADModelScriptEdit::toggleBgParsing(int state)
{
    if (state==Qt::Checked)
    {
        scheduler_->setBackgroundParsingEnabled(true);
    }
    else if (state==Qt::Unchecked)
    {
        scheduler_->setBackgroundParsingEnabled(false);
    }
}


void IQISCADModelScriptEdit::toggleSkipPostprocActions(int state)
{
    if (state==Qt::Checked)
    {
        skipPostprocActions_=true;
    }
    else if (state==Qt::Unchecked)
    {
        skipPostprocActions_=false;
    }
}


void IQISCADModelScriptEdit::insertSectionCommentAtCursor()
{
    textCursor().insertText("\n\n############################################################\n#####  ");
}

void IQISCADModelScriptEdit::insertFeatureAtCursor()
{
    InsertFeatureDlg *dlg=new InsertFeatureDlg(this);
    if ( dlg->exec() == QDialog::Accepted )
    {
        textCursor().insertText(dlg->insert_string_);
    }
}

void IQISCADModelScriptEdit::insertImportedModelAtCursor()
{
    if (auto fn = getFileName(
          this, _("Please select file"),
          GetFileMode::Open,
          {
            { "stp step", _("STEP model") },
            { "igs iges", _("IGES model") },
            { "brep", _("BREP model") }
          }))
  {
    textCursor()
            .insertText(
                QString("import(\"%1\")")
                    .arg(fn.asQString()));
  }
}


void IQISCADModelScriptEdit::insertComponentNameAtCursor()
{
#warning reimplement!
//    auto dlg=new ModelComponentSelectorDlg(cur_model_, this);
//    if ( dlg->exec() == QDialog::Accepted )
//    {
//        std::string id = dlg->selected();
//        textCursor().insertText(id.c_str());
//    }
}

void IQISCADModelScriptEdit::insertLibraryModelAtCursor()
{
  auto dlg = new LoadModelDialog(this);
  if ( dlg->exec() == QDialog::Accepted )
  {
    std::string expr = dlg->expression();
    if (!expr.empty())
    {
      textCursor().insertText(expr.c_str());
    }
  }
}


void IQISCADModelScriptEdit::insertDrawingAtCursor()
{
    auto dlg = new InsertDrawingDialog(this);
    if ( dlg->exec() == QDialog::Accepted )
    {
        std::string expr = dlg->expression();
        if (!expr.empty())
        {
            textCursor().insertText(expr.c_str());
        }
    }
}


void IQISCADModelScriptEdit::onIncreaseFontSize()
{
  setFontSize(++fontSize_);
}

void IQISCADModelScriptEdit::onDecreaseFontSize()
{
  setFontSize(--fontSize_);
}




void IQISCADModelScriptEdit::rebuildModel(bool upToCursor)
{
    auto task =
        skipPostprocActions_ ?
            IQISCADScriptModelGenerator::Rebuild :
            IQISCADScriptModelGenerator::Post;

    if (upToCursor)
    {
        std::string script_content = toPlainText().toStdString();
        QTextCursor c = textCursor();
        script_content = script_content.substr(
            0, ScriptPositionMap(script_content).toByte(c.position()) );

        scheduler_->rebuildScript(script_content, task);
    }
    else
    {
        // reuses the result of the background parser, if possible
        scheduler_->rebuild(task);
    }
}


void IQISCADModelScriptEdit::rebuildModelUpToCursor()
{
    rebuildModel(true);
}

void IQISCADModelScriptEdit::clearCache()
{
    insight::cad::cache.clear();

    // the entities of the last parse result might be built already
    scheduler_->discardParseResult();
    scheduler_->requestUpdate();
}




void IQISCADModelScriptEdit::showEditorContextMenu(const QPoint& pt)
{
    if (assistantActive_)
    {
        // the assistant is editing: only copying is possible
        QMenu * menu = createStandardContextMenu();
        menu->exec(mapToGlobal(pt));
        delete menu;
        return;
    }

    QMenu * menu = createStandardContextMenu();

    if (syn_elem_dir_)
    {
        QTextCursor cursor = cursorForPosition(pt);

        // spline function: the cursor is inside the argument list
        // or on the keyword "SplineFunction" in front of it
        {
            long ppos=parserPosition(cursor.position());
            auto sf=syn_elem_dir_->findSplineFunction(ppos);
            if (!sf)
            {
                QTextCursor wc(cursor);
                wc.select(QTextCursor::WordUnderCursor);
                if (wc.selectedText()=="SplineFunction")
                {
                    int p=wc.selectionEnd();
                    QString text=toPlainText();
                    while (p<text.size() && text[p].isSpace()) ++p;
                    if (p<text.size() && text[p]=='(')
                        sf=syn_elem_dir_->findSplineFunction(parserPosition(p)+1);
                }
            }
            if (sf)
            {
                auto *act=new QAction(_("Edit Spline Function..."), menu);
                connect(act, &QAction::triggered, this,
                        [this,sf]() { this->editSplineFunction(sf); } );
                menu->addSeparator();
                menu->addAction(act);
            }
        }

        auto se=syn_elem_dir_->findElement(parserPosition(cursor.position()));
        if (auto fpp=boost::get<insight::cad::FeaturePtr>(&se))
        {
//            QSignalMapper *signalMapper = new QSignalMapper(this);
            QAction *act=nullptr;

            insight::cad::Feature* fp=fpp->get();

            std::function<void()> slotFunction;
            if (insight::cad::Sketch* sk=dynamic_cast<insight::cad::Sketch*>(fp))
            {
                act=new QAction(_("Edit Sketch..."), this);
                slotFunction=[this,sk]()
                {
                  this->editSketch(reinterpret_cast<QObject*>(sk));
                };
//                signalMapper->setMapping(act, reinterpret_cast<QObject*>(sk));
//                connect(signalMapper, QOverload<QObject*>::of(&QSignalMapper::mapped),
//                        this, &ISCADModel::editSketch);
            }
            else if (auto ps=std::dynamic_pointer_cast<insight::cad::ParametricSketch>(*fpp))
            {
                act=new QAction(_("Edit Parametric Sketch..."), this);
                act->setEnabled(viewer_!=nullptr);
                slotFunction=[this,ps]()
                {
                    this->editParametricSketch(ps);
                };
            }
            else if (insight::cad::ModelFeature* mo=dynamic_cast<insight::cad::ModelFeature*>(fp))
            {
                act=new QAction(_("Edit Model..."), this);
                slotFunction=[this,mo]()
                {
                   this->editModel(reinterpret_cast<QObject*>(mo));
                };
//                signalMapper->setMapping(act, reinterpret_cast<QObject*>(mo));
//                connect(signalMapper, QOverload<QObject*>::of(&QSignalMapper::mapped),
//                        this, &ISCADModel::editModel);
            }
            else
            {
//                 std::cout<<"NO"<<std::endl;
            }

            if (act)
            {
                connect(act, &QAction::triggered,
                        /*signalMapper, QOverload<>::of(&QSignalMapper::map)*/
                        slotFunction );
                menu->addSeparator();
                menu->addAction(act);
            }
        }
    }

    menu->addSeparator();
    auto *foldMenu = menu->addMenu(_("Folding"));
    connect(foldMenu->addAction(_("Collapse all sketches")), &QAction::triggered,
            this, &IQISCADModelScriptEdit::collapseAllSketches);
    connect(foldMenu->addAction(_("Collapse all")), &QAction::triggered,
            this, &IQISCADModelScriptEdit::collapseAll);
    connect(foldMenu->addAction(_("Expand all")), &QAction::triggered,
            this, &IQISCADModelScriptEdit::expandAll);

    menu->exec(viewport()->mapToGlobal(pt));
}


void IQISCADModelScriptEdit::insertTextAtCursor(const QString& snippet)
{
    if (assistantActive_)
    {
        emit displayStatusMessage(_("The assistant is editing the script. Please wait or stop it."));
        return;
    }
    textCursor().insertText(snippet);
}


void IQISCADModelScriptEdit::setUnsavedState(int, int rem, int ad)
{
    if ((rem>0) || (ad>0))
    {
        if (!unsaved_)
        {
            unsaved_=true;
            emit updateTitle(filename_, true);
        }
    }
}



void IQISCADModelScriptEdit::unsetUnsavedState()
{
  unsaved_=false;
  emit updateTitle(filename_, false);
}


void IQISCADModelScriptEdit::onScriptError(
    long failpos, QString errorMsg, int range,
    IQISCADScriptModelGenerator::Task task )
{
  if (failpos>=0)
    {
      insight::dbg()<<"moving cursor to "<<failpos<<" (l "<<range<<")"<<std::endl;
      // failpos and range are byte offsets in the script
      ScriptPositionMap pm(toPlainText().toStdString());
      QTextCursor tmpCursor = textCursor();
      tmpCursor.setPosition(pm.toChar(failpos));
      tmpCursor.setPosition(pm.toChar(failpos+range), QTextCursor::KeepAnchor);
      setTextCursor(tmpCursor);
    }
  else
    {
      insight::dbg()<<"no error location info"<<std::endl;
    }

  if (task < IQISCADScriptModelGenerator::Rebuild || assistantActive_)
    {
      emit displayStatusMessage(QString(_("Script error"))+": "+errorMsg);
    }
  else
    {
      QMessageBox::critical
          (
            this,
          _("Script Error"),
            errorMsg
          );
    }
}



void IQISCADModelScriptEdit::setAssistantActive(bool active)
{
  assistantActive_=active;
  setReadOnly(active);
}



void IQISCADModelScriptEdit::onCancelRebuild()
{
  if (!scheduler_->isIdle())
    {
      scheduler_->stop();
      emit displayStatusMessage(_("Model rebuild cancelled"));
      emit statusProgress(1, 1);
    }
}






// ================================================================
// folding
// ================================================================


int IQISCADModelScriptEdit::marginWidth() const
{
    int digits = 2;
    for (int m = qMax(1, blockCount()); m >= 100; m /= 10)
        ++digits;
    const QFontMetrics fm(font());
    return 6 + fm.horizontalAdvance(QLatin1Char('9')) * digits + fm.height();
}


void IQISCADModelScriptEdit::updateMarginWidth()
{
    setViewportMargins(marginWidth(), 0, 0, 0);
}


void IQISCADModelScriptEdit::updateMarginArea(const QRect &rect, int dy)
{
    if (dy)
        margin_->scroll(0, dy);
    else
        margin_->update(0, rect.y(), margin_->width(), rect.height());

    if (rect.contains(viewport()->rect()))
        updateMarginWidth();
}


void IQISCADModelScriptEdit::resizeEvent(QResizeEvent *e)
{
    QPlainTextEdit::resizeEvent(e);

    QRect cr = contentsRect();
    margin_->setGeometry(QRect(cr.left(), cr.top(), marginWidth(), cr.height()));
}


bool IQISCADModelScriptEdit::isFoldable(const FoldRegion& r) const
{
    auto b=document()->findBlock(r.begin);
    auto e=document()->findBlock(std::max(r.begin, r.end-1));
    // at least one line between first and last line
    return b.isValid() && e.isValid() && (e.blockNumber()-b.blockNumber()>=2);
}


bool IQISCADModelScriptEdit::hidesPosition(const FoldRegion& r, int pos) const
{
    if (!isFoldable(r)) return false;
    int s=document()->findBlock(r.begin).blockNumber();
    int e=document()->findBlock(r.end-1).blockNumber();
    int p=document()->findBlock(pos).blockNumber();
    return s<p && p<e;
}


bool IQISCADModelScriptEdit::hasCollapsedRegionStartingIn(const QTextBlock& block) const
{
    const int bb=block.position(), be=bb+block.length();
    for (const auto& r: foldRegions_)
    {
        if (r.begin>=be) break;
        if (r.begin>=bb && r.collapsed && isFoldable(r))
            return true;
    }
    return false;
}


int IQISCADModelScriptEdit::foldRegionStartingIn(const QTextBlock& block) const
{
    const int bb=block.position(), be=bb+block.length();
    // regions are sorted by begin: the first match is the outermost one
    for (int i=0; i<int(foldRegions_.size()); ++i)
    {
        const auto& r=foldRegions_[i];
        if (r.begin>=be) break;
        if (r.begin>=bb && isFoldable(r))
            return i;
    }
    return -1;
}


void IQISCADModelScriptEdit::applyFolding()
{
    auto *doc=document();

    std::vector<bool> hidden(doc->blockCount(), false);
    for (const auto& r: foldRegions_)
    {
        if (r.collapsed && isFoldable(r))
        {
            int s=doc->findBlock(r.begin).blockNumber();
            int e=doc->findBlock(r.end-1).blockNumber();
            for (int k=s+1; k<e && k<int(hidden.size()); ++k)
                hidden[k]=true;
        }
    }

    bool changed=false;
    for (auto b=doc->begin(); b!=doc->end(); b=b.next())
    {
        bool visible = !hidden[b.blockNumber()];
        if (b.isVisible()!=visible)
        {
            b.setVisible(visible);
            b.setLineCount(visible ? qMax(1, b.layout()->lineCount()) : 0);
            changed=true;
        }
    }

    if (changed)
    {
        doc->markContentsDirty(0, doc->characterCount());
        viewport()->update();
        margin_->update();
        ensureCursorVisible();
    }
}


void IQISCADModelScriptEdit::setCollapsed(int regionIndex, bool collapsed)
{
    auto& r=foldRegions_[regionIndex];
    if (collapsed)
    {
        // move the cursor out of the lines, which will be hidden
        auto c=textCursor();
        if (hidesPosition(r, c.position()))
        {
            auto startBlock=document()->findBlock(r.begin);
            c.setPosition(startBlock.position()+startBlock.length()-1);
            setTextCursor(c);
        }
    }
    r.collapsed=collapsed;
    applyFolding();
}


void IQISCADModelScriptEdit::setAllCollapsed(
    bool collapsed,
    const std::function<bool(const FoldRegion&)>& filter )
{
    for (int i=0; i<int(foldRegions_.size()); ++i)
    {
        auto& r=foldRegions_[i];
        if (filter(r) && isFoldable(r))
        {
            if (collapsed)
            {
                setCollapsed(i, true);
            }
            else
            {
                r.collapsed=false;
            }
        }
    }
    applyFolding();
}


void IQISCADModelScriptEdit::collapseAllSketches()
{
    setAllCollapsed(
        true,
        [](const FoldRegion& r)
        {
            return r.command=="ParametricSketch" || r.command=="ConstrainedSketch";
        });
}


void IQISCADModelScriptEdit::collapseAll()
{
    setAllCollapsed(true, [](const FoldRegion&) { return true; });
}


void IQISCADModelScriptEdit::expandAll()
{
    setAllCollapsed(false, [](const FoldRegion&) { return true; });
}


void IQISCADModelScriptEdit::revealCursor()
{
    if (textCursor().block().isVisible())
        return;

    const int p=textCursor().position();
    for (auto& r: foldRegions_)
    {
        if (r.collapsed && hidesPosition(r, p))
            r.collapsed=false;
    }
    applyFolding();
}


void IQISCADModelScriptEdit::marginPaintEvent(QPaintEvent *event)
{
    QPainter painter(margin_);
    painter.fillRect(event->rect(), QColor(240, 240, 240));

    const QFontMetrics fm(font());
    const int markerSize = fm.height();
    const int numberWidth = margin_->width() - markerSize - 4;

    QTextBlock block = firstVisibleBlock();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());

    while (block.isValid() && top <= event->rect().bottom())
    {
        if (block.isVisible() && bottom >= event->rect().top())
        {
            painter.setPen(Qt::gray);
            painter.drawText(
                0, top, numberWidth, fm.height(),
                Qt::AlignRight, QString::number(block.blockNumber() + 1) );

            int ri=foldRegionStartingIn(block);
            if (ri>=0)
            {
                QRectF mr(numberWidth+4, top, markerSize, fm.height());
                mr.adjust(markerSize*0.25, markerSize*0.25, -markerSize*0.25, -markerSize*0.25);
                QPolygonF tri;
                if (hasCollapsedRegionStartingIn(block))
                {
                    tri << mr.topLeft() << QPointF(mr.right(), mr.center().y()) << mr.bottomLeft();
                }
                else
                {
                    tri << mr.topLeft() << mr.topRight() << QPointF(mr.center().x(), mr.bottom());
                }
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(90, 90, 90));
                painter.drawPolygon(tri);
                painter.setRenderHint(QPainter::Antialiasing, false);
            }
        }

        block = block.next();
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
    }
}


void IQISCADModelScriptEdit::marginMousePressEvent(QMouseEvent *event)
{
    QTextBlock block = firstVisibleBlock();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());

    while (block.isValid() && top <= event->pos().y())
    {
        if (block.isVisible() && event->pos().y() < bottom)
        {
            int ri=foldRegionStartingIn(block);
            if (ri>=0)
            {
                if (hasCollapsedRegionStartingIn(block))
                {
                    // expand all regions of this line, also nested ones
                    const int bb=block.position(), be=bb+block.length();
                    for (auto& r: foldRegions_)
                    {
                        if (r.begin>=bb && r.begin<be)
                            r.collapsed=false;
                    }
                    applyFolding();
                }
                else
                {
                    setCollapsed(ri, true);
                }
                margin_->update();
            }
            return;
        }
        block = block.next();
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
    }
}


void IQISCADModelScriptEdit::paintEvent(QPaintEvent *e)
{
    QPlainTextEdit::paintEvent(e);

    // placeholders at the end of the first line of collapsed regions
    QPainter painter(viewport());
    const QFontMetrics fm(font());
    const QString ph(QChar(0x2026)); // ...

    QTextBlock lastBlock;
    for (const auto& r: foldRegions_)
    {
        if (!r.collapsed || !isFoldable(r)) continue;

        auto block=document()->findBlock(r.begin);
        if (!block.isVisible() || block==lastBlock) continue;
        lastBlock=block;

        QRectF geo = blockBoundingGeometry(block).translated(contentOffset());
        if (geo.bottom()<e->rect().top() || geo.top()>e->rect().bottom()) continue;

        auto *layout=block.layout();
        if (!layout || layout->lineCount()<1) continue;
        QRectF lr = layout->lineAt(layout->lineCount()-1).naturalTextRect()
                    .translated(geo.topLeft());

        QRectF box(lr.right()+6, lr.top()+1, fm.horizontalAdvance(ph)+8, lr.height()-2);
        painter.setPen(Qt::gray);
        painter.setBrush(QColor(235, 235, 235));
        painter.drawRoundedRect(box, 3, 3);
        painter.drawText(box, Qt::AlignCenter, ph);
    }
}




// ================================================================
// completion
// ================================================================


namespace {

inline bool isIdentifierChar(QChar c)
{
    return c.isLetterOrNumber() || c==QChar('_');
}

inline bool isIdentifierStart(QChar c)
{
    return c.isLetter() || c==QChar('_');
}

/**
 * the operators for accessing members of a feature:
 * subfeature, scalar, point, vector, datum
 */
inline bool isAccessor(QChar c)
{
    return c==QChar('.') || c==QChar('$') || c==QChar('@')
           || c==QChar('!') || c==QChar('%');
}

}


QString IQISCADModelScriptEdit::identifierPrefix() const
{
    auto c=textCursor();
    const QString t=c.block().text();
    int e=c.positionInBlock();
    int b=e;
    while (b>0 && isIdentifierChar(t[b-1])) --b;
    // identifiers do not start with a digit
    while (b<e && t[b].isDigit()) ++b;
    return t.mid(b, e-b);
}


bool IQISCADModelScriptEdit::cursorInCommentOrString() const
{
    auto c=textCursor();
    auto pb=c.block().previous();
    return IQISCADSyntaxHighlighter::isInCommentOrString(
        c.block().text(), c.positionInBlock(),
        pb.isValid() ? pb.userState() : IQISCADSyntaxHighlighter::Normal );
}


QString IQISCADModelScriptEdit::commandSignature(const QString& command)
{
    static std::map<QString, QString> signatures;
    if (signatures.empty() && insight::cad::Feature::ruleDocumentationFunctions_)
    {
        for (const auto& rd: *insight::cad::Feature::ruleDocumentationFunctions_)
        {
            for (const auto& info: rd.second())
            {
                signatures[QString::fromStdString(info.command_)] =
                    QString::fromStdString(info.signature_);
            }
        }
    }
    auto i=signatures.find(command);
    if (i!=signatures.end())
        return command+i->second;
    return QString();
}


void IQISCADModelScriptEdit::updateKnownCommands()
{
    auto& cmds=knownCommands_;
    cmds.clear();

    if (insight::cad::Feature::ruleDocumentationFunctions_)
    {
        for (const auto& rd: *insight::cad::Feature::ruleDocumentationFunctions_)
        {
            for (const auto& info: rd.second())
            {
                cmds[QString::fromStdString(info.command_)]=IQISCADCompleter::Command;
            }
        }
    }

    if (syn_elem_dir_)
    {
        using insight::cad::parser::CommandKind;
        for (const auto& c: syn_elem_dir_->commands)
        {
            IQISCADCompleter::CandidateKind k = IQISCADCompleter::Command;
            switch (c.second)
            {
                case CommandKind::FeatureCommand: k=IQISCADCompleter::Command; break;
                case CommandKind::ScalarFunction:
                case CommandKind::VectorFunction:
                case CommandKind::FunctionCommand: k=IQISCADCompleter::Function; break;
                case CommandKind::PostprocCommand: k=IQISCADCompleter::PostprocCommand; break;
            }
            cmds[QString::fromStdString(c.first)]=k;
        }
    }
}


QString IQISCADModelScriptEdit::enclosingCommand(int pos) const
{
    const auto* doc=document();
    const auto& cmds=knownCommands_;

    // search backwards for an unmatched opening bracket
    int depth=0;
    const int limit=std::max(0, pos-20000);
    for (int i=std::min(pos, doc->characterCount()-1)-1; i>=limit; --i)
    {
        QChar c=doc->characterAt(i);
        if (c==QChar(')'))
        {
            ++depth;
        }
        else if (c==QChar('('))
        {
            if (depth>0)
            {
                --depth;
            }
            else
            {
                // the identifier in front of the bracket
                int e=i;
                while (e>0 && doc->characterAt(e-1).isSpace()) --e;
                int b=e;
                while (b>0 && isIdentifierChar(doc->characterAt(b-1))) --b;
                QString name;
                for (int k=b; k<e; ++k) name+=doc->characterAt(k);
                if (cmds.count(name))
                    return name;
                // e.g. a nested bracket expression: continue outside
            }
        }
        else if (c==QChar(';'))
        {
            // end of the previous statement (outside of submodel blocks)
            if (depth==0) break;
        }
    }
    return QString();
}


std::vector<IQISCADCompleter::Candidate>
IQISCADModelScriptEdit::completionCandidates(int pos) const
{
    using C=IQISCADCompleter;
    using insight::cad::parser::TokenKind;

    std::vector<C::Candidate> cands;
    const QString text=toPlainText();

    // after an accessor, only the members of the feature are offered
    auto mc=memberContext(pos);
    if (mc.valid)
        return memberCandidates(mc, pos, text);

    // keywords of the current command come first
    QString cmd=enclosingCommand(pos);
    if (!cmd.isEmpty())
    {
        QString sig=commandSignature(cmd);
        // keywords are the identifiers outside of <...> placeholders
        QString kws=sig.mid(cmd.size());
        kws.remove(QRegularExpression("<[^>\\]]*[>\\]]?"));
        auto it=QRegularExpression("[A-Za-z_][A-Za-z0-9_]*").globalMatch(kws);
        while (it.hasNext())
        {
            cands.push_back({it.next().captured(0), C::Keyword, _("keyword of ")+cmd});
        }
    }

    // commands
    for (const auto& c: knownCommands_)
    {
        cands.push_back({c.first, c.second, commandSignature(c.first)});
    }

    // predefined symbols
    for (const char* s: {"M_PI", "deg"})
        cands.push_back({s, C::Scalar, _("predefined scalar")});
    for (const char* s: {"O", "EX", "EY", "EZ"})
        cands.push_back({s, C::Vector, _("predefined vector")});
    for (const char* s: {"XY", "XZ", "YZ"})
        cands.push_back({s, C::Datum, _("predefined plane")});

    // submodel blocks, which contain the position
    std::vector<const FoldRegion*> enclosingBlocks;
    for (const auto& r: foldRegions_)
    {
        if (r.command.isEmpty() && r.begin<pos && pos<r.end)
            enclosingBlocks.push_back(&r);
    }

    // loop variables of enclosing for loops
    for (const auto* sb: enclosingBlocks)
    {
        for (const auto& r: foldRegions_)
        {
            if (r.command=="for" && r.begin<sb->begin && sb->end<=r.end)
            {
                static const QRegularExpression loopVar("^for\\s*\\(\\s*([A-Za-z_][A-Za-z0-9_]*)");
                auto m=loopVar.match(text.mid(r.begin, r.end-r.begin));
                if (m.hasMatch())
                    cands.push_back({m.captured(1), C::Scalar, _("loop variable")});
            }
        }
    }

    // defined symbols
    for (const auto& t: highlighter_->tokens())
    {
        if (t.begin>=pos) break;

        C::CandidateKind k;
        switch (t.kind)
        {
            case TokenKind::FeatureDef:
            case TokenKind::ComponentDef: k=C::Feature; break;
            case TokenKind::ScalarDef:
            case TokenKind::FunctionDef: k=C::Scalar; break;
            case TokenKind::VectorDef: k=C::Vector; break;
            case TokenKind::DatumDef: k=C::Datum; break;
            case TokenKind::SelectionDef: k=C::Selection; break;
            default: continue;
        }

        // symbols inside a submodel are only visible there
        if (!isVisibleAt(t, pos))
            continue;

        cands.push_back({text.mid(t.begin, t.end-t.begin), k, QString()});
    }

    return cands;
}


void IQISCADModelScriptEdit::showCompletion(bool explicitlyRequested)
{
    auto *popup=completer_->popup();

    if (cursorInCommentOrString())
    {
        popup->hide();
        return;
    }

    const QString prefix=identifierPrefix();
    const bool members=memberContext(textCursor().position()).valid;

    if (!popup->isVisible() || explicitlyRequested || members!=popupShowsMembers_)
    {
        completer_->setCandidates(completionCandidates(textCursor().position()));
        popupShowsMembers_=members;
    }

    completer_->setCompletionPrefix(prefix);

    if ( completer_->completionCount()==0
         || ( !explicitlyRequested && completer_->completionCount()==1
              && completer_->currentCompletion()==prefix ) )
    {
        popup->hide();
        return;
    }

    popup->setCurrentIndex(completer_->completionModel()->index(0, 0));

    QRect cr=cursorRect();
    cr.translate(viewport()->geometry().topLeft());
    cr.setWidth(std::min(
        700,
        popup->sizeHintForColumn(0) + popup->sizeHintForColumn(1)
            + popup->verticalScrollBar()->sizeHint().width() + 20 ));
    completer_->complete(cr);

    // the first entry is selected without user interaction
    onCompletionHighlighted(popup->currentIndex());
}


void IQISCADModelScriptEdit::insertCompletion(const QModelIndex& index)
{
    const QString completion=index.sibling(index.row(), 0).data().toString();
    const auto kind=IQISCADCompleter::CandidateKind(
        index.sibling(index.row(), 0).data(IQISCADCompleter::KindRole).toInt() );

    // keep the inserted feature highlighted in the viewer
    completionAccepted_ = (kind==IQISCADCompleter::Feature);

    auto c=textCursor();
    c.beginEditBlock();
    c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, identifierPrefix().size());
    c.insertText(completion);

    bool isCommand =
        kind==IQISCADCompleter::Command
        || kind==IQISCADCompleter::Function
        || kind==IQISCADCompleter::PostprocCommand;
    if (isCommand && document()->characterAt(c.position())!=QChar('('))
    {
        c.insertText("(");
    }
    c.endEditBlock();
    setTextCursor(c);

    if (isCommand)
    {
        QString sig=commandSignature(completion);
        if (!sig.isEmpty())
        {
            QToolTip::showText(
                viewport()->mapToGlobal(cursorRect().bottomLeft()), sig, this );
        }
    }
}


void IQISCADModelScriptEdit::updateCalltip()
{
    QString cmd=enclosingCommand(textCursor().position());
    if (cmd!=calltipCommand_)
    {
        calltipCommand_=cmd;
        QString sig=commandSignature(cmd);
        if (!sig.isEmpty())
        {
            Q_EMIT displayStatusMessage(sig);
        }
    }
}


void IQISCADModelScriptEdit::keyPressEvent(QKeyEvent *e)
{
    auto *popup=completer_->popup();

    if (popup->isVisible())
    {
        // these keys are handled by the completer
        switch (e->key())
        {
            case Qt::Key_Enter:
            case Qt::Key_Return:
            case Qt::Key_Escape:
            case Qt::Key_Tab:
            case Qt::Key_Backtab:
                e->ignore();
                return;
            default:
                break;
        }
    }

    if ( e->key()==Qt::Key_Space
         && (e->modifiers() & Qt::ControlModifier) )
    {
        if (e->modifiers() & Qt::ShiftModifier)
        {
            // show the signature of the current command
            QString sig=commandSignature(enclosingCommand(textCursor().position()));
            if (!sig.isEmpty())
            {
                QToolTip::showText(
                    viewport()->mapToGlobal(cursorRect().bottomLeft()), sig, this );
            }
        }
        else
        {
            showCompletion(true);
        }
        return;
    }

    QPlainTextEdit::keyPressEvent(e);

    const QString t=e->text();
    if (t.isEmpty() || (e->modifiers() & (Qt::ControlModifier|Qt::AltModifier)))
        return;

    const int autoCompletionMinPrefix=3;
    const QString prefix=identifierPrefix();
    const bool members=memberContext(textCursor().position()).valid;
    if (members && t.size()==1 && isAccessor(t[0]))
    {
        // the members of another feature
        popup->hide();
        showCompletion(false);
    }
    else if (popup->isVisible())
    {
        if (prefix.isEmpty() && !members)
            popup->hide();
        else
            showCompletion(false);
    }
    else if (prefix.size()>=autoCompletionMinPrefix && isIdentifierChar(t.back()))
    {
        showCompletion(false);
    }

    if (t==QLatin1String("(") || t==QLatin1String(","))
    {
        QString sig=commandSignature(enclosingCommand(textCursor().position()));
        if (!sig.isEmpty())
        {
            QToolTip::showText(
                viewport()->mapToGlobal(cursorRect().bottomLeft()), sig, this );
        }
    }
}




// ================================================================
// member completion
// ================================================================


void IQISCADModelScriptEdit::harvestBuiltMembers()
{
    builtMembers_.clear();

    auto pr=scheduler_->lastParseResult();
    if (!pr || !pr->model)
        return;

    int budget=5000;
    const int maxDepth=3;

    std::function<void(const QString&, insight::cad::FeaturePtr, int)> harvest =
        [&](const QString& path, insight::cad::FeaturePtr f, int depth)
    {
        if (!f || budget<=0) return;

        // the accessors build the feature, if it is not built:
        // only consider features which were built during the rebuild
        if (!f->valid()) return;

        BuiltMembers m;
        insight::cad::SubfeatureMap subs;
        try
        {
            subs=f->providedSubshapes();
            for (const auto& s: subs)
                m.subfeatures << QString::fromStdString(s.first);
            for (const auto& s: f->getDatumScalars())
                m.scalars << QString::fromStdString(s.first);
            for (const auto& s: f->getDatumPoints())
                m.points << QString::fromStdString(s.first);
            for (const auto& s: f->getDatumVectors())
                m.vectors << QString::fromStdString(s.first);
            for (const auto& s: f->providedDatums())
                m.datums << QString::fromStdString(s.first);
        }
        catch (...)
        {
            // completion information is optional
        }
        builtMembers_[path]=m;
        --budget;

        if (depth<maxDepth)
        {
            for (const auto& s: subs)
                harvest(path+"."+QString::fromStdString(s.first), s.second, depth+1);
        }
    };

    for (const auto& ms: pr->model->modelsteps())
    {
        harvest(QString::fromStdString(ms.first), ms.second, 0);
    }
}


IQISCADModelScriptEdit::MemberContext
IQISCADModelScriptEdit::memberContext(int pos) const
{
    const auto* doc=document();
    MemberContext mc;

    // skip the identifier prefix
    int i=pos;
    while (i>0 && isIdentifierChar(doc->characterAt(i-1))) --i;

    if (i==0 || !isAccessor(doc->characterAt(i-1)))
        return mc;
    mc.accessor=doc->characterAt(i-1);

    // the symbol chain in front of the accessor: a.b.c
    int e=i-1;
    for (;;)
    {
        int b=e;
        while (b>0 && isIdentifierChar(doc->characterAt(b-1))) --b;
        if (b==e || !isIdentifierStart(doc->characterAt(b)))
            return MemberContext(); // e.g. a number or a closing bracket

        QString id;
        for (int k=b; k<e; ++k) id+=doc->characterAt(k);
        mc.chain.prepend(id);

        if (b>0 && doc->characterAt(b-1)==QChar('.'))
            e=b-1;
        else
            break;
    }

    mc.valid=true;
    return mc;
}


const IQISCADModelScriptEdit::FoldRegion*
IQISCADModelScriptEdit::innermostBlock(int begin, int end) const
{
    const FoldRegion* scope=nullptr;
    for (const auto& r: foldRegions_)
    {
        if (r.command.isEmpty() && r.begin<begin && end<=r.end
            && (!scope || r.begin>scope->begin) )
            scope=&r;
    }
    return scope;
}


bool IQISCADModelScriptEdit::isVisibleAt(const IQISCADToken& def, int pos) const
{
    if (def.begin>=pos)
        return false;
    auto *scope=innermostBlock(def.begin, def.end);
    return !scope || (scope->begin<pos && pos<scope->end);
}


IQISCADModelScriptEdit::StaticScope
IQISCADModelScriptEdit::staticScopeOf(const IQISCADToken& def, const QString& text) const
{
    StaticScope sc;

    // the beginning of the right hand side of the assignment
    int i=def.end;
    auto skipBlanks = [&]() { while (i<text.size() && text[i].isSpace()) ++i; };
    skipBlanks();
    if (i<text.size() && text[i]==QChar(':'))
        ++i;
    else if (i+1<text.size() && text[i]==QChar('?') && text[i+1]==QChar('='))
        i+=2;
    else if (i<text.size() && text[i]==QChar('='))
        ++i;
    else
        return sc;
    skipBlanks();

    for (const auto& r: foldRegions_)
    {
        if (r.begin!=i) continue;

        if (r.command.isEmpty())
        {
            sc.kind=StaticScope::Block;
            sc.block=&r;
            return sc;
        }
        else if (r.command=="for")
        {
            // the loop body is the outermost submodel block inside the loop arguments
            for (const auto& b: foldRegions_)
            {
                if (b.command.isEmpty() && r.begin<b.begin && b.end<=r.end)
                {
                    sc.kind=StaticScope::Loop;
                    sc.block=&b;
                    return sc;
                }
            }
        }
    }
    return sc;
}


std::vector<IQISCADCompleter::Candidate>
IQISCADModelScriptEdit::memberCandidates(
    const MemberContext& mc, int pos, const QString& text ) const
{
    using C=IQISCADCompleter;
    using insight::cad::parser::TokenKind;

    std::vector<C::Candidate> cands;
    const auto& tokens=highlighter_->tokens();

    auto tokenText = [&text](const IQISCADToken& t)
    {
        return text.mid(t.begin, t.end-t.begin);
    };
    auto isFeatureDef = [](const IQISCADToken& t)
    {
        return t.kind==TokenKind::FeatureDef || t.kind==TokenKind::ComponentDef;
    };

    // ===== static information from the script

    // the last visible definition of the chain base
    const IQISCADToken* baseDef=nullptr;
    for (const auto& t: tokens)
    {
        if (t.begin>=pos) break;
        if ( (isFeatureDef(t) || t.kind==TokenKind::VectorDef)
             && tokenText(t)==mc.chain[0] && isVisibleAt(t, pos) )
            baseDef=&t;
    }

    // vector components
    static const QStringList predefinedVectors = {"O", "EX", "EY", "EZ"};
    if ( mc.accessor==QChar('.') && mc.chain.size()==1
         && ( (baseDef && baseDef->kind==TokenKind::VectorDef)
              || (!baseDef && predefinedVectors.contains(mc.chain[0])) ) )
    {
        for (const char* c: {"x", "y", "z"})
            cands.push_back({c, C::Scalar, _("vector component")});
        return cands;
    }

    StaticScope sc;
    if (baseDef && isFeatureDef(*baseDef))
        sc=staticScopeOf(*baseDef, text);

    static const QRegularExpression instanceName("^instance(Final|[0-9]+)$");
    for (int k=1; k<mc.chain.size() && sc.kind!=StaticScope::None; ++k)
    {
        if (sc.kind==StaticScope::Block)
        {
            StaticScope next;
            for (const auto& t: tokens)
            {
                if ( isFeatureDef(t) && innermostBlock(t.begin, t.end)==sc.block
                     && tokenText(t)==mc.chain[k] )
                {
                    next=staticScopeOf(t, text);
                }
            }
            sc=next;
        }
        else // loop: each instance is a copy of the body
        {
            if (instanceName.match(mc.chain[k]).hasMatch())
                sc.kind=StaticScope::Block;
            else
                sc=StaticScope();
        }
    }

    if (sc.kind==StaticScope::Block)
    {
        for (const auto& t: tokens)
        {
            if (innermostBlock(t.begin, t.end)!=sc.block) continue;

            if (mc.accessor==QChar('.') && isFeatureDef(t))
                cands.push_back({tokenText(t), C::Feature, QString()});
            else if (mc.accessor==QChar('$') && t.kind==TokenKind::ScalarDef)
                cands.push_back({tokenText(t), C::Scalar, QString()});
            else if (mc.accessor==QChar('@') && t.kind==TokenKind::VectorDef)
                cands.push_back({tokenText(t), C::Vector, QString()});
            else if (mc.accessor==QChar('%') && t.kind==TokenKind::DatumDef)
                cands.push_back({tokenText(t), C::Datum, QString()});
        }
    }
    else if (sc.kind==StaticScope::Loop && mc.accessor==QChar('.'))
    {
        cands.push_back({"instanceFinal", C::Feature, _("last loop instance")});
    }

    // ===== information from the last rebuild
    // (after the static information: names, which are still in the script,
    // shall not be marked as possibly outdated)
    auto bm=builtMembers_.find(mc.chain.join('.'));
    if (bm!=builtMembers_.end())
    {
        const QStringList* names=nullptr;
        C::CandidateKind kind=C::Feature;
        switch (mc.accessor.toLatin1())
        {
            case '.': names=&bm->second.subfeatures; kind=C::Feature; break;
            case '$': names=&bm->second.scalars; kind=C::Scalar; break;
            case '@': names=&bm->second.points; kind=C::Vector; break;
            case '!': names=&bm->second.vectors; kind=C::Vector; break;
            case '%': names=&bm->second.datums; kind=C::Datum; break;
        }
        if (names)
        {
            QString detail=C::kindDescription(kind)+" "+_("(from last rebuild)");
            for (const auto& n: *names)
                cands.push_back({n, kind, detail});
        }
    }

    return cands;
}




// ================================================================
// display of the feature highlighted in the completion popup
// ================================================================


insight::cad::FeaturePtr IQISCADModelScriptEdit::resolveFeature(
    const QStringList& chain, int pos ) const
{
    using insight::cad::FeaturePtr;
    using insight::cad::parser::TokenKind;

    if (chain.isEmpty())
        return FeaturePtr();

    const std::string baseName=chain[0].toStdString();
    FeaturePtr f;

    // the visible definition of the base symbol
    // (also inside submodels, where the model has no table)
    if (syn_elem_dir_)
    {
        const QString text=toPlainText();
        const IQISCADToken* baseDef=nullptr;
        for (const auto& t: highlighter_->tokens())
        {
            if (t.begin>=pos) break;
            if ( (t.kind==TokenKind::FeatureDef || t.kind==TokenKind::ComponentDef)
                 && text.mid(t.begin, t.end-t.begin)==chain[0]
                 && isVisibleAt(t, pos) )
                baseDef=&t;
        }
        if (baseDef)
        {
            auto se=syn_elem_dir_->findElement(parserPosition(baseDef->begin));
            if (auto *fp=boost::get<FeaturePtr>(&se))
            {
                // guard against positions, which are outdated by edits
                if (*fp && (*fp)->featureSymbolName()==baseName)
                    f=*fp;
            }
        }
    }

    // top level symbols of the last parsed model
    if (!f)
    {
        if (auto pr=scheduler_->lastParseResult())
        {
            if (pr->model)
            {
                const auto& ms=pr->model->modelsteps();
                auto i=ms.find(baseName);
                if (i!=ms.end())
                    f=i->second;
            }
        }
    }

    if (!f)
        return FeaturePtr();

    // the same, as the parser creates for "base.sub"
    for (int k=1; k<chain.size(); ++k)
    {
        f=insight::cad::Subfeature::create(f, chain[k].toStdString());
    }
    return f;
}


void IQISCADModelScriptEdit::onCompletionHighlighted(const QModelIndex& index)
{
    exposeTimer_->stop();

    if (!index.isValid())
        return;

    auto i0=index.sibling(index.row(), 0);
    auto kind=IQISCADCompleter::CandidateKind(i0.data(IQISCADCompleter::KindRole).toInt());
    if (kind!=IQISCADCompleter::Feature)
        return;

    QStringList chain;
    if (popupShowsMembers_)
    {
        auto mc=memberContext(textCursor().position());
        if (!mc.valid || mc.accessor!=QChar('.'))
            return;
        chain=mc.chain;
    }
    chain << i0.data().toString();

    pendingExposeChain_=chain;
    exposeTimer_->start();
}


bool IQISCADModelScriptEdit::eventFilter(QObject *watched, QEvent *event)
{
    if (completer_ && watched==completer_->popup() && event->type()==QEvent::Hide)
    {
        exposeTimer_->stop();

        // QCompleter hides the popup before the completion is inserted:
        // decide later, whether the previous highlighting is restored
        QTimer::singleShot(0, this,
            [this]()
            {
                if (!completionAccepted_ && !completer_->popup()->isVisible())
                {
                    focusElementAtCursor();
                }
                completionAccepted_=false;
            });
    }
    return QPlainTextEdit::eventFilter(watched, event);
}
