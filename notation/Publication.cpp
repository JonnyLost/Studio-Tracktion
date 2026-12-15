// SPDX-License-Identifier: GPL-3.0-or-later
#include "Publication.h"
#include <fcntl.h>
#include <spawn.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>

extern char** environ;
namespace studio::notation
{
using namespace juce;

Publication::~Publication()
{
    if (pid > 0)
    {
        // The child owns its process group, including converter and engraver.
        ::kill (-pid, SIGKILL);
        while (::waitpid (pid, nullptr, 0) < 0 && errno == EINTR) {}
    }
    if (staging != File()) staging.deleteRecursively();
}

Result Publication::start (const File& tools, const File& folder, const File& script,
                           const String& xml, const StringArray& settings)
{
    if (! tools.getChildFile ("musicxml2ly").existsAsFile() || ! tools.getChildFile ("lilypond").existsAsFile())
        return Result::fail ("Choose the installed LilyPond bin folder containing lilypond and musicxml2ly.");
    if (! folder.isDirectory() || ! script.existsAsFile())
        return Result::fail ("The output folder or Studio publishing script is missing.");
    const auto tag = Uuid().toString().substring (0, 8);
    output = folder.getChildFile ("Studio Score " + tag);
    staging = folder.getChildFile (".studio-score-" + tag);
    if (output.exists() || staging.exists() || staging.createDirectory().failed())
        return Result::fail ("Cannot create a publication folder here.");
    const auto input = staging.getChildFile ("score.musicxml");
    if (! input.replaceWithText (xml)) return Result::fail ("Cannot write the temporary score.");
    log = staging.getChildFile ("publish.log");
    StringArray args { "/usr/bin/env", "python3", "-u", script.getFullPathName(), input.getFullPathName(),
                       staging.getChildFile ("result").getFullPathName(), "--bin", tools.getFullPathName() };
    args.addArray (settings);
    std::vector<char*> argv;
    for (const auto& arg : args) argv.push_back (const_cast<char*> (arg.toRawUTF8()));
    argv.push_back (nullptr);

    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init (&actions) != 0)
        return Result::fail ("Cannot arrange publisher output.");
    posix_spawnattr_t attributes;
    if (posix_spawnattr_init (&attributes) != 0)
    {
        posix_spawn_file_actions_destroy (&actions);
        return Result::fail ("Cannot initialize the publisher process.");
    }
    int error = posix_spawn_file_actions_addopen (&actions, STDOUT_FILENO, log.getFullPathName().toRawUTF8(),
                                                  O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (! error) error = posix_spawn_file_actions_adddup2 (&actions, STDOUT_FILENO, STDERR_FILENO);
    if (! error) error = posix_spawnattr_setflags (&attributes, POSIX_SPAWN_SETPGROUP);
    if (! error) error = posix_spawnattr_setpgroup (&attributes, 0);
    pid_t child = -1;
    if (! error) error = posix_spawn (&child, argv.front(), &actions, &attributes, argv.data(), environ);
    posix_spawnattr_destroy (&attributes);
    posix_spawn_file_actions_destroy (&actions);
    if (error) return Result::fail ("Local publishing could not start. Check the LilyPond and Python installations.");
    pid = child;
    return Result::ok();
}

std::optional<String> Publication::poll (String& progress)
{
    // Tail the log so a long publication cannot allocate an unbounded buffer.
    FileInputStream stream (log);
    if (stream.openedOk())
    {
        stream.setPosition (jmax<int64> (0, stream.getTotalLength() - 4096));
        const auto tail = stream.readEntireStreamAsString().trimEnd();
        const auto marker = tail.lastIndexOf ("Studio publishing ");
        if (marker >= 0) progress = tail.substring (marker).upToFirstOccurrenceOf ("\n", false, false);
    }
    int status = 0;
    const auto result = ::waitpid (pid, &status, WNOHANG);
    if (result == 0 || (result < 0 && errno == EINTR)) return {};
    pid = -1;
    if (result < 0 || ! WIFEXITED (status) || WEXITSTATUS (status) != 0)
    {
        String detail;
        if (stream.openedOk())
        {
            stream.setPosition (jmax<int64> (0, stream.getTotalLength() - 1024));
            detail = stream.readEntireStreamAsString().trim().fromLastOccurrenceOf ("\n", false, false);
        }
        return "Publishing failed. " + detail;
    }
    if (output.exists() || ! staging.getChildFile ("result").moveFileTo (output))
        return "Publishing finished but Studio could not move the results to the output folder.";
    return "Published to " + output.getFullPathName();
}
}
