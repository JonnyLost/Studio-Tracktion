// SPDX-License-Identifier: GPL-3.0-or-later
#include "../AlchemyA1.h"
#include <iostream>

// No device, window, file writes or implicit recording lookup.
int main(int argc, char** argv)
{
    using namespace studio::obsidian;
    bool render=false, registered=false, valid=true;
    for(int i=1;i<argc-1;++i){
        if(juce::String(argv[i])=="--render")render=true;
        else if(juce::String(argv[i])=="--registered")registered=true;
        else valid=false;
    }
    if (!valid || argc<2 || !*argv[argc-1]) {
        std::cerr << "Usage: StudioAlchemyAudit [--registered] [--render] <preset-directory>\n";
        return 2;
    }
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[argc-1]));
    const auto audit = alchemyA1::auditFolder(folder,2048,render,registered ? alchemyA1::Playback::library : alchemyA1::Playback::inventory);
    std::cout << audit.report.toRawUTF8();
    return audit.limited || !audit.inspected ? 2 : audit.failures ? 1 : 0;
}
