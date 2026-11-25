#ifndef INSIGHT_REMOTESERVER_H
#define INSIGHT_REMOTESERVER_H


#include <boost/filesystem.hpp>
#include <boost/regex.hpp>
#include <boost/optional.hpp>
#include "base/exception.h"

#include "boost/process/v1.hpp"
#include "boost/process/v1/child.hpp"
#include "boost/process/v1/async.hpp"

#include "rapidxml/rapidxml.hpp"
namespace insight {


/**
 * @brief shellQuote
 * quote a string (e.g. a path) for literal use in a POSIX shell command line:
 * wrapped in single quotes, contained single quotes are escaped
 */
std::string shellQuote(const std::string& s);






/**
 * @brief The RemoteServer class
 * represents a running server.
 * Server is brought up, if needed, when an object of this class is created.
 * If destructable (e.g. containers), this is not done upon
 * object destruction but has to be executed explicitly.
 */
class RemoteServer
{
public:

  /**
   * @brief The Config class
   * stores server info, the base class stores the label
   * Represents all the information that can be provided without the server actually running
   */

  struct Config;
  typedef std::shared_ptr<Config> ConfigPtr;

  struct Config : public std::string
  {
    boost::filesystem::path defaultDirectory_;
    int np_;
    bool originatedFromExpansion_;

    Config(const boost::filesystem::path& bp, int np);

    virtual bool isDynamicallyAllocated() const =0;

    /**
     * @brief create
     * read configuration
     * @param e
     * @return
     */
    static std::shared_ptr<Config> create(rapidxml::xml_node<> *e);

    /**
     * @brief getInstanceIfRunning
     * attempt to connect
     * @return
     * nullptr, if not running
     */
    virtual std::shared_ptr<RemoteServer> getInstanceIfRunning() const;

    // some query functions

    /**
     * @brief checkIfRunning
     * check, if the server is actually running
     * @return
     */
    virtual bool isRunning() const =0;

    /**
     * @brief occupiedProcessors
     * check, how many processors on the machine are occupied by processes
     * @return
     */
    virtual int occupiedProcessors(int* nProcAvail=nullptr) const =0;

    /**
     * @brief unoccupiedProcessors
     * return, how many processors are free on the machine
     * @return
     */
    int unoccupiedProcessors() const;

    bool isUnoccupied() const;

#ifndef SWIG
    /**
     * processor load, counted in physical cores
     * (hyperthreads of one core count as a single processor)
     */
    struct ProcessorLoad
    {
        int nProcessors = 0;
        /**
         * number of physical cores, which are (nearly) fully utilized
         */
        int nFullyOccupied = 0;
        /**
         * average utilization of all physical cores, between 0 and 1
         */
        double utilization = 0.;
    };

    /**
     * @brief processorLoad
     * measure the current processor load on the running machine
     * (takes about one second).
     * @return
     * the load or nothing, if it could not be determined.
     * Does not throw.
     */
    virtual boost::optional<ProcessorLoad> processorLoad() const;
#endif

    /**
     * @brief instance
     * attempts to connect and launches a new instance, if necessary
     * @return
     * instance or exception, if instance could not be launched
     */
    virtual std::shared_ptr<RemoteServer> instance() const =0;


    virtual std::pair<boost::filesystem::path,std::vector<std::string> >
    commandAndArgs(const std::string& command) const =0;

    template<typename ...Args>
    int executeCommand(const std::string& command, Args&&... addArgs) const
    {
        insight::CurrentExceptionContext ex(
            "executing command \"%s\" on remote server %s",
            command.c_str(), c_str() );

        auto c_and_a = commandAndArgs(command);
        // no boost::process::system: its internal io_service interferes
        // with concurrently running asynchronous processes (see runCommand)
        boost::process::child c(
            c_and_a.first, boost::process::args(c_and_a.second),
            std::forward<Args>(addArgs)...
            );
        c.wait();
        return c.exit_code();
    }

    struct CommandResult
    {
        int exitCode = -1;
        std::string out, err;
    };

    /**
     * @brief runCommand
     * execute command on the server and capture its output.
     * stdout and stderr are read while the command runs,
     * so that large outputs cannot block the command.
     * Use this instead of executeCommand, if the output is needed.
     */
    CommandResult runCommand(const std::string& command) const;

    virtual void save(
        rapidxml::xml_node<> *e,
        rapidxml::xml_document<>& doc ) const;

    virtual ConfigPtr clone() const =0;

