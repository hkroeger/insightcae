#ifndef INSIGHT_WSLLINUXSERVER_H
#define INSIGHT_WSLLINUXSERVER_H

#include "base/linuxremoteserver.h"
#include "toolkitversion.h"

namespace insight {


/**
 * @brief parseWslVersion
 * extract the WSL version of a distribution from the output of "wsl --list --verbose"
 * @param listOutput
 * output of wsl.exe, already converted to UTF-8
 * @param distributionLabel
 * name of the WSL distribution
 * @return
 * WSL version or -1, if it could not be determined
 */
int parseWslVersion(
    const std::string& listOutput,
    const std::string& distributionLabel );


/**
 * @brief wslBashScript
 * wraps a shell command into a script for "bash -c", which contains
 * neither double quotes nor backslashes (the command is transported base64-encoded).
 * boost.process (Windows) doubles embedded double quotes when building the
 * command line of wsl.exe, which wsl.exe does not parse back correctly:
 * the argument gets split (bash reports "unexpected EOF while looking for matching ...").
 * An argument without double quotes and backslashes always survives the round trip intact.
 */
std::string wslBashScript(const std::string& command);


/**
 * @brief The WSLLinuxServer class
 * local WSL instance (not on a remote machine!)
 */
class WSLLinuxServer
    : public LinuxRemoteServer
{
public:
  struct Config : public LinuxRemoteServer::Config
  {
    std::string distributionLabel_;

    Config(
        const boost::filesystem::path& bp,
        int np,
        const std::string& distributionLabel );

    Config(rapidxml::xml_node<> *e);

    std::shared_ptr<RemoteServer> instance() const override;

    std::pair<boost::filesystem::path,std::vector<std::string> >
    commandAndArgs(const std::string& command) const override;

    bool isDynamicallyAllocated() const override;

    void save(rapidxml::xml_node<> *e, rapidxml::xml_document<>& doc) const override;

    ConfigPtr clone() const override;

    bool canBeLaunched() const override;
    bool canBeShutDown() const override;

  };

protected:
  Config serverConfig_;

  void runRsync
  (
      const std::vector<std::string>& args,
      std::function<void(int,const std::string&)> pf
  );


public:
  WSLLinuxServer(const Config& serverConfig);

  const RemoteServer::Config& config() const override;
  const std::string& myDistributionLabel() const;
  const Config& WSLServerConfig() const;

//  int executeCommand(const std::string& command, bool throwOnFail) override;
  static boost::filesystem::path WSLcommand();

  bool launchingProcessMustOutliveJob() const override;

  void putFile
  (
      const boost::filesystem::path& localFilePath,
      const boost::filesystem::path& remoteFilePath,
      std::function<void(int progress,const std::string& status_text)> progress_callback =
                          std::function<void(int,const std::string&)>()
  ) override;

  void syncToRemote
  (
      const boost::filesystem::path& localDir,
      const boost::filesystem::path& remoteDir,
      bool includeProcessorDirectories,
      const std::vector<std::string>& exclude_pattern = std::vector<std::string>(),
      std::function<void(int progress,const std::string& status_text)> progress_callback =
                          std::function<void(int,const std::string&)>(),
      const std::vector<boost::filesystem::path>& selection =
                          std::vector<boost::filesystem::path>()
  ) override;

  void syncToLocal
  (
      const boost::filesystem::path& localDir,
      const boost::filesystem::path& remoteDir,
      bool includeProcessorDirectories,
      const std::vector<std::string>& exclude_pattern = std::vector<std::string>(),
      std::function<void(int progress,const std::string& status_text)> progress_callback =
                          std::function<void(int,const std::string&)>(),
      const std::vector<boost::filesystem::path>& selection =
                          std::vector<boost::filesystem::path>()
  ) override;


  static std::string defaultRepositoryURL(const ToolkitVersion& tv = ToolkitVersion::current() );
  static std::string installationPackageName(const ToolkitVersion& tv = ToolkitVersion::current() );
  static std::string defaultWSLDistributionName(const ToolkitVersion& tv = ToolkitVersion::current() );

  static std::vector<std::string> listWSLDistributions();

  ToolkitVersion checkInstalledVersion();
  void updateInstallation(
          std::function<void(const std::string&)> logCallback = [](const std::string&){}
          );

  int detectWslVersion() const;

  std::string getDefaultRouteDeviceName();
  std::string getWslIp();

  std::string IPaddress() const override;
};


} // namespace insight

#endif // INSIGHT_WSLLINUXSERVER_H
