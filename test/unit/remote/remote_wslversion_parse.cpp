/*
 * Parsing of "wsl.exe --list --verbose" output (WSLLinuxServer::detectWslVersion).
 * The output is converted from UTF-16 to UTF-8 before parsing.
 */

#include "base/wsllinuxserver.h"

#include "remotetest.h"

#include "boost/process/v1.hpp"
#include <iterator>


using namespace insight;
using namespace insight::remotetest;




int main(int argc, char* argv[])
{
    TestRunner tr("remote_wslversion_parse", argc, argv);

    const std::string listOutput =
        "  NAME                   STATE           VERSION\r\n"
        "* Ubuntu-22.04           Running         2\r\n"
        "  insightcae-ubuntu      Stopped         1\r\n"
        "  Ubuntu                 Stopped         2\r\n";


    tr.run("default distribution (first line)", [&]()
    {
        int v = parseWslVersion(listOutput, "Ubuntu-22.04");
        check(v==2, "version of Ubuntu-22.04: %d", v);
    });


    tr.run("distribution in a later line", [&]()
    {
        int v = parseWslVersion(listOutput, "insightcae-ubuntu");
        check(v==1, "version of insightcae-ubuntu: %d, expected 1", v);
    });


    tr.run("distribution name must match exactly, not as substring", [&]()
    {
        // "Ubuntu" is a prefix of "Ubuntu-22.04", which is listed first
        int v = parseWslVersion(
            "  NAME            STATE           VERSION\n"
            "* Ubuntu-22.04    Running         1\n"
            "  Ubuntu          Stopped         2\n",
            "Ubuntu" );
        check(v==2, "version of Ubuntu: %d, expected 2", v);
    });


    tr.run("unknown distribution", [&]()
    {
        int v = parseWslVersion(listOutput, "Debian");
        check(v==-1, "expected -1 for an unknown distribution, got %d", v);
    });


    tr.run("no distributions installed", [&]()
    {
        int v = parseWslVersion(
            "Windows Subsystem for Linux has no installed distributions.\r\n", "Ubuntu" );
        check(v==-1, "expected -1, got %d", v);
    });


    tr.run("header only", [&]()
    {
        int v = parseWslVersion(
            "  NAME   STATE   VERSION\n", "Ubuntu" );
        check(v==-1, "expected -1, got %d", v);
    });


    // run a script with "bash -lc" (as wsl.exe --exec does), return stdout
    auto runBash = [](const std::string& script)
    {
        boost::process::ipstream out;
        boost::process::child c(
            boost::filesystem::path("/bin/bash"),
            boost::process::args(std::vector<std::string>{"-lc", script}),
            boost::process::std_in < boost::process::null,
            boost::process::std_out > out );
        std::string r(
            (std::istreambuf_iterator<char>(out)),
            std::istreambuf_iterator<char>() );
        c.wait();
        return r;
    };

    const std::vector<std::string> commands = {
        "echo \"a  b\" 'c \"d\"' \\\\x",
        "x=1\nif [ $x = 1 ]; then echo \"multi line\"; fi",
        // shape of RemoteRun::launchRemoteExecutionServer, wrapped as
        // LinuxRemoteServer::launchBackgroundProcess does
        "setsid bash -c "+shellQuote(
              "echo  --workdir=\"/tmp/my dir\" --server --port 8090 param.ist"
              "; echo \"[exited with code $?]\"" )
            +" </dev/null 2>&1 & echo PID===$!===PID; wait"
    };


    tr.run("WSL bash script contains no double quotes and backslashes", [&]()
    {
        for (const auto& cmd: commands)
        {
            auto s = wslBashScript(cmd);
            check(s.find_first_of("\"\\")==std::string::npos,
                  "script for command \"%s\" contains a double quote or backslash: %s",
                  cmd.c_str(), s.c_str() );
        }
    });


    tr.run("WSL bash script executes the command unchanged", [&]()
    {
        for (const auto& cmd: commands)
        {
            auto expected = runBash(cmd);
            auto got = runBash(wslBashScript(cmd));
            // the PID differs between runs
            boost::regex pid("PID===[0-9]+===PID");
            check(boost::regex_search(got, pid)==boost::regex_search(expected, pid),
                  "PID marker mismatch: got \"%s\"", got.c_str());
            expected = boost::regex_replace(expected, pid, "PID");
            got = boost::regex_replace(got, pid, "PID");
            check(got==expected,
                  "command \"%s\": output \"%s\", expected \"%s\"",
                  cmd.c_str(), got.c_str(), expected.c_str() );
        }
        auto launched = runBash(wslBashScript(commands[2]));
        check( launched.find("--workdir=/tmp/my dir --server")!=std::string::npos,
               "quoted arguments did not arrive: \"%s\"", launched.c_str() );
    });


    return tr.finish();
}