    virtual bool isExpandable() const;
    virtual ConfigPtr expanded(int id) const;
    inline bool wasExpanded() const { return originatedFromExpansion_; }

    virtual bool canBeLaunched() const =0;
    virtual bool canBeShutDown() const =0;

    /**
     * the instance can be created (e.g. a cloud instance) and its existence checked
     */
    virtual bool canBeCreated() const;
    /**
     * the instance can be disposed (deleted)
     */
    virtual bool canBeDisposed() const;

#ifndef SWIG
    typedef std::function<void(const std::string& line)> OutputLineCallback;

    /**
     * @brief launch
     * launch the server, if it is not running (creating the instance before,
     * if it does not exist and can be created), and wait until it is reachable.
     * Throws on failure.
     * @param outputLine
     * receives the console output of the launch (from a different thread
     * than the caller's, possibly). If empty, the output goes to the console.
     */
    virtual void launch(OutputLineCallback outputLine = OutputLineCallback()) const;

    /**
     * @brief shutdown
     * stop the server by executing its shutdown command.
     * Throws, if the server cannot be shut down or the command fails.
     * @param outputLine
     * receives the console output (see launch)
     */
    virtual void shutdown(OutputLineCallback outputLine = OutputLineCallback()) const;

    /**
     * @brief exists
     * check, if the instance exists (by the existence check command).
     * Does not throw.
     * @return
     * nothing, if the existence cannot be checked
     */
    virtual boost::optional<bool> exists() const;

    /**
     * @brief dispose
     * delete the instance: shut it down before, if it is running.
     * Throws, if the instance cannot be disposed or a command fails.
     * @param outputLine
     * receives the console output (see launch)
     */
    virtual void dispose(OutputLineCallback outputLine = OutputLineCallback()) const;
#endif
  };


public:

  RemoteServer();
  virtual ~RemoteServer();

  virtual void destroyIfPossible();

  virtual const Config& config() const =0;
  std::string serverLabel() const;

  /**
   * @brief assertRunning
   * check if the server is actually really running.
   * Throw an exception, if not.
   */
  void assertRunning() const
  {
      insight::assertion(
          config().isRunning(),
          "the remote machine %s was expected to be running but is not",
          serverLabel().c_str()
          );
  }

  template<typename ...Args>
  int executeCommand(const std::string& command, bool throwOnFail, Args&&... addArgs) const
  {
      if (throwOnFail) assertRunning();

      auto ret = config().executeCommand(
          command, std::forward<Args>(addArgs)...);

      if ( throwOnFail && (ret != 0) )
      {
          throw insight::Exception(
              "Could not execute command on server %s: \"%s\"",
              serverLabel().c_str(), command.c_str() );
      }

      return ret;
  }

  template<class ...Args>
  std::unique_ptr<boost::process::child>
  launchCommand(const std::string& command, Args&&... addArgs)
  {
    insight::CurrentExceptionContext ex("executing command on remote host: "+command);
    assertRunning();

    auto c_and_a = config().commandAndArgs(command);
    return std::unique_ptr<boost::process::child>(new boost::process::child(
                c_and_a.first, boost::process::args(c_and_a.second),
                std::forward<Args>(addArgs)...
          ));
  }




  struct BackgroundJob
  {
  protected:
    RemoteServer& server_;
  public:
    BackgroundJob(RemoteServer& server);
    virtual void kill() =0;

    /**
     * @brief isRunning
     * check on the server, whether the job (or one of its child processes) is still alive
     */
    virtual bool isRunning() =0;
  };
  typedef std::shared_ptr<BackgroundJob> BackgroundJobPtr;

  typedef std::pair<boost::regex, std::vector<std::string>*> ExpectedOutput;

  static void lookForPattern(
          std::istream& is,
          const std::vector<ExpectedOutput>& expectedOutputBeforeDetach
          );

  virtual BackgroundJobPtr launchBackgroundProcess(
          const std::string& cmd,
          const std::vector<ExpectedOutput>& expectedOutputBeforeDetach = {}
          ) =0;




  virtual void putFile
  (
      const boost::filesystem::path& localFilePath,
      const boost::filesystem::path& remoteFilePath,
      std::function<void(int progress,const std::string& status_text)> progress_callback =
                          std::function<void(int,const std::string&)>()
  ) =0;

#ifndef SWIG
  struct RemoteStream {
      virtual ~RemoteStream();
      inline std::ostream& operator()() { return stream(); };
      inline operator std::ostream& () { return stream(); };
      virtual std::ostream& stream() =0;

