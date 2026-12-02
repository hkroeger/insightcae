
#include "remotesync.h"


namespace {

QString exceptionMessage(std::exception_ptr e)
{
    try
    {
        std::rethrow_exception(e);
    }
    catch (const std::exception& ex)
    {
        return QString::fromStdString(ex.what());
    }
    catch (...)
    {
        return QString("unknown error");
    }
}

}


namespace insight {


RunSyncToRemote::RunSyncToRemote(
    insight::RemoteExecutionConfig& rec, bool includeProcDirs,
    const std::vector<boost::filesystem::path>& selection )
  : rec_(rec), includeProcDirs_(includeProcDirs), selection_(selection)
{}

void RunSyncToRemote::start()
{
    launch(
        [this]()
        {
            rec_.syncToRemote
                (
                    includeProcDirs_,
                    {},
                    [&](int progress, const std::string& progress_text)
                    {
                        Q_EMIT progressValueChanged(progress);
                        Q_EMIT progressTextChanged(QString(progress_text.c_str()));
                    },
                    selection_
                    );

            Q_EMIT transferFinished();
        },
        std::function<void(std::exception_ptr)>(
            [this](std::exception_ptr e)
            {
                failure_=e;
                Q_EMIT transferFailed(exceptionMessage(e));
            } ),
        std::function<void(void)>(
            [this]()
            {
                Q_EMIT transferInterrupted();
            } )
        );
}

void RunSyncToRemote::wait()
{
    join();
    if (failure_) std::rethrow_exception(failure_);
}




RunSyncToLocal::RunSyncToLocal(
    insight::RemoteExecutionConfig& rec, bool includeProcDirs,
    const std::vector<boost::filesystem::path>& selection )
  : rec_(rec), includeProcDirs_(includeProcDirs), selection_(selection)
{}

void RunSyncToLocal::start()
{
    launch(
        [this]()
        {
            rec_.syncToLocal
                (
                    includeProcDirs_,
                    false,
                    {},
                    [&](int progress, const std::string& progress_text)
                    {
                        Q_EMIT progressValueChanged(progress);
                        Q_EMIT progressTextChanged(QString(progress_text.c_str()));
                    },
                    selection_
                    );
            Q_EMIT transferFinished();
        },
        std::function<void(std::exception_ptr)>(
            [this](std::exception_ptr e)
            {
                failure_=e;
                Q_EMIT transferFailed(exceptionMessage(e));
            } ),
        std::function<void(void)>(
            [this]()
            {
                Q_EMIT transferInterrupted();
            } )
        );
}

void RunSyncToLocal::wait()
{
    join();
    if (failure_) std::rethrow_exception(failure_);
}

}
