// SPDX-License-Identifier: GPL-3.0-or-later
#include "../BrowserCatalogModel.h"
#include <iostream>
using namespace studio::browserCatalog;
int main()
{
    int failed=0;
    auto check=[&](bool ok,const char* name){if(!ok){std::cerr<<name<<'\n';++failed;}};
    check(family("Orchestral Strings")==family("Strings"),"string aliases");
    check(family("Reeds")==family("Flutes & Pipes"),"woodwind aliases");
    check(family("SoundFonts")=="Unclassified","format not musical family");
    check(family("Studio")=="Unclassified","vendor not musical family");
    check(family("Unknown")=="Unclassified","unknown remains explicit");
    check(gmFamily(46)=="Harp & Plucked Strings","GM harp");
    check(gmFamily(47)=="Drums & Percussion","GM timpani");
    check(gmFamily(52)=="Choirs & Voices","GM choir");
    check(gmFamily(80)=="Synthesizers","GM lead");
    check(gmFamily(127)=="Sound Effects","GM effects");
    check(gmFamily(128)=="Unclassified","invalid GM");
    check(!includes(Source::all,Source::appleEffects),"effects isolated");
    check(includes(Source::all,Source::garritan),"all includes Garritan");
    check(!includes(Source::factory,Source::imported),"factory is not imported");
    check(!includes(Source::obsidian,Source::synth),"Obsidian distinct");
    return failed?1:0;
}
