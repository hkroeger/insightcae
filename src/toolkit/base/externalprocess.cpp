#include "externalprocess.h"
#include "base/exception.h"
#include "base/translations.h"
#include "base/insightthread.h"
#include "base/installationenvironment.h"

#include <boost/process/v1/async.hpp>
#include <boost/asio/steady_timer.hpp>
#include <iostream>
#include <mutex>

#ifndef WIN32
#include <boost/process/v1/extend.hpp>
#include <signal.h>
#include <unistd.h>
#endif

namespace bp = boost::process;

namespace insight {



template<class Stream = std::istream>
Stream& extendedGetline(Stream& is, std::string& t)
{
    t.clear();

    typename Stream::sentry se(is, true);
    auto *sb = is.rdbuf();

    while (is.good())
    {
        int c = sb->sbumpc();
        switch (c) {
        case '\n':
            return is;
        case '\r':
        {
            auto next=sb->sgetc();
            if (next == '\n')
            {
                sb->sbumpc();
            }
            return is;
        }
        case std::streambuf::traits_type::eof():
            // Also handle the case when the last line has no line ending
            if (t.empty())
                is.setstate(std::ios::eofbit | std::ios::failbit); // like std::getline: no line extracted
            return is;
        default:
            t += (char)c;
        }
    }
    return is;
}



Job::Job()
{}



Job::Job(
    const std::string &cmd,
    std::vector<std::string> argv,
    bool searchCmdInPath,
    bool ownProcessGroup
    )
{
  insight::CurrentExceptionContext ex(
        _("launch external command \"%s\" with arguments {%s}"),
        cmd.c_str(),
        ((argv.size()?"'":"")
         +boost::join(argv, "', '")+
         (argv.size()?"'":"")).c_str()
        );
  // make sure, that PATH etc. are set up for this InsightCAE tree,
  // even if the process was not started from a configured shell
  ensureInstallationEnvironment();

  auto exe = searchCmdInPath ? bp::search_path(cmd) : boost::filesystem::path(cmd);

#ifndef WIN32
  if (ownProcessGroup)
  {
      // make the child the leader of a new process group,
      // so that its children can be signalled together with it
      process_ =
            std::make_unique<boost::process::child>(
                exe,
                bp::args( argv ),
                bp::std_in < in_,
                bp::std_out > out_,
                bp::std_err > err_,
                bp::extend::on_exec_setup(
                    [](auto&) { ::setpgid(0, 0); } )
            );
      ownProcessGroup_ = true;
  }
  else
#endif
  {
      process_ =
            std::make_unique<boost::process::child>(
                exe,
                bp::args( argv ),
                bp::std_in < in_,
                bp::std_out > out_,
                bp::std_err > err_
            );
  }

  if (!process_->running())
  {
        throw insight::Exception(
            "launching of external application as subprocess failed!\n"
            );
  }
}




Job::Job(
    const std::pair<
        boost::filesystem::path,
        std::vector<std::string > >& ca,
    bool searchCmdInPath
)
    : Job(ca.first.string(), ca.second, searchCmdInPath)
{}




Job::~Job()
{
  if (ownProcessGroup_ && process_)
  {
        // children may still be running, even if the leader has exited
        terminate();
        wait();
  }
  else if (isRunning())
  {
        process_->terminate();
        wait();
  }
}




void Job::forkProcess(
    std::unique_ptr<boost::process::child> child
)
{}




void Job::wait()
{
  if (process_)
  {
        try
        {
            process_->wait();
        }
        catch (boost::process::process_error& err)
        {
            // continue and avoid unhandled "waitpid failed: no child process" exception
            // in case of segfaulted child process
        }
  }
}




bool Job::isRunning() const
{
  return process_ && process_->running();
}




void Job::terminate()
{
  if (process_)
  {
#ifndef WIN32
        if (ownProcessGroup_)
        {
            signalProcessGroup(SIGKILL);
            return;
        }
#endif
        process_->terminate();
  }
}




void Job::signalProcessGroup(int sig)
{
#ifndef WIN32
  if (process_ && process_->id()>0)
  {
        if (ownProcessGroup_)
        {
            // works also after the leader has exited,
            // as long as members of the group are alive
            ::kill(-process_->id(), sig);
        }
        else
        {
            ::kill(process_->id(), sig);
        }
  }
#endif
}




bool Job::hasOwnProcessGroup() const
{
  return ownProcessGroup_;
}




std::ostream& Job::input()
{
  return in_;
}




void Job::closeInput()
{
  in_.pipe().close();
}




const boost::process::child &Job::process() const
{
  return *process_;
}




void Job::runAndTransferOutput
(
    std::vector<std::string>* stdoutbuffer,
    std::vector<std::string>* stderrbuffer,
    bool mirrorStdout,
    bool mirrorStderr
)
{

  ios_run_with_interruption(
        [stdoutbuffer,mirrorStdout](const std::string& line)
        {
          if (mirrorStdout) std::cout<<line<<std::endl;
          if (stdoutbuffer) stdoutbuffer->push_back(line);
        },
        [stdoutbuffer,stderrbuffer,mirrorStderr](const std::string& line)
        {
          // mirror to console
          if (mirrorStderr) std::cout<<"[E] "<<line<<std::endl;
          if (stderrbuffer)
          {
              stderrbuffer->push_back(line);
          }
          else if (stdoutbuffer)
          {
              stdoutbuffer->push_back("[E] "+line);
          }
        }
  );

  wait(); // exit code is not set correctly, if this is skipped
}


namespace {

/**
 * wait until the process has exited or the timeout has elapsed
 * @return true, if the process is not running anymore
 */
bool waitForExit(boost::process::child& p, boost::chrono::milliseconds timeout)
{
  auto until = boost::chrono::steady_clock::now() + timeout;
  for (;;)
  {
    std::error_code ec;
    if (!p.running(ec) || ec) return true;
    if (boost::chrono::steady_clock::now() >= until) return false;
    boost::this_thread::sleep_for(boost::chrono::milliseconds(50));
  }
}

}




void Job::ios_run_with_interruption(
    std::function<void(const std::string& line)> processStdOut,
    std::function<void(const std::string& line)> processStdErr )
{
  processStdOut_ = processStdOut;
  processStdErr_ = processStdErr;

  // An exception from a line callback must not end the reader:
  // the pipe would fill up and the process would block forever on write.
  // Keep draining and report the first exception after the process has ended.
  std::mutex mx;
  std::exception_ptr callbackError;

  auto readLines =
      [&mx,&callbackError](
          std::istream& is,
          const std::function<void(const std::string&)>& processLine )
      {
        std::string line;
        while (extendedGetline<std::istream>(is, line))
        {
          if (processLine)
          {
            try
            {
              processLine(line);
            }
            catch (...)
            {
              std::lock_guard<std::mutex> l(mx);
              if (!callbackError) callbackError=std::current_exception();
            }
          }
        }
      };

  insight::Thread outReader, errReader;
  outReader.launch([&]() { readLines(out_, processStdOut_); });
  errReader.launch([&]() { readLines(err_, processStdErr_); });


  bool interrupted=false;
  std::exception_ptr processError;
  try
  {
    while (process_->running())
    {
      // interruption point
      boost::this_thread::sleep_for(boost::chrono::milliseconds(100));
    }
  }
  catch (const boost::thread_interrupted&)
  {
    interrupted=true;
  }
  catch (...)
  {
    // e.g. process_error from running(): don't leave the process behind
    processError=std::current_exception();
  }


  {
    // the cleanup must complete, even if this thread is interrupted (again)
    boost::this_thread::disable_interruption di;

    auto killHard = [this]()
    {
      try { terminate(); } // SIGKILL, whole group, if own process group
      catch (...) {}
    };

    if (interrupted || processError)
    {
#ifdef WIN32
      killHard();
#else
      signalProcessGroup(SIGTERM);
      if (!waitForExit(*process_, boost::chrono::seconds(5)))
      {
        killHard();
      }
#endif
    }

    // The readers end at EOF, i.e. when all holders of the pipes' write ends are gone.
    // A descendant of the process (e.g. the ssh child of rsync) may still hold them.
    bool outDone=false, errDone=false;
    auto joinReaders = [&](boost::chrono::milliseconds timeout)
    {
      // try_join_for must not be called again on an already joined thread
      if (!outDone) outDone=outReader.try_join_for(timeout);
      if (!errDone) errDone=errReader.try_join_for(timeout);
      return outDone && errDone;
    };

    if (!joinReaders(boost::chrono::seconds(5)))
    {
      killHard();
      if (!joinReaders(boost::chrono::seconds(5)))
      {
        std::cerr << "Warning: output pipes of external process "
                  << process_->id()
                  << " are still held open by another process, waiting for it to finish."
                  << std::endl;
      }
    }
    // if still not finished, the readers' destructors wait
  }

  if (interrupted)
  {
    throw boost::thread_interrupted();
  }
  if (processError)
  {
    std::rethrow_exception(processError);
  }
  if (callbackError)
  {
    // don't fail the whole run because of an output processing problem
    try
    {
      std::rethrow_exception(callbackError);
    }
    catch (const std::exception& ex)
    {
      insight::Warning("error while processing the output of an external process: %s", ex.what());
    }
    catch (...)
    {
      insight::Warning("unknown error while processing the output of an external process");
    }
  }
}



void Job::ios_run_with_interruption(OutputAnalyzer *oa)
{
    ios_run_with_interruption(

              [&](const std::string& line)
              {
                std::cout<<line<<std::endl; // mirror to console

                if (oa)
                {
                    oa->update(line);
                    if (oa->stopIsDemanded())
                    {
                      terminate();
                    }
                }
              },

              [&](const std::string& line)
              {
                // mirror to console
                std::cout<<"[E] "<<line<<std::endl; // mirror to console
                if (oa)
                {
                    oa->update("[E] "+line);
                }
              }
        );
}




void Job::forkExternalProcess
(
    JobPtr job,
    std::unique_ptr<boost::process::child> child
)
{
  job->process_ = std::move(child);
  if (!job->process_->running())
  {
   throw insight::Exception(
                "launching of external application as subprocess failed!\n"
             );
  }
}




JobPtr Job::forkExternalProcess
(
    const std::string& cmd,
    std::vector<std::string> argv,
    bool ownProcessGroup
)
{
  return std::make_shared<Job>(cmd, argv, true, ownProcessGroup);
}



} // namespace insight
