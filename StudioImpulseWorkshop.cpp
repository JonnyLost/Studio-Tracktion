// SPDX-License-Identifier: GPL-3.0-or-later
#include "StudioImpulseWorkshop.h"
#include "StudioUI.h"
#include "StageConvolution.h"
#include "AcousticSpaceBrowser.h"
#include "tools/convolution/ImpulseWorkshop.h"

namespace studio::spatial
{
using namespace juce;
namespace w=acoustics::workshop;
namespace lib=acoustics::library;
namespace
{
class Waveform final : public Component
{
public:
    std::function<void(double)> onMark;
    void setWave(const acoustics::Impulse* ir,int zoom)
    {
        bins.clear();beginMs=endMs=0;peak=1;
        if(ir&&ir->rate>0&&ir->samples.getNumSamples()>0)
        {
            const int n=ir->samples.getNumSamples();
            const int end=zoom==2?std::min(n,int(ir->rate*.1)):zoom==3?std::min(n,int(ir->rate*.5)):n;
            endMs=end*1000./ir->rate;
            peak=0;
            for(int ch=0;ch<ir->samples.getNumChannels();++ch)
            {
                auto b=w::envelope(*ir,ch,0,end,768);
                for(const auto& v:b)peak=std::max({peak,std::abs(v.lo),std::abs(v.hi)});
                bins.push_back(std::move(b));
            }
            peak=std::max(peak,.000001f);
        }
        repaint();
    }
    void setMarks(double origin,double direct,double end,bool remove,bool showingPrepared)
    {marks={origin,direct,end};removing=remove;prepared=showingPrepared;repaint();}
    void paint(Graphics& g) override
    {
        auto b=getLocalBounds().reduced(2);
        g.setColour(colours::well);g.fillRoundedRectangle(b.toFloat(),4);
        if(bins.empty()||endMs<=beginMs)
        {g.setColour(colours::secondary);g.drawFittedText("Open an original WAV or registered acoustic space.",b,Justification::centred,1);return;}
        auto scaleCaption=b.removeFromBottom(appearance.line(11, 2));
        auto axis=b.removeFromBottom(appearance.line(11, 2));
        auto graph=b.reduced(4,2);graph.removeFromLeft(38);
        const auto x=[&](double ms){return float(graph.getX()+graph.getWidth()*std::clamp((ms-beginMs)/(endMs-beginMs),0.,1.));};
        if(!prepared)
        {
            g.setColour(Colour(0xffa75a52).withAlpha(.18f));
            if(removing&&marks[1]>marks[0])g.fillRect(Rectangle<float>(x(marks[0]),float(graph.getY()),x(marks[1])-x(marks[0]),float(graph.getHeight())));
        }
        const float h=float(graph.getHeight())/float(bins.size());
        for(size_t ch=0;ch<bins.size();++ch)
        {
            const float top=graph.getY()+float(ch)*h,mid=top+h*.5f;
            g.setColour(colours::secondary);g.setFont(uiFont(11.f));
            g.drawText("Ch "+String(int(ch+1)),b.getX()+3,int(top),36,int(h),Justification::centredLeft);
            g.setColour(colours::divider);g.drawHorizontalLine(int(mid),float(graph.getX()),float(graph.getRight()));
            const auto& row=bins[ch];g.setColour(Colour(0xff8db2c5));
            for(size_t i=0;i<row.size();++i)
            {
                const float at=graph.getX()+float(i)*graph.getWidth()/float(row.size());
                g.drawVerticalLine(int(at),mid-row[i].hi/peak*h*.43f,mid-row[i].lo/peak*h*.43f);
            }
        }
        if(!prepared)
        {
            const std::array<Colour,3> colors{Colour(0xff8ac2a0),Colour(0xffe59484),Colour(0xffd9bd83)};
            for(size_t i=0;i<marks.size();++i)
                if((i!=1||removing)&&marks[i]>=beginMs&&marks[i]<=endMs)
                {g.setColour(colors[i]);g.drawLine(x(marks[i]),float(graph.getY()),x(marks[i]),float(graph.getBottom()),1.5f);}
        }
        g.setColour(colours::secondary);g.setFont(uiFont(11.f));
        for(int i=0;i<=4;++i)
        {
            const auto ms=beginMs+(endMs-beginMs)*i/4.;
            const int xx=int(x(ms));g.drawFittedText(String(ms,1)+" ms",Rectangle<int>(xx-42,axis.getY(),84,axis.getHeight()).getIntersection(axis),Justification::centred,1);
        }
        g.drawFittedText("Scale +/- "+String(peak,3),scaleCaption,Justification::centredLeft,1);
    }
    void mouseDown(const MouseEvent& e) override
    {
        const int left=44,right=getWidth()-6;
        if(onMark&&!prepared&&endMs>beginMs&&right>left&&e.x>=left&&e.x<=right)
            onMark(beginMs+(endMs-beginMs)*double(e.x-left)/double(right-left));
    }
private:
    std::vector<std::vector<w::Bin>> bins;
    std::array<double,3> marks{};
    double beginMs=0,endMs=0;
    float peak=1;
    bool removing=false,prepared=false;
};
class Editor final : public Component, private Timer
{
public:
    explicit Editor(WorkshopWindow::Resolve r):resolve(std::move(r))
    {
        for(Component* c:std::initializer_list<Component*>{&open,&library,&refresh,&sourceLabel,&stats,&wave,&view,&zoom,&marker,
            &format,&wetType,&origin,&directEnd,&end,&fadeIn,&fadeOut,&gain,&originLabel,&directLabel,&endLabel,&fadeInLabel,&fadeOutLabel,&gainLabel,
            &prepareButton,&dry,&wet,&stop,&name,&category,&credit,&rights,&save,&status,
            &inspectPage,&preparePage,&savePage,&guide,&preferHybrid})
            addAndMakeVisible(*c);
        sourceLabel.setText("No impulse loaded",dontSendNotification);
        sourceLabel.setFont(uiFont(16.f));
        guide.setColour(Label::textColourId,colours::secondary);
        inspectPage.onClick=[this]{ showPage(Page::inspect); };
        preparePage.onClick=[this]{ showPage(Page::prepare); };
        savePage.onClick=[this]{ showPage(Page::save); };
        stats.setJustificationType(Justification::centredLeft);
        stats.setColour(Label::textColourId,colours::secondary);
        view.addItemList({"Original waveform","Prepared waveform"},1);view.setSelectedId(1,dontSendNotification);
        zoom.addItemList({"Full view","First 100 ms","First 500 ms"},1);zoom.setSelectedId(1,dontSendNotification);
        marker.addItemList({"Click marks origin","Click marks direct end","Click marks end"},1);marker.setSelectedId(1,dontSendNotification);
        format.addItem("Confirm source format",1);
        for(int i=1;i<=6;++i)format.addItem(w::formatName(w::Format(i)),i+1);
        format.setSelectedId(1,dontSendNotification);
        wetType.addItemList({"Confirm direct-sound treatment","Already wet-only","Remove documented direct interval"},1);
        wetType.setSelectedId(1,dontSendNotification);
        for(int i=0;i<4;++i)
        {
            maps[size_t(i)].setName(String(std::array<const char*,4>{"LL","LR","RL","RR"}[size_t(i)]));
            maps[size_t(i)].addItem(maps[size_t(i)].getName()+": choose",1);
            for(int ch=0;ch<4;++ch)maps[size_t(i)].addItem(maps[size_t(i)].getName()+" = ch "+String(ch+1),ch+2);
            maps[size_t(i)].setSelectedId(1,dontSendNotification);
            maps[size_t(i)].onChange=[this]{invalidate();};addAndMakeVisible(maps[size_t(i)]);
        }
        init(origin,originLabel,"Origin",0,30000,.001," ms");
        init(directEnd,directLabel,"Direct end",0,30000,.001," ms");
        init(end,endLabel,"Retained end",0,30000,.001," ms");
        init(fadeIn,fadeInLabel,"Fade in",0,250,.1," ms");
        init(fadeOut,fadeOutLabel,"Fade out",0,1000,.1," ms");
        init(gain,gainLabel,"Gain",-36,18,.1," dB");
        fadeIn.setValue(5,dontSendNotification);fadeOut.setValue(100,dontSendNotification);
        for(auto* s:{&origin,&directEnd,&end,&fadeIn,&fadeOut,&gain})s->onValueChange=[this]{invalidate();};
        view.onChange=[this]{refreshWave();};
        zoom.onChange=[this]{refreshWave();};
        format.onChange=[this]{invalidate();};wetType.onChange=[this]{invalidate();};
        wave.onMark=[this](double ms)
        {
            auto* slider=marker.getSelectedId()==1?&origin:marker.getSelectedId()==2?&directEnd:&end;
            slider->setValue(ms,sendNotificationSync);
        };
        name.setTextToShowWhenEmpty("New acoustic space name",colours::secondary);name.setInputRestrictions(160);
        credit.setTextToShowWhenEmpty("Source / author / capture / rights notes",colours::secondary);credit.setInputRestrictions(500);
        category.addItemList(lib::categories(),1);category.setSelectedId(lib::categories().size(),dontSendNotification);
        preferHybrid.setButtonText("Prefer Hybrid in Automatic");
        rights.setButtonText("I have permission for this local derivative");
        open.onClick=[this]{chooseFile();};
        refresh.onClick=[this]{populate();};
        library.onChange=[this]
        {
            const auto index=library.getSelectedId()-1;
            if(isPositiveAndBelow(index,int(entries.size())))
            {
                const auto selected=entries[size_t(index)];
                load(lib::audioFile(selected.root,selected.preset),&selected);
            }
        };
        prepareButton.onClick=[this]{prepareNow();};
        dry.onClick=[this]{play(true);};wet.onClick=[this]{play(false);};stop.onClick=[this]{stopPreview();};
        save.onClick=[this]{saveNow();};
        populate();setStatus("Choose a local WAV or a registered space.");showPage(Page::inspect);refreshState();startTimerHz(10);
    }
    ~Editor() override{stopTimer();stopPreview();}
    void stopPreview()
    {
        if(activeAuditioner==this)activeAuditioner=nullptr;
        if(manager!=nullptr){manager->removeAudioCallback(&player);manager=nullptr;}
        player.setSource(nullptr);memorySource.reset();preview.setSize(0,0);
    }
   #if STUDIO_SPATIAL_TESTS
    bool showPageForReview(int index)
    {
        if (index == 0)
        {
            if (entries.empty()) return false;
            const auto sourceEntry=entries.front();
            load(lib::audioFile(sourceEntry.root,sourceEntry.preset),&sourceEntry);
            if (original.samples.getNumSamples() == 0) return false;
        }
        if (index == 2)
        {
            wetType.setSelectedId(2,dontSendNotification);
            prepareNow();
            if (!validPrepared) return false;
        }
        showPage(index == 0 ? Page::inspect : index == 1 ? Page::prepare : Page::save);
        return true;
    }
   #endif
    Point<int> minimumSize() const
    {
        return { appearance.span(590), appearance.px(113) + 9*appearance.control(29)
            + appearance.control(40) + appearance.control(34) };
    }