      /**
       * @brief close
       * finish the transfer.
       * Throws, if the remote file could not be written.
       * Should always be called explicitly: the destructor can only issue a warning.
       */
      virtual void close() =0;
  };

  virtual std::unique_ptr<RemoteStream> remoteOFStream
    (
        const boost::filesystem::path& remoteFilePath,
        int totalBytes,
        std::function<void(int progress,const std::string& status_text)> progress_callback =
            std::function<void(int,const std::string&)>()
    ) =0;
#endif

  /**
   * @brief setTransferBandWidthLimit
   * set a bandwidth limit for sync transfer
   * @param kBPerSecond
   * maximum bandwidth
   */
  virtual void setTransferBandWidthLimit(int kBPerSecond);

  /**
   * @brief transferBandWidthLimit
   * return the set sync transfer bandwidth limit
   * @return
   */
  virtual int transferBandWidthLimit() const;

  virtual void syncToRemote
  (
      const boost::filesystem::path& localDir,
      const boost::filesystem::path& remoteDir,
      bool includeProcessorDirectories,
      const std::vector<std::string>& exclude_pattern = std::vector<std::string>(),
      std::function<void(int progress,const std::string& status_text)> progress_callback =
                          std::function<void(int,const std::string&)>(),
      const std::vector<boost::filesystem::path>& selection =
                          std::vector<boost::filesystem::path>()
  ) =0;

  virtual void syncToLocal
  (
      const boost::filesystem::path& localDir,
      const boost::filesystem::path& remoteDir,
      bool includeProcessorDirectories,
      const std::vector<std::string>& exclude_pattern = std::vector<std::string>(),
      std::function<void(int progress,const std::string& status_text)> progress_callback =
                          std::function<void(int,const std::string&)>(),
      const std::vector<boost::filesystem::path>& selection =
                          std::vector<boost::filesystem::path>()
  ) =0;

protected:
  /**
   * @brief rsyncSelectionFilter
   * create rsync filter rules, which restrict a transfer to the selected items
   * @param selection
   * paths (files or directories) relative to the transferred directory.
   * If empty, no rules are created (everything is transferred).
   * @param rulesBeforeExcludes
   * rules to be placed before the default exclude rules:
   * include the parent directories and the selected items themselves
   * (so that explicitly selected items are transferred, even if they match an exclude pattern)
   * @param rulesAfterExcludes
   * rules to be placed after the exclude rules:
   * include the contents of the selected directories, exclude everything else
   */
  static void rsyncSelectionFilter(
      const std::vector<boost::filesystem::path>& selection,
      std::vector<std::string>& rulesBeforeExcludes,
      std::vector<std::string>& rulesAfterExcludes );

public:

  virtual bool checkIfDirectoryExists(const boost::filesystem::path& dir) =0;
  virtual boost::filesystem::path getTemporaryDirectoryName(const boost::filesystem::path& templatePath) =0;
  virtual void createDirectory(const boost::filesystem::path& remoteDirectory) =0;
  virtual void removeDirectory(const boost::filesystem::path& remoteDirectory) =0;
  virtual std::vector<boost::filesystem::path> listRemoteDirectory(const boost::filesystem::path& remoteDirectory) =0;
  virtual std::vector<boost::filesystem::path> listRemoteSubdirectories(const boost::filesystem::path& remoteDirectory) =0;

  class PortMapping
  {
  public:
    virtual ~PortMapping();

    virtual int localListenerPort(int remoteListenerPort) const;
    virtual int remoteListenerPort(int localListenerPort) const;
  };

  virtual int findFreeRemotePort() const =0;

  typedef std::shared_ptr<PortMapping> PortMappingPtr;
  virtual PortMappingPtr makePortsAccessible(
      const std::set<int>& remoteListenerPorts,
      const std::set<int>& localListenerPorts
      );

  virtual std::string IPaddress() const;
};


typedef std::shared_ptr<RemoteServer> RemoteServerPtr;


class RemoteServerPoolConfig
{
public:
    RemoteServerPoolConfig(rapidxml::xml_node<> *e);

    RemoteServer::ConfigPtr configTemplate_;
    int maxSize_;
    int np_;

    void save(rapidxml::xml_node<> *e, rapidxml::xml_document<>& doc) const;
};

bool operator<(
    const RemoteServerPoolConfig& p1,
    const RemoteServerPoolConfig& p2 );

} // namespace insight

#endif // INSIGHT_REMOTESERVER_H
