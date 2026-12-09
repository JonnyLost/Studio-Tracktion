// SPDX-License-Identifier: GPL-3.0-or-later
#include <juce_core/juce_core.h>
#include <cstdio>
using namespace juce;

static bool run(int instruments,int regions)
{
    MemoryOutputStream inner;
    inner<<"<STUDIO_SAMPLER name=\"Synthetic orchestral tone\">";
    for(int i=0;i<regions;++i)
        inner<<"<ZONE file=\"/Samples/Recording_"<<i<<".wav\" root=\"60\" low=\"48\" high=\"84\" gain=\"-2.5\" start=\"0\" end=\"48000\" loop=\"1\" loopStart=\"2000\" loopEnd=\"47000\"/>";
    inner<<"</STUDIO_SAMPLER>";
    const auto raw=inner.toUTF8();
    XmlElement edit("EDIT");
    for(int i=0;i<instruments;++i){
        auto* track=edit.createNewChildElement("TRACK");
        track->setAttribute("name","Synthetic track "+String(i));
        track->createNewChildElement("PLUGIN")->setAttribute("studioSamplerState",raw);
    }
    edit.setAttribute("characters",String::fromUTF8("A & B < C > D \"quote\" 'apostrophe' \n\t\r café 日本語 🎵"));
    TemporaryFile file(".tracktionedit");
    auto started=Time::getMillisecondCounterHiRes();
    if(!edit.writeTo(file.getFile()))return false;
    const auto write=Time::getMillisecondCounterHiRes()-started;
    started=Time::getMillisecondCounterHiRes();
    auto restored=XmlDocument::parse(file.getFile());
    const auto parse=Time::getMillisecondCounterHiRes()-started;
    if(!restored||!edit.isEquivalentTo(restored.get(),true))return false;
    for(auto* track:restored->getChildIterator()){
        auto* plugin=track->getChildByName("PLUGIN");
        if(!plugin||plugin->getStringAttribute("studioSamplerState")!=raw)return false;
    }
    std::printf("XML %d instruments x %d regions, %lld bytes: write %.1f ms, parse %.1f ms\n",
        instruments,regions,static_cast<long long>(file.getFile().getSize()),write,parse);
    // A broad guard against returning to minute-long synthetic parsing,
    // not a hardware-specific DAW latency promise.
    return !STUDIO_FAST_XML || parse<30000.;
}
int main(int argc,char** argv)
{
    const auto entities=XmlDocument::parse(String("<ROOT a=\"x&amp;y&quot;z&apos; &lt; &gt; &#65; &#x1f3b5;\" b='plain'/>"));
    if(!entities||entities->getStringAttribute("a")!=String::fromUTF8("x&y\"z' < > A 🎵")
        ||entities->getStringAttribute("b")!="plain")return 1;
    // On the opt-out baseline only use a smaller fixture by default; a
    // large quadratic baseline can be very slow. --small is comparable.
    if(argc>1&&String(argv[1])=="--small")return run(7,100)?0:1;
    if(!STUDIO_FAST_XML)return run(7,100)?0:1;
    return run(7,805)&&run(32,805)&&run(100,805)&&run(1,8192)?0:1;
}
