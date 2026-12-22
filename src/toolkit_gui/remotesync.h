#ifndef REMOTESYNC_H
#define REMOTESYNC_H

#include "toolkit_gui_export.h"

#include "base/insightthread.h"
#include "base/remoteexecution.h"

#include <QThread>


namespace insight {


class TOOLKIT_GUI_EXPORT RunSyncToRemote
: public QObject, public insight::Thread
{
  Q_OBJECT

  insight::RemoteExecutionConfig& rec_;
  bool includeProcDirs_;
  std::vector<boost::filesystem::path> selection_;
  std::exception_ptr failure_;

public:
  /**
   * @param selection
   * files and directories (relative to the local directory) to transfer.
   * If empty, the complete directory is synchronized.
   */
  RunSyncToRemote(
      insight::RemoteExecutionConfig& rec, bool includeProcDirs,
      const std::vector<boost::filesystem::path>& selection = {} );

  void start();

  /**
   * join the transfer thread and rethrow the transfer error, if any
   */
  void wait();

Q_SIGNALS:
  void progressValueChanged(int progress);
  void progressTextChanged(const QString& text);

  /**
   * emitted after successful completion only
   */
  void transferFinished();

  /**
   * emitted, if the transfer was stopped by interrupt()
   */
  void transferInterrupted();

  /**
   * emitted, if the transfer failed with an error
   */
  void transferFailed(const QString& errorMessage);
};




class TOOLKIT_GUI_EXPORT RunSyncToLocal
: public QObject, public insight::Thread
{
  Q_OBJECT

  insight::RemoteExecutionConfig& rec_;
  bool includeProcDirs_;
  std::vector<boost::filesystem::path> selection_;
  std::exception_ptr failure_;

public:
  /**
   * @param selection
   * files and directories (relative to the remote directory) to transfer.
   * If empty, the complete directory is synchronized.
   */
  RunSyncToLocal(
      insight::RemoteExecutionConfig& rec, bool includeProcDirs,
      const std::vector<boost::filesystem::path>& selection = {} );

  void start();

  /**
   * join the transfer thread and rethrow the transfer error, if any
   */
  void wait();

Q_SIGNALS:
  void progressValueChanged(int progress);
  void progressTextChanged(const QString& text);

  /**
   * emitted after successful completion only
   */
  void transferFinished();

  /**
   * emitted, if the transfer was stopped by interrupt()
   */
  void transferInterrupted();

  /**
   * emitted, if the transfer failed with an error
   */
  void transferFailed(const QString& errorMessage);
};


}


#endif // REMOTESYNC_H
