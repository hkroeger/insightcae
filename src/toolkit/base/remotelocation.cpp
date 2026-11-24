#include "remotelocation.h"


#include <cstdlib>

#include "base/exception.h"
#include "base/warningdispatcher.h"
#include "base/tools.h"
#include "base/remoteserverlist.h"

#include "openfoam/openfoamcase.h"
#include "openfoam/ofes.h"

#include <boost/asio.hpp>
#include <boost/process/v1/async.hpp>

#include <regex>
#include "rapidxml/rapidxml_print.hpp"

#include <signal.h>

#include "sshlinuxserver.h"
#include "base/linuxremoteserver.h"

using namespace std;
using namespace boost;
namespace bp = boost::process;



namespace insight
{










RemoteLocation::RemoteLocation(const RemoteLocation& orec)
  : serverConfig_(orec.serverConfig_),
    serverInstance_(orec.serverInstance_),
    remoteDir_(orec.remoteDir_),
    autoCreateRemoteDir_(orec.autoCreateRemoteDir_),
    isTemporaryStorage_(orec.isTemporaryStorage_),
    port_(orec.port_),
    isValidated_(orec.isValidated_)
{}



bool RemoteLocation::remoteLocationConfigIsValid(const boost::filesystem::path &mf)
{
    if ( !boost::filesystem::exists(mf) || boost::filesystem::is_directory(mf) )
    {
        return false;
    }
    else
        return true;
}


RemoteLocation::RemoteLocation(const boost::filesystem::path& mf, bool skipValidation)
  : autoCreateRemoteDir_(false),
    isTemporaryStorage_(false),
    port_(-1),
    isValidated_(false)
{
  CurrentExceptionContext ce("reading configuration for remote execution in  directory "+mf.parent_path().string()+" from file "+mf.string());

  if ( !remoteLocationConfigIsValid(mf) )
  {
    throw insight::Exception("There is no remote execution configuration file present!");
  }
  else
  {
    // read xml
    XMLDocument doc(mf);

    auto *rootnode = doc.first_node();
    if (!rootnode || rootnode->name()!=string("remote") )
      throw insight::Exception("No valid \"remote\" node found in XML!");

    if (auto s = rootnode->first_attribute("server"))
    {
      serverConfig_=remoteServers().findServer(std::string(s->value()));

    }
    else
      throw insight::Exception("no server name was configured for remote location");

    if (auto s = rootnode->first_attribute("temporary"))
    {
      std::string v(s->value());
      boost::to_lower(v);
      isTemporaryStorage_ = (v=="1")||(v=="yes")||(v=="on");
    }
    else
      insight::Warning("no temporary storage information configured for remote location. Assuming non-temporary storage.");

    if (auto s = rootnode->first_attribute("autocreate"))
    {
      std::string v(s->value());
      boost::to_lower(v);
      autoCreateRemoteDir_ = (v=="1")||(v=="yes")||(v=="on");
    }
    else
      insight::Warning("no auto-create storage flag configured for remote location. Assuming no auto creation.");

    if (auto rd = rootnode->first_attribute("directory"))
      remoteDir_ = rd->value();

    if (auto p = rootnode->first_attribute("port"))
    {
      std::string v(p->value());
      port_=boost::lexical_cast<int>(v);
      insight::dbg()<<"read port="<<port_<<std::endl;
    }

    if (!skipValidation)
    {
        serverInstance_ = serverConfig_->getInstanceIfRunning();

        validate();

        if (!isValidated_)
        {
          throw insight::Exception("Remote execution configuration is invalid!");
        }
    }
  }
}




RemoteLocation::RemoteLocation(
    RemoteServer::ConfigPtr rsc,
    const boost::filesystem::path& remotePath,
    bool autoCreateRemoteDir,
    bool isTemporaryStorage
    )
  : serverConfig_( rsc ),
    remoteDir_( remotePath ),
    autoCreateRemoteDir_( autoCreateRemoteDir ),
    isTemporaryStorage_( isTemporaryStorage ),
    port_(-1),
    isValidated_(false)
{
    serverInstance_ = serverConfig_->getInstanceIfRunning();
    validate();
//  if (remoteDir_.empty())
//  {
//    autoCreateRemoteDir_=true;
//    isTemporaryStorage_=true;

//    serverInstance_ = serverConfig_->getInstanceIfRunning();

//    if (serverInstance_)
//    {
//      remoteDir_ = serverInstance_->getTemporaryDirectoryName(
//            serverConfig()->defaultDirectory_/"irXXXXXX" );
//    }
//    else
//    {
//      throw insight::Exception("remote instance is not running: cannot determine suitable temporary storage");
//    }
//  }
}




RemoteServerPtr RemoteLocation::server() const
{
  return serverInstance_;
}




const RemoteServer::Config& RemoteLocation::serverConfig() const
{
  return *serverConfig_;
}


string RemoteLocation::serverLabel() const
{
  return serverConfig();
}


string RemoteLocation::hostName() const
{
  if ( auto scfg =
       dynamic_cast<const SSHLinuxServer::Config*>(
         &serverConfig()) )
  {
    return scfg->hostName_;
  }

  return std::string();
}




const boost::filesystem::path& RemoteLocation::remoteDir() const
{
  return remoteDir_;
}




void RemoteLocation::cleanup(bool forceRemoval)
{
  CurrentExceptionContext ex("clean remote server");
  assertValid();

  // stop the task spooler of this location, if there is one (best effort:
  // must neither depend on an OpenFOAM environment nor prevent the removal)
  try
  {
    auto sock = shellQuote(toUnixPath(socket()));
    server()->executeCommand(
          "if [ -S "+sock+" ] && command -v tsp >/dev/null 2>&1; then "
          "TS_SOCKET="+sock+" tsp -K; fi; true",
          false );
  }
  catch (const std::exception& e)
  {
    insight::Warning("could not stop the task spooler in the remote location: %s", e.what());
  }

  if (isTemporaryStorage() || forceRemoval)
      removeRemoteDir();
}

bool RemoteLocation::serverIsAvailable() const
{
    return server() && server()->config().isRunning();
}




//void RemoteLocation::launchHost()
//{
//  if (!launchScript_.empty())
//  {
//    CurrentExceptionContext ce("executing launch script");

//    bp::ipstream out;

//    int ret = bp::system(
//          bp::search_path("sh"),
//          bp::args({ "-c",
//                     collectIntoSingleCommand(launchScript_.string(), {"launch"})
//                   }),
//          bp::std_out > out
//          );

//    if (ret!=0)
//    {
//      throw insight::Exception(
//            str( format("Failed to execute launch script %s for remote host!") % launchScript_)
//            );
//    }
//    else
//    {
//      getline(out, server_);
//    }
//  }

//  if (!serverIsUp())
//    throw insight::Exception("Could not establish connection to server "+server_+"!");
//}




void RemoteLocation::initialize(bool findFreeRemotePort)
{
  if (!isValidated_)
  {
    CurrentExceptionContext ex( "initializing remote location" );

    if (!serverInstance_)
      serverInstance_ = serverConfig_->instance(); // launch, if possible

    // servers without launch command are not launched by instance():
    // don't attempt any remote operation on an unreachable server
    if (!serverConfig_->isRunning())
    {
      throw insight::Exception(
            "The remote server %s is not reachable.",
            serverConfig_->c_str() );
    }

    if (remoteDir_.empty())
    {
      autoCreateRemoteDir_=true;
      isTemporaryStorage_=true;

      remoteDir_ = serverInstance_->getTemporaryDirectoryName(
              serverConfig().defaultDirectory_/"irXXXXXX" );
    }

    if (autoCreateRemoteDir_)
    {
      if (!remoteDirExists())
      {
        serverInstance_->createDirectory(remoteDir_);
      }
    }


  }

  if ( findFreeRemotePort && (port_<0) )
  {
      CurrentExceptionContext ex( "detecting remote port" );
      port_=serverInstance_->findFreeRemotePort();
      insight::dbg()<<"port="<<port_<<std::endl;
  }

  validate();
}




void RemoteLocation::validate()
{
  isValidated_=false;
  if (server() && !remoteDir_.empty())
  {
      if (server()->config().isRunning())
    {
      if (remoteDirExists())
        isValidated_=true;
    }
  }
}




void RemoteLocation::markInactive()
{
  serverInstance_.reset();
  isValidated_=false;
}




bool RemoteLocation::tryConnect()
{
  try
  {
    if (!serverInstance_)
      serverInstance_ = serverConfig_->getInstanceIfRunning();
    validate();
  }
  catch (const std::exception& e)
  {
    insight::dbg()<<"could not connect to remote location: "<<e.what()<<std::endl;
    isValidated_=false;
  }
  return isValidated_;
}




void RemoteLocation::removeRemoteDir()
{
  if (remoteDirExists())
  {
    serverInstance_->removeDirectory( remoteDir_ );
    isValidated_=false;
  }
}




//void RemoteLocation::disposeHost()
//{
//  if (!launchScript_.empty())
//  {
//    CurrentExceptionContext ce("executing dispose script");

//    int ret = bp::system(
//          bp::search_path("sh"),
//          bp::args({ "-c",
//                     collectIntoSingleCommand(launchScript_.string(), {"dispose", server()})
//                   })
//          );

//    if (ret!=0)
//    {
//      throw insight::Exception(
//            str( format("Failed to remote remote directory!") % launchScript_ )
//            );
//    }

//    isValid_=false;
//  }
//}




void RemoteLocation::assertValid() const
{
  if (!isValidated_)
    throw insight::Exception("Error: attempted communication with invalid remote location!");
}





std::vector<bfs_path> RemoteLocation::remoteLS() const
{
  CurrentExceptionContext ex("list remote directory contents");
  assertValid();

  return serverInstance_->listRemoteDirectory(remoteDir_);
}




std::vector<bfs_path> RemoteLocation::remoteSubdirs() const
{
  CurrentExceptionContext ex("list remote subdirectories");
  assertValid();

  return serverInstance_->listRemoteSubdirectories(remoteDir_);
}




std::string RemoteLocation::remoteSourceOFEnvStatement() const
{
  try
  {
     const OFEnvironment& cofe = OFEs::getCurrent();
     return "source " + cofe.bashrc().filename().string() + ";";
  }
  catch (const std::exception& e)
  {
    try
    {
      const OFEnvironment& cofe = OFEs::getCurrentOrPreferred();

      WarningDispatcher::getCurrent().issue(
            "Could not detect currently loaded OpenFOAM environment. "
            "Running remote command with default OpenFOAM environment loaded.");

      return "source " + cofe.bashrc().filename().string() + ";";
    }
    catch (...)
    {
      WarningDispatcher::getCurrent().issue(
            "Could not detect any usable OpenFOAM environment. "
            "Running remote command with no OpenFOAM environment loaded.");
    }
  }

  return "";
}




void RemoteLocation::putFile
(
    const boost::filesystem::path& localFile,
    const boost::filesystem::path& remoteFileName,
    std::function<void(int,const std::string&)> pf
    )
{
  CurrentExceptionContext ex("put file "+localFile.string()+" to remote location");
  assertValid();

  boost::filesystem::path rf=remoteFileName;
  if (rf.is_relative()) rf=remoteDir_/rf;

  server()->putFile(localFile, rf, pf);
}




void RemoteLocation::syncToRemote
(
    const boost::filesystem::path& localDir,
    bool includeProcessorDirectories,
    const std::vector<std::string>& exclude_pattern,
    std::function<void(int,const std::string&)> pf,
    const std::vector<boost::filesystem::path>& selection
)
{
  CurrentExceptionContext ex("upload local directory "+localDir.string()+" to remote location");
  assertValid();

  server()->syncToRemote(localDir, remoteDir_,
                         includeProcessorDirectories,
                         exclude_pattern, pf, selection);
}




void RemoteLocation::syncToLocal
(
    const boost::filesystem::path& localDir,
    bool includeProcessorDirectories,
    bool skipTimeSteps,
    const std::vector<std::string>& exclude_pattern,
    std::function<void(int,const std::string&)> pf,
    const std::vector<boost::filesystem::path>& selection
)
{
  CurrentExceptionContext ex("download remote files to local directory");
  assertValid();

  std::vector<std::string> excl = exclude_pattern;
  if (skipTimeSteps)
  {
    auto files = remoteLS();

    // remove non-numbers
    files.erase(remove_if(files.begin(), files.end(),
                          [&](const bfs_path& f)
    {
      try { toNumber<double>(f.string()); return false; }
      catch (...) { return true; }
    }), files.end());

    for (const auto& f: files)
    {
      excl.push_back(f.string());
    }
  }

  server()->syncToLocal(
              localDir, remoteDir_,
              includeProcessorDirectories,
              excl, pf, selection);
}




void RemoteLocation::writeConfigFile(
    const boost::filesystem::path &cfgf
    ) const
{
  using namespace rapidxml;

  XMLDocument doc(XMLDocument::RootNodeProperties{"remote", {}});

  appendAttribute(doc, *doc.rootNode, "server", serverConfig() );
  appendAttribute(doc, *doc.rootNode, "temporary",
                    isTemporaryStorage() ? "yes" : "no" );
  appendAttribute(doc, *doc.rootNode, "autocreate",
                    autoCreateRemoteDir_ ? "yes" : "no" );
  appendAttribute(doc, *doc.rootNode, "directory", remoteDir().string() );
  appendAttribute(doc, *doc.rootNode, "port", port_);

  doc.saveToFile(cfgf);
}




bool RemoteLocation::isActive() const
{
  return isValidated_;
}

bool RemoteLocation::isTemporaryStorage() const
{
    return isTemporaryStorage_;
}

int RemoteLocation::port() const
{
    assertValid();

    return port_;
}




bool RemoteLocation::remoteDirExists() const
{
  CurrentExceptionContext ex("check, if remote location exists");

  if (!serverInstance_ || remoteDir_.empty())
    return false;

  return serverInstance_->checkIfDirectoryExists(remoteDir_);
}




} // namespace insight
