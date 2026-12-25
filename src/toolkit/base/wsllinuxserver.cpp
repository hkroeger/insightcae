#include "wsllinuxserver.h"

#include <algorithm>
#include <cstdlib>
#include <regex>
#include <codecvt>

#include "base/exception.h"
#include "base/rsyncoutputanalyzer.h"
#include "base/rapidxml.h"
#include "base/tools.h"
#include "base/shelltools.h"
#include "base/base64.h"
#include "openfoam/openfoamcase.h"

#include "rapidxml/rapidxml_print.hpp"


using namespace std;
using namespace boost;

namespace insight {




WSLLinuxServer::Config::Config(
        const boost::filesystem::path& bp,
        int np,
        const std::string& distributionLabel )
  : LinuxRemoteServer::Config(bp, np),
    distributionLabel_(distributionLabel)
{}




WSLLinuxServer::Config::Config(rapidxml::xml_node<> *e)
  :LinuxRemoteServer::Config(
     getMandatoryAttribute<boost::filesystem::path>(*e, "baseDirectory"),
     getOptionalAttributeOrDefault(*e, "np", 1)
    ),
    distributionLabel_(getMandatoryAttribute(*e, "distributionLabel"))
{}






std::shared_ptr<RemoteServer> WSLLinuxServer::Config::instance() const
{
  return std::make_shared<WSLLinuxServer>( *this );
}


std::string wslBashScript(const std::string& command)
{
    // "source" runs the command in the calling shell itself,
    // so "$!", "wait", "exit" etc. behave as with "bash -c <command>"
    return "source <(base64 -d <<<"+base64_encode(command)+")";
}


std::pair<boost::filesystem::path,std::vector<std::string> >
WSLLinuxServer::Config::commandAndArgs(const std::string& command) const
{
    // --exec: bash is started directly. With "--", wsl.exe would pass the
    // command line to the default shell of the distribution, which parses it
    // once more (e.g. "$!" or "$$" would be expanded by that shell).
    // This way, the command is evaluated exactly once (as with ssh).
    // The command is passed base64-encoded, see wslBashScript.
    return {
        WSLcommand(),
        { "-d", distributionLabel_,
         "--exec", "bash", "-lc", wslBashScript(command) }
    };
}


bool WSLLinuxServer::Config::isDynamicallyAllocated() const
{
  return false;
}




void WSLLinuxServer::Config::save(rapidxml::xml_node<> *e, rapidxml::xml_document<>& doc) const
{
    RemoteServer::Config::save(e, doc);
    appendAttribute(doc, *e, "type", "WSLLinux" );
    appendAttribute(doc, *e, "distributionLabel", distributionLabel_);
    appendAttribute(doc, *e, "baseDirectory", defaultDirectory_ );
}

RemoteServer::ConfigPtr WSLLinuxServer::Config::clone() const
{
    return std::make_shared<WSLLinuxServer::Config>(*this);
}


bool WSLLinuxServer::Config::canBeLaunched() const
{
    return false;
}


bool WSLLinuxServer::Config::canBeShutDown() const
{
    return false;
}



WSLLinuxServer::WSLLinuxServer(const Config& serverConfig)
  : serverConfig_(serverConfig)
{
}


const RemoteServer::Config& WSLLinuxServer::config() const
{
    return serverConfig_;
}

const string &WSLLinuxServer::myDistributionLabel() const
{
    return dynamic_cast<const Config&>(config()).distributionLabel_;
}

const WSLLinuxServer::Config& WSLLinuxServer::WSLServerConfig() const
{
  return dynamic_cast<const Config&>(config());
}


boost::filesystem::path WSLLinuxServer::WSLcommand()
{
  std::string windir("C:\\Windows");
  if (auto *wdv=getenv("WINDIR"))
  {
    windir=wdv;
  }
  // Sysnative is a virtual directory that only exists for 32-bit processes
  // (WOW64 filesystem redirector bypass). 64-bit processes must use System32
  // directly; 32-bit processes need Sysnative because System32 is silently
  // redirected to SysWOW64 (which does not contain wsl.exe).
#ifdef _WIN64
  auto wsl = boost::filesystem::path(windir+"\\System32\\wsl.exe");
#else
  auto wsl = boost::filesystem::path(windir+"\\Sysnative\\wsl.exe");
#endif

  insight::dbg()<<"WSL executable: "<<wsl<<std::endl;
  return wsl;
}





bool WSLLinuxServer::launchingProcessMustOutliveJob() const
{
  // When a wsl.exe call ends, the processes started by it are cleaned up
  // (also a background job, which has not yet completed its setsid),
  // and WSL2 shuts an idle distribution down shortly after the last wsl.exe
  // has ended, including all background processes.
  // So the launching wsl.exe is kept alive as long as the job runs.
  return true;
}




void WSLLinuxServer::runRsync
(
    const std::vector<std::string>& args,
    std::function<void(int,const std::string&)> pf
)
{
  CurrentExceptionContext ex("runRsync, args: "+boost::join(args, " "));

  assertRunning();

  boost::process::ipstream is;

  std::string joinedArgs="/usr/bin/rsync --info=progress2";
  for (const auto& a: args)
  {
    joinedArgs+=" "+escapeShellSymbols(a);
  }
  auto ca = config().commandAndArgs(joinedArgs);

  auto job = std::make_shared<Job>(ca, false); // don't use search_path! It will fail
  runRSync(*job, pf);
}




boost::filesystem::path convertWindowsPathToWSLPath(const boost::filesystem::path& wp)
{
  auto wpg = boost::filesystem::absolute(wp).generic_path();
  auto drive = wpg.root_name().string().substr(0, 1);
  boost::algorithm::to_lower(drive);
  return (boost::filesystem::path("/mnt") / drive / wpg.relative_path()).generic_path();
}




void WSLLinuxServer::putFile
(
    const boost::filesystem::path& localFilePath,
    const boost::filesystem::path& remoteFilePath,
    std::function<void(int,const std::string&)> pf
    )
{
  CurrentExceptionContext ex("put file "+localFilePath.string()+" to remote location");
  assertRunning();

  std::vector<std::string> args=
      {
       convertWindowsPathToWSLPath(localFilePath).string(),
       remoteFilePath.string()
      };

  runRsync(args, pf);
}




void WSLLinuxServer::syncToRemote
(
    const boost::filesystem::path& localDir,
    const boost::filesystem::path& remoteDir,
    bool includeProcessorDirectories,
    const std::vector<std::string>& exclude_pattern,
    std::function<void(int,const std::string&)> pf,
    const std::vector<boost::filesystem::path>& selection
)
{
  CurrentExceptionContext ex("upload local directory "+localDir.string()+" to remote location");
  assertRunning();

    std::vector<std::string> args=
        {
         "-az",
         "--delete",

         "--exclude", "*.foam",
         "--exclude", "postProcessing",
         "--exclude", "*.socket",
         "--exclude", "backup",
         "--exclude", "archive",
         "--exclude", "mnt_remote"
        };

    if (!includeProcessorDirectories)
    {
        args.push_back("--exclude");
        args.push_back("processor*");
    }

    for (const auto& ex: exclude_pattern)
    {
      args.push_back("--exclude");
      args.push_back(ex);
    }

    // restrict to the selected items (if any)
    {
      std::vector<std::string> selBefore, selAfter;
      rsyncSelectionFilter(selection, selBefore, selAfter);
      args.insert(args.begin()+1, selBefore.begin(), selBefore.end()); // after "-az"
      args.insert(args.end(), selAfter.begin(), selAfter.end());
    }

    args.push_back(convertWindowsPathToWSLPath(localDir).string()+"/");
    args.push_back(remoteDir.string());

    runRsync(args, pf);
}




void WSLLinuxServer::syncToLocal
(
    const boost::filesystem::path& localDir,
    const boost::filesystem::path& remoteDir,
    bool includeProcessorDirectories,
    const std::vector<std::string>& exclude_pattern,
    std::function<void(int,const std::string&)> pf,
    const std::vector<boost::filesystem::path>& selection
)
{
  CurrentExceptionContext ex("download remote files to local directory");
  assertRunning();

  std::vector<std::string> args;

    args =
    {
      "-az",

      "--exclude", "*.foam",
      "--exclude", "*.socket",
      "--exclude", "backup",
      "--exclude", "archive",
      "--exclude", "mnt_remote"
    };

    if (!includeProcessorDirectories)
    {
        args.push_back("--exclude");
        args.push_back("processor*");
    }

    for (const auto& ex: exclude_pattern)
    {
      args.push_back("--exclude");
      args.push_back(ex);
    }

    // restrict to the selected items (if any)
    {
      std::vector<std::string> selBefore, selAfter;
      rsyncSelectionFilter(selection, selBefore, selAfter);
      args.insert(args.begin()+1, selBefore.begin(), selBefore.end()); // after "-az"
      args.insert(args.end(), selAfter.begin(), selAfter.end());
    }

    args.push_back(remoteDir.string()+"/");
    args.push_back(convertWindowsPathToWSLPath(localDir).string());

    runRsync(args, pf);
}




string WSLLinuxServer::defaultRepositoryURL(const ToolkitVersion &tv)
{

    if (tv.branch()=="master")
    {
        return "http://downloads.silentdynamics.de/ubuntu";
    }
    else if (tv.branch()=="next-release")
    {
        return "http://downloads.silentdynamics.de/ubuntu_dev";
    }
    else
    {
        std::string bn = tv.branch();
        boost::regex re("^customer-(.*)$");
        boost::smatch group;
        if (boost::regex_search(bn, group, re))
        {
           return str(format
                      ("https://rostock.kroegeronline.net/customers/%s")
                        % group[1] );
        }
        else
        {
            throw insight::Exception("(could not be determined, please contact support)");
        }
    }
}




string WSLLinuxServer::installationPackageName(const ToolkitVersion &tv)
{
    std::string packageName="insightcae";

    if ( tv.branch()=="next-release"
         || tv.branch()=="master" )
    {
      packageName="insightcae-ce";
    }

    return packageName;
}



string WSLLinuxServer::defaultWSLDistributionName(const ToolkitVersion &tv)
{
    insight::CurrentExceptionContext ex("building default WSL distribution label");

    std::string wslname("insightcae-ubuntu-1804");

    boost::regex re("^customer-(.*)$");
    boost::smatch group;
    if (boost::regex_search(tv.branch(), group, re))
    {
        wslname += "-"+group[1];
    }

    insight::dbg()<<"default WSL name: "<<wslname<<std::endl;
    return wslname;
}




std::vector<std::string> WSLLinuxServer::listWSLDistributions()
{
    std::vector<std::string> distros;

#ifdef WIN32
    boost::process::wipstream out;

    int ret = boost::process::system(
                WSLcommand(),
                boost::process::args({"--list", "--quiet"}),
                boost::process::std_out > out,
                boost::process::std_err > stderr,
                boost::process::std_in < boost::process::null
                );

    if (ret==0)
    {
        using convert_type = std::codecvt_utf8<wchar_t>;
        std::wstring_convert<convert_type, wchar_t> converter;
        wstring wline;
        while (getline(out, wline))
        {
            std::string line=converter.to_bytes( wline );
            boost::trim(line);
            if (!line.empty())
            {
                insight::dbg()<<line<<std::endl;
                distros.push_back(line);
            }
        }
    }
    else
    {
        // WSL not activated?
    }
#endif

    return distros;
}




std::mutex g_child_mutex;

ToolkitVersion WSLLinuxServer::checkInstalledVersion()
{
  boost::process::ipstream out;

  std::string cmd="analyze --version";

  int ret = executeCommand(
      cmd, false,
      boost::process::std_out > out,
      boost::process::std_err > stderr,
      boost::process::std_in < boost::process::null
      );


  if (ret==0)
  {
    // output format of ToolkitVersion::toString(): "major.minor.patch-commit (branch)"
    boost::regex pat("^(\\d+)\\.(\\d+)\\.(\\d+)-(\\S*)(?:\\s+\\((.*)\\))?$");
    std::string line;
    while (getline(out, line))
    {
      boost::trim(line);
      boost::smatch m;
      if (boost::regex_search(line, m, pat))
      {
        int majorVersion = lexical_cast<int>(m[1]);
        int minorVersion = lexical_cast<int>(m[2]);
        int patchVersion = lexical_cast<int>(m[3]);
        std::string commit = m[4];
        std::string branch = m[5];
        ToolkitVersion installedVersion(majorVersion, minorVersion, patchVersion, commit, branch);
        insight::dbg()
            << "WSL installed version: " << installedVersion.toString()
            << ", own version: " << ToolkitVersion::current().toString()
            << std::endl;
        return installedVersion;
      }
    }
    throw insight::Exception(
        "Could not parse version information from output of \""+cmd+"\".\n"
        "Maybe InsightCAE is not installed in the WSL distribution?");
  }
  else
  {
    throw insight::Exception("Could not execute command for version check (\""+cmd+"\")");
  }
}




void WSLLinuxServer::updateInstallation(
        std::function<void(const std::string&)> logCallback )
{

    boost::process::ipstream os;

    auto process =  launchCommand(
          "sudo /usr/bin/insight_update.sh",
          boost::process::std_out > os,
          boost::process::std_err > stderr,
          boost::process::std_in < boost::process::null
          );

    if (!process->running())
    {
     throw insight::Exception("could not launch WSL update command");
    }

    while (process->running())
    {
      std::string line;
      if (getline(os, line))
      {
          logCallback(line);
      }
    }
    process->wait();
    if (process->exit_code()!=0)
    {
     throw insight::Exception("WSL update command failed");
    }
}

int parseWslVersion(
    const std::string& listOutput,
    const std::string& distributionLabel )
{
    // remove NUL characters, which may remain from an imperfect UTF-16 conversion
    std::string cleaned(listOutput);
    cleaned.erase(std::remove(cleaned.begin(), cleaned.end(), '\0'), cleaned.end());

    std::istringstream out(cleaned);
    std::string line;
    while (getline(out, line))
    {
        insight::dbg()<<line<<std::endl;

        std::vector<std::string> tokens;
        {
            std::istringstream ls(line);
            std::string tok;
            while (ls >> tok) tokens.push_back(tok);
        }

        // "*" marks the default distribution
        if (!tokens.empty() && tokens.front()=="*")
            tokens.erase(tokens.begin());

        // first token is the distribution name, last token the WSL version
        if ( tokens.size()>=2 && tokens.front()==distributionLabel )
        {
            const auto& last = tokens.back();
            if ( std::all_of(last.begin(), last.end(),
                             [](unsigned char c) { return std::isdigit(c); }) )
            {
                return std::stoi(last);
            }
        }
    }
    return -1;
}




int WSLLinuxServer::detectWslVersion() const
{

    boost::process::wipstream out;

    int ret = boost::process::system(
        WSLcommand(),
        boost::process::args({"--list", "--verbose"}),
        boost::process::std_out > out,
        boost::process::std_err > stderr,
        boost::process::std_in < boost::process::null
        );

    if (ret==0)
    {
        using convert_type = std::codecvt_utf8<wchar_t>;
        std::wstring_convert<convert_type, wchar_t> converter;
        std::string listOutput;
        wstring wline;
        while (getline(out, wline))
        {
            listOutput += converter.to_bytes( wline ) + "\n";
        }

        int v = parseWslVersion(listOutput, myDistributionLabel());
        if (v>=0)
            return v;
    }

    throw insight::Exception("failed to detect WSL distribution version");
    return -1; // unknown
}




string WSLLinuxServer::IPaddress() const
{
    // return const_cast<WSLLinuxServer*>(this)->getWslIp();
    return LinuxRemoteServer::IPaddress();
}




string WSLLinuxServer::getDefaultRouteDeviceName()
{
    boost::process::ipstream out;

    executeCommand(
        "/usr/sbin/ip -4 route show default", true,
        boost::process::std_out > out,
        boost::process::std_err > stderr,
        boost::process::std_in < boost::process::null
        );

    std::string line;
    insight::assertion(
        bool(getline(out, line)),
        "no default route reported" );

    std::string iface;
    {
        std::istringstream ss(line);
        std::string tok;
        while (ss >> tok)
        {
            if (tok == "dev") {
                ss >> iface;   // token immediately after "dev"
                return iface;
            }
        }
    }

    throw insight::Exception(
        "failed to detect default network device of WSL distribution %s",
        myDistributionLabel().c_str() );
    return {}; // unknown
}




string WSLLinuxServer::getWslIp()
{
    auto wslvers=detectWslVersion();
    if (wslvers==1)
    {
        return "127.0.0.1";
    }
    else if (wslvers==2)
    {
        auto devname = getDefaultRouteDeviceName();

        boost::process::ipstream out;

        executeCommand(
            "/usr/sbin/ip -4 addr show "+devname, true,
            boost::process::std_out > out,
            boost::process::std_err > stderr,
            boost::process::std_in < boost::process::null
            );

        std::string line;
        while (getline(out, line))
        {
            boost::trim(line);
            if (!line.empty())
            {
                insight::dbg()<<line<<std::endl;
                boost::trim(line);
                if (line.substr(0, 4) == "inet")
                {
                    std::istringstream ls(line);
                    std::string token, addr;
                    ls >> token >> addr;          // "inet"  "172.x.x.x/20"
                    auto slash = addr.find('/');
                    if (slash != std::string::npos)
                        addr = addr.substr(0, slash);
                    if (!addr.empty())
                        return addr;
                }
            }
        }
    }

    throw insight::Exception("failed to detect IP adress of WSL distribution %s",
                             myDistributionLabel().c_str());
    return {}; // unknown
}




} // namespace insight
