// SPDX-License-Identifier: GPL-3.0-or-later
#include "../AlchemyA1.h"
#include <iostream>

// No device, window, external recording lookup or file writes.
int main(int argc, char** argv)
{
    using namespace studio::obsidian;
    const bool render = argc == 3 && juce::String(argv[1]) == "--render";
    if ((!render && argc != 2) || !*argv[argc-1]) {
        std::cerr << "Usage: StudioAlchemyAudit [--render] <preset-directory>\n";
        return 2;
    }
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[argc-1]));
    const auto audit = alchemyA1::auditFolder(folder,2048,render);
    std::cout << audit.report.toRawUTF8();
    return audit.limited || !audit.inspected ? 2 : audit.failures ? 1 : 0;
}
