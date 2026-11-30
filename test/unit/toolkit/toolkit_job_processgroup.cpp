
#include "base/externalprocess.h"

#include <boost/thread.hpp>
#include <future>
#include <iostream>
#include <fstream>

#include <signal.h>
#include <errno.h>

using namespace insight;


/**
 * start a bash, which starts a child process (sleep)
 * and reports its PID on stdout.
 * Returns the PID of the child. The output is read in readerThread.
 */
pid_t startJobWithChild(JobPtr job, boost::thread& readerThread)
{
    auto pidPromise = std::make_shared<std::promise<pid_t> >();
    auto pidFuture = pidPromise->get_future();

    readerThread = boost::thread(
        [job, pidPromise]()
        {
            bool first=true;
            job->ios_run_with_interruption(
                [&first, pidPromise](const std::string& line)
                {
                    std::cout<<line<<std::endl;
                    if (first)
                    {
                        first=false;
                        pidPromise->set_value(std::stoi(line));
                    }
                },
                [](const std::string& line)
                {
                    std::cout<<"[E] "<<line<<std::endl;
                } );
        } );

    if (pidFuture.wait_for(std::chrono::seconds(10))!=std::future_status::ready)
        throw std::runtime_error("child PID was not reported");

    return pidFuture.get();
}


bool isAlive(pid_t pid)
{
    if (::kill(pid, 0)!=0 && errno==ESRCH)
        return false;

    // the killed grandchild is reaped by init (or a subreaper),
    // which may not happen in a container: count zombies as ended
    std::ifstream stat("/proc/"+std::to_string(pid)+"/stat");
    std::string content;
    if (!std::getline(stat, content))
        return false;
    auto i = content.rfind(')');
    return !( i!=std::string::npos && i+2<content.size() && content[i+2]=='Z' );
}


bool waitForEnd(pid_t pid, int seconds)
{
    for (int i=0; i<seconds*10; ++i)
    {
        if (!isAlive(pid)) return true;
        boost::this_thread::sleep_for(boost::chrono::milliseconds(100));
    }
    return false;
}


int main(int /*argc*/, char*/*argv*/[])
{
    try
    {
        // own process group: terminate() stops the child too
        {
            auto job = Job::forkExternalProcess(
                "bash", {"-c", "sleep 1000 & echo $!; wait"}, true );
            if (!job->hasOwnProcessGroup())
                throw std::runtime_error("job does not have its own process group");

            boost::thread reader;
            pid_t child = startJobWithChild(job, reader);
            std::cout<<"child PID (group): "<<child<<std::endl;

            if (::getpgid(child)!=job->process().id())
                throw std::runtime_error("child is not in the process group of the job");

            job->terminate();

            if (!reader.try_join_for(boost::chrono::seconds(10)))
            {
                ::kill(child, SIGKILL);
                reader.join();
                throw std::runtime_error("output of the job did not close after terminate()");
            }
            if (!waitForEnd(child, 10))
            {
                ::kill(child, SIGKILL);
                throw std::runtime_error("child of the job survived terminate()");
            }
        }

        // own process group: SIGTERM to the group
        {
            auto job = Job::forkExternalProcess(
                "bash", {"-c", "sleep 1000 & echo $!; wait"}, true );

            boost::thread reader;
            pid_t child = startJobWithChild(job, reader);

            job->signalProcessGroup(SIGTERM);

            if (!reader.try_join_for(boost::chrono::seconds(10)))
            {
                ::kill(child, SIGKILL);
                reader.join();
                throw std::runtime_error("output of the job did not close after SIGTERM to the group");
            }
            if (!waitForEnd(child, 10))
            {
                ::kill(child, SIGKILL);
                throw std::runtime_error("child of the job survived SIGTERM to the group");
            }
        }

        // default: only the direct process is terminated
        {
            auto job = Job::forkExternalProcess(
                "bash", {"-c", "sleep 1000 & echo $!; wait"} );
            if (job->hasOwnProcessGroup())
                throw std::runtime_error("job unexpectedly has its own process group");

            boost::thread reader;
            pid_t child = startJobWithChild(job, reader);
            std::cout<<"child PID (no group): "<<child<<std::endl;

            job->terminate();
            job->wait();

            bool survived = !waitForEnd(child, 2);

            ::kill(child, SIGKILL); // clean up, closes the output
            reader.join();

            if (!survived)
                throw std::runtime_error("child of a job without own process group was unexpectedly stopped");
        }
    }
    catch (const std::exception& e)
    {
        std::cerr<<e.what()<<std::endl;
        return -1;
    }

    return 0;
}
