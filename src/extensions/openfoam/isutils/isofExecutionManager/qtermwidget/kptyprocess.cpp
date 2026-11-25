/*
 * This file is a part of QTerminal - http://gitorious.org/qterminal
 *
 * This file was un-linked from KDE and modified
 * by Maxim Bourmistrov <maxim@unixconn.com>
 *
 */

/*
    This file is part of the KDE libraries

    Copyright (C) 2007 Oswald Buddenhagen <ossi@kde.org>

    This library is free software; you can redistribute it and/or
    modify it under the terms of the GNU Library General Public
    License as published by the Free Software Foundation; either
    version 2 of the License, or (at your option) any later version.

    This library is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
    Library General Public License for more details.

    You should have received a copy of the GNU Library General Public License
    along with this library; see the file COPYING.LIB.  If not, write to
    the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
    Boston, MA 02110-1301, USA.
*/


#include "kptyprocess.h"
#include "kprocess.h"
#include "kptydevice.h"

#include <cstdlib>
#include <unistd.h>
#include <csignal>
#include <QDebug>

#include <iostream>
#include "boost/process/v1.hpp"
#include "boost/lexical_cast.hpp"
#include "boost/algorithm/string/trim.hpp"

KPtyProcess::KPtyProcess(QObject *parent) :
    KProcess(new KPtyProcessPrivate, parent)
{
    Q_D(KPtyProcess);

    d->pty = new KPtyDevice(this);
    d->pty->open();
    connect(this, SIGNAL(stateChanged(QProcess::ProcessState)),
            SLOT(_k_onStateChanged(QProcess::ProcessState)));
    setChildProcessModifier([this]() { setupChildProcessImpl(); });
}

KPtyProcess::KPtyProcess(int ptyMasterFd, QObject *parent) :
    KProcess(new KPtyProcessPrivate, parent)
{
    Q_D(KPtyProcess);

    d->pty = new KPtyDevice(this);
    d->pty->open(ptyMasterFd);
    connect(this, SIGNAL(stateChanged(QProcess::ProcessState)),
            SLOT(_k_onStateChanged(QProcess::ProcessState)));
    setChildProcessModifier([this]() { setupChildProcessImpl(); });
}

void KPtyProcess::killChildren()
{
    // linux: a child is spawned which is not killed with its parent
    //        therefore the process id is retrieved and the process killed independently
#if defined(Q_OS_LINUX)

    std::vector<int> pids;
    {

        boost::process::ipstream is; //reading pipe-stream
        boost::process::child c(
                    boost::process::search_path("ps"),
                    boost::process::args(
                        {
                            "--no-heading",
                            "--forest",
                            "-o", "pid",
                            "-g", boost::lexical_cast<std::string>(processId())
                        }
                        ), boost::process::std_out > is);

        std::string line;

        while (c.running() && std::getline(is, line) && !line.empty())
        {
            try
            {
                int pid=
                        boost::lexical_cast<int>(
                            boost::trim_copy(line) );
                if (pid!=processId())
                    pids.push_back(pid);
            }
            catch (std::exception& ex)
            {
                std::cerr<<"unexpected output from ps command: "<<ex.what()<<std::endl;
            }
        }

        c.wait();
    }


    qDebug()<<pids;

    if (pids.size())
    {
        std::vector<std::string> args;
        std::transform(
                    pids.begin(), pids.end(),
                    std::back_inserter(args),
                    [](int pid) { return boost::lexical_cast<std::string>(pid); } );
        boost::process::system(
                    boost::process::search_path("kill"),
                    boost::process::args(args) );
    }

#endif
}

KPtyProcess::~KPtyProcess()
{
    qDebug()<<pid();
    Q_D(KPtyProcess);

    if (state() != QProcess::NotRunning)
    {
        if (d->addUtmp)
        {
            d->pty->logout();
            disconnect(SIGNAL(stateChanged(QProcess::ProcessState)),
                    this, SLOT(_k_onStateChanged(QProcess::ProcessState)));
        }

    }

    d->pty->close();

    closeWriteChannel();
    delete d->pty;

    if (state() != QProcess::NotRunning)
    {
        killChildren();
        terminate();
    }

    qDebug()<<waitForFinished(300); // give it some time to finish
    qDebug()<<state();
    if (state() != QProcess::NotRunning)
    {
        qWarning() << Q_FUNC_INFO << "the terminal process is still running, trying to stop it by SIGHUP";
        ::kill(pid(), SIGHUP);
        waitForFinished(300);
        if (state() != QProcess::NotRunning)
        {
            qCritical() << Q_FUNC_INFO << "process didn't stop upon SIGHUP and will be SIGKILL-ed";
        }
    }
}

void KPtyProcess::setPtyChannels(PtyChannels channels)
{
    Q_D(KPtyProcess);

    d->ptyChannels = channels;
}

KPtyProcess::PtyChannels KPtyProcess::ptyChannels() const
{
    Q_D(const KPtyProcess);

    return d->ptyChannels;
}

void KPtyProcess::setUseUtmp(bool value)
{
    Q_D(KPtyProcess);

    d->addUtmp = value;
}

bool KPtyProcess::isUseUtmp() const
{
    Q_D(const KPtyProcess);

    return d->addUtmp;
}

KPtyDevice *KPtyProcess::pty() const
{
    Q_D(const KPtyProcess);

    return d->pty;
}

void KPtyProcess::setupChildProcessImpl()
{
    Q_D(KPtyProcess);

    d->pty->setCTty();

#if 0
    if (d->addUtmp)
        d->pty->login(KUser(KUser::UseRealUserID).loginName().toLocal8Bit().data(), qgetenv("DISPLAY"));
#endif
    if (d->ptyChannels & StdinChannel)
        dup2(d->pty->slaveFd(), 0);

    if (d->ptyChannels & StdoutChannel)
        dup2(d->pty->slaveFd(), 1);

    if (d->ptyChannels & StderrChannel)
        dup2(d->pty->slaveFd(), 2);
}

//#include "kptyprocess.moc"
