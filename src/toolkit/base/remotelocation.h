#ifndef INSIGHT_REMOTELOCATION_H
#define INSIGHT_REMOTELOCATION_H

#include "base/boost_include.h"
#include "base/taskspoolerinterface.h"
#include "boost/process/v1.hpp"

#include "remoteserverlist.h"




namespace insight
{




/**
 * @brief The RemoteLocation class
 * points to a directory on a remote host
 * can be validated (i.e. remote directory does not yet exist; remote host is not running)
 * or active (directory exists, remote host is up)
 */
class RemoteLocation
{
protected:
  RemoteServer::ConfigPtr serverConfig_;
  RemoteServerPtr serverInstance_;

  /**
   * @brief remoteDir_
   * basolute path on remote host
   */
  boost::filesystem::path remoteDir_;
  bool autoCreateRemoteDir_, isTemporaryStorage_;

  /**
   * @brief port_
   * store some associated port on remote host, required for analyze server
   */
  int port_;

  virtual void removeRemoteDir();

  bool isValidated_;

  void validate(); // should not throw
  void assertValid() const;

public:

  static bool remoteLocationConfigIsValid( const boost::filesystem::path& mf );

  /**
   * @brief tryConnect
   * check, if the server is running and the remote directory exists.
   * Does not launch the server and does not throw.
   * @return
   * true, if the location is active afterwards
   */
  bool tryConnect();

  /**
   * @brief markInactive
   * the server is known to be stopped: forget the instance
   * (without any remote communication)
   */
  void markInactive();
    /**
     * @brief RemoteLocation
     * copies configuration from another remote location container
     * @param orec
     */
    RemoteLocation(const RemoteLocation& orec);

    /**
     * @brief RemoteLocation
     * read settings of existing remote location from configuration file
     * @param mf
     */
    RemoteLocation(const boost::filesystem::path& mf, bool skipValidation=false);

    /**
     * @brief RemoteLocation
     * Construct from remote server info
     * @param rsc
     * remote server configuration
     * @param remotePath
     * directory (absolute on remote machine).
     * If empty, it will be auto-created and its name can be queried using remoteDir().
     */
    RemoteLocation(RemoteServer::ConfigPtr rsc,
                   const boost::filesystem::path& remotePath = "",
                   bool autoCreateRemoteDir = false,
                   bool isTemporaryStorage = false );



    // ====================================================================================
    // ======== query functions
    RemoteServerPtr server() const;
    const RemoteServer::Config& serverConfig() const;
    std::string serverLabel() const;

    /**
     * @brief hostName
     * attempt to find a hostName. Not recommended to use.
     * Returns emty string, if hostname is not suitable.
     * @return
     */
    std::string hostName() const;

    const boost::filesystem::path& remoteDir() const;


    // ====================================================================================
    // ======== init /deinit

    void initialize(bool findFreeRemotePort = false);
    virtual void cleanup(bool forceRemoval=false);

    // ==================================openfoam==================================================
    // ======== query remote location

    bool serverIsAvailable() const;

    /**
     * @brief remoteDirExists
     * checks, if remote dir is existing
     * @return
     */
    bool remoteDirExists() const;

    std::vector<bfs_path> remoteLS() const;
    std::vector<bfs_path> remoteSubdirs() const;


    std::string remoteSourceOFEnvStatement() const;


    // ====================================================================================
    // ======== action functions

//    virtual int execRemoteCmd(const std::string& cmd, bool throwOnFail=true);
    template<typename ...Args>
    int execRemoteCmd(const std::string& command, bool throwOnFail = true, Args&&... addArgs)
    {
      insight::CurrentExceptionContext ex("executing command in remote location");
      assertValid();

      std::ostringstream cmd;
      cmd
          << "export TS_SOCKET="<<socket()<<";"
          << remoteSourceOFEnvStatement()
          << "cd "<<remoteDir_<<" && (" << command << ")";

      insight::dbg()<<cmd.str()<<std::endl;

      return server()->executeCommand(cmd.str(), throwOnFail, std::forward<Args>(addArgs)...);
    }


    /**
     * @brief putFile
     * copy single file to remote
     * @param localFile
     * path to local file
     * @param remmoteFileName
     * path to remote file, relative to remote dir
     */
    virtual void putFile
    (
        const boost::filesystem::path& localFile,
        const boost::filesystem::path& remoteFileName,
        std::function<void(int progress,const std::string& status_text)> progress_callback =
                            std::function<void(int,const std::string&)>()
    );

    virtual void syncToRemote
    (
        const boost::filesystem::path& localDir,
        bool includeProcessorDirectories,
        const std::vector<std::string>& exclude_pattern = std::vector<std::string>(),
        std::function<void(int progress,const std::string& status_text)> progress_callback =
                            std::function<void(int,const std::string&)>(),
        const std::vector<boost::filesystem::path>& selection =
                            std::vector<boost::filesystem::path>()
    );
    virtual void syncToLocal
    (
        const boost::filesystem::path& localDir,
        bool includeProcessorDirectories,
        bool skipTimeSteps=false,
        const std::vector<std::string>& exclude_pattern = std::vector<std::string>(),
        std::function<void(int progress,const std::string& status_text)> progress_callback =
                            std::function<void(int,const std::string&)>(),
        const std::vector<boost::filesystem::path>& selection =
                            std::vector<boost::filesystem::path>()
    );


    // ====================================================================================
    // ======== queue commands

    boost::filesystem::path socket() const;

    void queueRemoteCommand(const std::string& command, bool waitForPreviousFinished=true);
    void waitRemoteQueueFinished();
    void waitLastCommandFinished();

    void cancelRemoteCommands();


    void writeConfigFile(
        const boost::filesystem::path& cfgf
        ) const;

    bool isActive() const;
    bool isTemporaryStorage() const;

    int port() const;
};




} // namespace insight

#endif // INSIGHT_REMOTELOCATION_H