    void resized() override
    {
        sourceLabel.setFont(uiFont(16.f));
        auto area=getLocalBounds().reduced(appearance.px(12));
        const auto h=appearance.control(29);
        auto row=area.removeFromTop(h);
        inspectPage.setBounds(row.removeFromLeft(row.getWidth()/3).reduced(2,0));
        preparePage.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2,0));
        savePage.setBounds(row.reduced(2,0));
        guide.setBounds(area.removeFromTop(appearance.control(34)));
        status.setBounds(area.removeFromBottom(appearance.control(40)));
        sourceLabel.setBounds(area.removeFromTop(h));

        if(page==Page::inspect)
        {
            row=area.removeFromTop(h);
            open.setBounds(row.removeFromLeft(appearance.span(118)).reduced(2,0));
            refresh.setBounds(row.removeFromRight(appearance.span(88)).reduced(2,0));
            library.setBounds(row.reduced(2,0));
            stats.setBounds(area.removeFromTop(appearance.control(53)));
        }

        if(page!=Page::save)
        {
            row=area.removeFromTop(h);
            view.setBounds(row.removeFromLeft(row.getWidth()/3).reduced(2,0));
            zoom.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2,0));
            if(page==Page::prepare) marker.setBounds(row.reduced(2,0));
            const auto reserved=page==Page::prepare?6*h:0;
            wave.setBounds(area.removeFromTop(std::max(0,area.getHeight()-reserved)).reduced(2));
        }

        if(page==Page::prepare)
        {
            row=area.removeFromTop(h);
            format.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2,0));
            wetType.setBounds(row.reduced(2,0));
            row=area.removeFromTop(h);
            for(int i=0;i<4;++i)maps[size_t(i)].setBounds(row.removeFromLeft(row.getWidth()/(4-i)).reduced(2,0));
            const auto pair=[&](Rectangle<int> r,Label& label,Slider& slider)
            {
                label.setBounds(r.removeFromLeft(appearance.span(91)));
                slider.setBounds(r.reduced(2,0));
            };
            row=area.removeFromTop(h);pair(row.removeFromLeft(row.getWidth()/2),originLabel,origin);pair(row,directLabel,directEnd);
            row=area.removeFromTop(h);pair(row.removeFromLeft(row.getWidth()/2),endLabel,end);pair(row,gainLabel,gain);
            row=area.removeFromTop(h);pair(row.removeFromLeft(row.getWidth()/2),fadeInLabel,fadeIn);pair(row,fadeOutLabel,fadeOut);
            prepareButton.setBounds(area.removeFromTop(h).withWidth(appearance.span(140)));
        }

        if(page==Page::save)
        {
            row=area.removeFromTop(h);
            dry.setBounds(row.removeFromLeft(row.getWidth()/3).reduced(2,0));
            wet.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2,0));
            stop.setBounds(row.reduced(2,0));
            area.removeFromTop(appearance.px(12));
            row=area.removeFromTop(h);
            name.setBounds(row.removeFromLeft(row.getWidth()/2).reduced(2,0));
            category.setBounds(row.reduced(2,0));
            credit.setBounds(area.removeFromTop(h).reduced(2,0));
            rights.setBounds(area.removeFromTop(h));
            preferHybrid.setBounds(area.removeFromTop(h));
            save.setBounds(area.removeFromTop(h).withWidth(appearance.span(180)));
        }
    }
private:
    enum class Page { inspect, prepare, save };
    Page page=Page::inspect;
    TextButton inspectPage{"Import & inspect"}, preparePage{"Prepare"}, savePage{"Audition & register"};
    Label guide;
    WorkshopWindow::Resolve resolve;
    File source;
    String sourceHash,sourceCredit,sourceRights;
    acoustics::Impulse original;
    w::Prepared prepared;
    w::Recipe preparedRecipe;
    bool validPrepared=false;
    std::vector<lib::LocatedPreset> entries;
    TextButton open{"Open WAV"},refresh{"Refresh"},prepareButton{"Prepare"},dry{"Audition dry"},wet{"Audition wet"},stop{"Stop"},save{"Save & register"};
    ComboBox library,view,zoom,marker,format,wetType,category;
    std::array<ComboBox,4> maps;
    Label sourceLabel,stats,originLabel,directLabel,endLabel,fadeInLabel,fadeOutLabel,gainLabel,status;
    Slider origin,directEnd,end,fadeIn,fadeOut,gain;
    TextEditor name,credit;
    ToggleButton rights, preferHybrid;
    Waveform wave;
    inline static Editor* activeAuditioner=nullptr; // settings-thread only, one Workshop audition at a time
    AudioDeviceManager* manager=nullptr;
    AudioBuffer<float> preview;
    std::unique_ptr<MemoryAudioSource> memorySource;
    AudioSourcePlayer player;
    double previewDeadline=0,previewRate=0;
    void showPage(Page next)
    {
        if (page==Page::save && next!=Page::save) stopPreview();
        page=next;
        const bool inspecting=page==Page::inspect, preparing=page==Page::prepare, saving=page==Page::save;
        inspectPage.setToggleState(inspecting,dontSendNotification);
        preparePage.setToggleState(preparing,dontSendNotification);
        savePage.setToggleState(saving,dontSendNotification);
        for(Component* c:std::initializer_list<Component*>{&open,&library,&refresh,&stats}) c->setVisible(inspecting);
        for(Component* c:std::initializer_list<Component*>{&view,&zoom,&wave}) c->setVisible(!saving);
        for(Component* c:std::initializer_list<Component*>{&marker,&format,&wetType,&origin,&directEnd,&end,&fadeIn,
             &fadeOut,&gain,&originLabel,&directLabel,&endLabel,&fadeInLabel,&fadeOutLabel,&gainLabel,&prepareButton})
            c->setVisible(preparing);
        for(auto& map:maps) map.setVisible(preparing);
        for(Component* c:std::initializer_list<Component*>{&dry,&wet,&stop,&name,&category,&credit,&rights,&preferHybrid,&save})
            c->setVisible(saving);
        guide.setText(inspecting?"Choose a local impulse and inspect its waveform."
            : preparing?"Confirm the channel layout and set the retained part of the impulse."
                       :"Compare dry and wet, name the new space, then save and register it.",dontSendNotification);
        resized();
    }
    void setStatus(const String& s){status.setText(s,dontSendNotification);status.setTooltip(s);}
    tracktion::Edit* stoppedEdit()const
    {
        auto* edit=resolve();
        return edit&&!edit->getTransport().isPlaying()&&!edit->getTransport().isRecording()?edit:nullptr;
    }
    void init(Slider& s,Label& l,const char* title,double lo,double hi,double step,const char* suffix)
    {
        l.setText(title,dontSendNotification);s.setName(title);s.setRange(lo,hi,step);s.setSliderStyle(Slider::LinearHorizontal);
        s.setTextBoxStyle(Slider::TextBoxRight,false,86,22);s.setTextValueSuffix(suffix);
    }
    void populate()
    {
        lib::Registry registry;entries.clear();
        auto r=lib::readRegistry(convolution::registryLocation(),registry);
        if(r.wasOk())entries=lib::browse(registry);
        library.clear(dontSendNotification);
        for(size_t i=0;i<entries.size();++i)library.addItem(convolution::displayName(entries[i].preset)+" | "+lib::originName(entries[i].preset.origin),int(i+1));
        library.setTextWhenNothingSelected(entries.empty()?"No registered spaces":"Inspect registered acoustic space");
    }
    void chooseFile()
    {
        if(!stoppedEdit())return;
        auto chooser=std::make_shared<FileChooser>("Inspect original standard WAV",File(),"*.wav");
        const SafePointer<Editor> safe(this);
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[safe,chooser](const FileChooser& fc)
        {
            if(safe&&safe->stoppedEdit()&&fc.getResult().existsAsFile())
            {safe->library.setSelectedId(0,dontSendNotification);safe->load(fc.getResult(),nullptr);}
        });
    }
    void load(const File& file,const lib::LocatedPreset* registered)
    {
        if(!stoppedEdit())return;
        stopPreview();acoustics::Impulse ir;String before,after;
        auto r=lib::digest(file,lib::maxAudio,before);
        if(r.wasOk())r=registered?lib::verifyAudio(file,registered->preset,ir):acoustics::readWave(file,ir);
        if(r.wasOk())r=lib::digest(file,lib::maxAudio,after);
        if(r.failed()||before!=after){setStatus(r.failed()?r.getErrorMessage():String("Source changed during inspection."));return;}
        source=file;sourceHash=after;original=std::move(ir);
        sourceCredit=registered?registered->preset.source+" | Parent "+registered->ref.libraryId+"/"+registered->ref.presetId:file.getFileName();
        sourceRights=registered?registered->preset.license:"User-local; redistribution not established";
        const auto duration=1000.*original.samples.getNumSamples()/original.rate;
        sourceLabel.setText((registered?registered->preset.name:file.getFileName())+" | "+String(original.samples.getNumChannels())+
            " ch | "+String(original.rate/1000,1)+" kHz | "+String(duration/1000,3)+" s",dontSendNotification);
        sourceLabel.setTooltip("SHA256 "+sourceHash+" | "+sourceCredit+" | "+sourceRights);
        String summary;
        const auto metrics=w::inspect(original);
        for(size_t i=0;i<metrics.size();++i)
        {
            const auto& s=metrics[i];
            summary+="Ch "+String(int(i+1))+": "+String(Decibels::gainToDecibels(s.peak,-160.f),1)+" dBFS peak at "+String(s.peakMs,2)+" ms"
                +(i+1==metrics.size()?"":i%2==0?"   |   ":"\n");
        }
        stats.setText(summary,dontSendNotification);
        String report="Peak times are not verified direct arrivals. Full-source RMS and sum-of-squares:";
        for(size_t i=0;i<metrics.size();++i)report+="\nCh "+String(int(i+1))+" | RMS "+String(Decibels::gainToDecibels(float(metrics[i].rms),-160.f),1)+" dBFS | Energy "+String(metrics[i].energy,6);
        stats.setTooltip(report);
        for(auto* s:{&origin,&directEnd,&end})s->setRange(0,std::floor(duration*1000.)/1000.,.001);
        origin.setValue(0,dontSendNotification);directEnd.setValue(0,dontSendNotification);end.setValue(std::min(4000.,duration),dontSendNotification);
        fadeIn.setValue(std::min(5.,duration*.05),dontSendNotification);fadeOut.setValue(std::min(100.,duration*.1),dontSendNotification);
        gain.setValue(0,dontSendNotification);
        format.setSelectedId(original.samples.getNumChannels()==1?2:1,dontSendNotification);
        for(auto& map:maps)map.setSelectedId(1,dontSendNotification);
        if(registered)
        {
            const auto& p=registered->preset;
            format.setSelectedId(p.room.layout==acoustics::Layout::dualMono?2:p.room.layout==acoustics::Layout::monoToStereo?3:p.room.layout==acoustics::Layout::stereo?4:5,dontSendNotification);
            if(p.room.layout==acoustics::Layout::trueStereo)for(int i=0;i<4;++i)maps[size_t(i)].setSelectedId(p.room.mapping[size_t(i)]+2,dontSendNotification);
        }
        wetType.setSelectedId(1,dontSendNotification);
        name.setText((registered?registered->preset.name:file.getFileNameWithoutExtension())+" - Workshop",false);
        credit.clear();rights.setToggleState(false,dontSendNotification);
        preferHybrid.setToggleState(false,dontSendNotification);
        view.setSelectedId(1,dontSendNotification);zoom.setSelectedId(1,dontSendNotification);
        invalidate();refreshWave();setStatus("Inspect waveform and confirm layout and wet-only treatment.");
    }
    w::Recipe recipe()const
    {
        w::Recipe r;r.format=w::Format(std::max(0,format.getSelectedId()-1));
        if(r.format==w::Format::matrix)for(int i=0;i<4;++i)r.map[size_t(i)]=maps[size_t(i)].getSelectedId()-2;
        r.wetConfirmed=wetType.getSelectedId()>1;r.removeDirect=wetType.getSelectedId()==3;
        r.originMs=origin.getValue();r.directEndMs=directEnd.getValue();r.endMs=end.getValue();
        r.fadeInMs=fadeIn.getValue();r.fadeOutMs=fadeOut.getValue();r.gainDb=gain.getValue();return r;
    }
    void invalidate()
    {
        const bool displayedPrepared=validPrepared&&view.getSelectedId()==2;
        stopPreview();validPrepared=false;prepared={};view.setSelectedId(1,dontSendNotification);
        // Marker/gain dragging does not rescan a potentially 30-second source.
        if(displayedPrepared)refreshWave();else updateMarks();
        refreshState();setStatus("Edit changed; prepare before audition or save.");
    }
    void refreshWave()
    {
        const bool showPrepared=validPrepared&&view.getSelectedId()==2;
        wave.setWave(showPrepared?&prepared.ir:source.existsAsFile()?&original:nullptr,zoom.getSelectedId());
        updateMarks();
    }
    void updateMarks()
    {
        const auto r=recipe();wave.setMarks(r.originMs,r.directEndMs,r.endMs,r.removeDirect,validPrepared&&view.getSelectedId()==2);
    }
    void prepareNow()
    {
        if(!stoppedEdit()||!source.existsAsFile())return;
        stopPreview();w::Prepared result;const auto r=recipe();
        auto status=w::prepare(original,r,result);
        if(status.failed()){validPrepared=false;setStatus(status.getErrorMessage());refreshState();return;}
        prepared=std::move(result);preparedRecipe=r;validPrepared=true;
        view.setSelectedId(2,dontSendNotification);refreshWave();refreshState();
        setStatus("Prepared "+String(prepared.ir.samples.getNumSamples()/prepared.ir.rate,3)+" s | "+lib::layoutName(prepared.layout)+" | original unchanged.");
    }
    void play(bool dryOnly)
    {
        auto* edit=stoppedEdit();if(!edit||!validPrepared)return;
        stopPreview();auto& devices=edit->engine.getDeviceManager().deviceManager;
        auto* device=devices.getCurrentAudioDevice();
        if(!device||!device->isOpen()||device->getActiveOutputChannels().countNumberOfSetBits()<2)
        {setStatus("An active stereo output device is required.");return;}
        const double rate=device->getCurrentSampleRate();
        if(auto r=w::audition(prepared,rate,dryOnly,preview);r.failed()){setStatus(r.getErrorMessage());return;}
        if(activeAuditioner!=nullptr&&activeAuditioner!=this)activeAuditioner->stopPreview();
        memorySource=std::make_unique<MemoryAudioSource>(preview,false,false);
        player.setSource(memorySource.get());manager=&devices;previewRate=rate;
        previewDeadline=Time::getMillisecondCounterHiRes()+1000.*preview.getNumSamples()/rate+150.;
        manager->addAudioCallback(&player);activeAuditioner=this;
        setStatus(dryOnly?"Dry reference audition (monitor only).":"Wet audition (monitor only; capped level).");
    }
    void saveNow()
    {
        if(!stoppedEdit()||!validPrepared)return;
        if(!rights.getToggleState()){setStatus("Confirm permission to create this local derivative.");return;}
        stopPreview();lib::Preset p;p.name=name.getText().trim();p.category=category.getText();
        if(p.name.isEmpty()){setStatus("Enter a name for the new space.");return;}
        p.source=(sourceCredit+" | "+credit.getText().trim()).substring(0,920);
        p.license=sourceRights.substring(0,1900);
        p.description="Local Workshop derivative; original recording preserved.";
        p.preferHybrid=preferHybrid.getToggleState();
        lib::Catalog catalog;String id;
        auto r=w::save(w::root(),convolution::registryLocation(),source,sourceHash,preparedRecipe,p,catalog,id);
        setStatus(r.failed()?r.getErrorMessage():String("Saved and registered. Refresh Acoustic Spaces or Studio Convolution."));
        if(r.wasOk())populate();
    }
    void refreshState()
    {
        const bool ready=stoppedEdit()!=nullptr,loaded=original.samples.getNumSamples()>0;
        open.setEnabled(ready);refresh.setEnabled(ready);library.setEnabled(ready);
        for(Component* c:std::initializer_list<Component*>{&format,&wetType,&origin,&end,&gain,&fadeIn,&fadeOut,&prepareButton})
            c->setEnabled(ready&&loaded);
        directEnd.setEnabled(ready&&loaded&&wetType.getSelectedId()==3);
        for(auto& map:maps)map.setEnabled(ready&&loaded&&format.getSelectedId()==5);
        for(auto* b:{&dry,&wet,&save})b->setEnabled(ready&&validPrepared);
        stop.setEnabled(manager!=nullptr);
    }
    void timerCallback() override
    {
        if(manager)
        {
            auto* device=manager->getCurrentAudioDevice();
            if(!stoppedEdit()||!isShowing()||!device||device->getCurrentSampleRate()!=previewRate||
                Time::getMillisecondCounterHiRes()>=previewDeadline)stopPreview();
        }
        refreshState();
    }
};
}
WorkshopWindow::WorkshopWindow(Resolve resolve):DocumentWindow("Studio Impulse Response Workshop",colours::canvas,DocumentWindow::closeButton)
{
    setUsingNativeTitleBar(true);
    setContentOwned(new AcousticEditorViewport<Editor>(std::move(resolve)),true);
    setResizable(true,false);
    const auto* display=Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const auto area=display?display->userArea:Rectangle<int>(0,0,970,650);
    setResizeLimits(juce::jmin(660,area.getWidth()),juce::jmin(420,area.getHeight()),1450,1100);
    centreWithSize(juce::jmin(970,area.getWidth()),juce::jmin(620,area.getHeight()-30));
    setVisible(true);
}
void WorkshopWindow::closeButtonPressed()
{
    if(auto* c=dynamic_cast<AcousticEditorViewport<Editor>*>(getContentComponent()))c->editor.stopPreview();
    setVisible(false);
}
#if STUDIO_SPATIAL_TESTS
bool WorkshopWindow::showPageForReview(int index)
{
    if (auto* content=dynamic_cast<AcousticEditorViewport<Editor>*>(getContentComponent()))
        return content->editor.showPageForReview(index);
    return false;
}
#endif
void WorkshopWindow::appearanceChanged()
{
    setBackgroundColour(colours::canvas);
    if(auto* c=getContentComponent()){c->resized();c->repaint();}
}
}
