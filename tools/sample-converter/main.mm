// SPDX-License-Identifier: GPL-3.0-or-later
#import <Cocoa/Cocoa.h>
#import <CommonCrypto/CommonDigest.h>
#include "Converter.h"
#include <memory>
#include <iomanip>
#include <sstream>

using namespace studio::sampleconverter;
namespace recovery=studio::recovery;
static NSString* ns(const std::string& s){return [NSString stringWithUTF8String:s.c_str()]?:@"(unreadable text)";}
static fs::path path(NSString* s){return fs::path(s.fileSystemRepresentation);}
static std::string sha(const fs::path& file){
    std::ifstream in(file,std::ios::binary);
    if(!in)throw std::runtime_error("Cannot hash recording.");
    CC_SHA256_CTX ctx;CC_SHA256_Init(&ctx);
    std::array<char,65536> b{};
    while(in){in.read(b.data(),b.size());if(in.gcount())CC_SHA256_Update(&ctx,b.data(),(CC_LONG)in.gcount());}
    if(in.bad())throw std::runtime_error("Hash read failure.");
    unsigned char bytes[CC_SHA256_DIGEST_LENGTH];CC_SHA256_Final(bytes,&ctx);
    std::ostringstream out;out<<std::hex<<std::setfill('0');
    for(auto v:bytes)out<<std::setw(2)<<unsigned(v);
    return out.str();
}
static NSTextField* label(NSString* s){auto x=[NSTextField labelWithString:s];x.maximumNumberOfLines=0;return x;}
static NSButton* button(NSString* s,id owner,SEL action){return [NSButton buttonWithTitle:s target:owner action:action];}
@interface ConverterApp : NSObject<NSApplicationDelegate,NSWindowDelegate> {
    NSWindow* window;
    NSTextField *source,*destination,*status;
    NSTextView* logView;
    NSProgressIndicator* progress;
    NSPopUpButton *bits,*channels,*rates,*order;
    NSButton *raw,*chooseSource,*chooseDest,*scan,*audition,*convertButton,*cancelButton;
    NSSound* sound;
    std::unique_ptr<TempDirectory> preview;
    std::atomic<bool> cancelled;
    BOOL busy, auditioned;
    std::vector<fs::path> auditionCandidates;
    std::size_t auditionIndex;
}
@end
@implementation ConverterApp
-(void)applicationDidFinishLaunching:(NSNotification*)n {
    (void)n;
    auditionIndex=0;
    window=[[NSWindow alloc]initWithContentRect:NSMakeRect(0,0,780,660) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    window.title=@"Studio Sample Converter — NL1";
    window.delegate=self;window.minSize=NSMakeSize(650,570);
    NSStackView* stack=[[NSStackView alloc]init];stack.orientation=NSUserInterfaceLayoutOrientationVertical;stack.alignment=NSLayoutAttributeLeading;stack.spacing=9;stack.translatesAutoresizingMaskIntoConstraints=NO;
    [window.contentView addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[[stack.leadingAnchor constraintEqualToAnchor:window.contentView.leadingAnchor constant:20],[stack.trailingAnchor constraintEqualToAnchor:window.contentView.trailingAnchor constant:-20],[stack.topAnchor constraintEqualToAnchor:window.contentView.topAnchor constant:20],[stack.bottomAnchor constraintEqualToAnchor:window.contentView.bottomAnchor constant:-20]]];
    auto title=label(@"Studio Sample Converter");title.font=[NSFont boldSystemFontOfSize:25];[stack addArrangedSubview:title];
    auto subtitle=label(@"Convert your local .audio recordings to WAV. Preserve sample data and folder structure. Never overwrite existing recordings.");[stack addArrangedSubview:subtitle];[subtitle.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    source=label(@"No source selected");source.lineBreakMode=NSLineBreakByTruncatingMiddle;
    destination=label(@"No destination selected");destination.lineBreakMode=NSLineBreakByTruncatingMiddle;
    chooseSource=button(@"Choose Source…",self,@selector(selectSource:));chooseDest=button(@"Choose Destination…",self,@selector(selectDest:));
    for(NSArray* pair in @[@[chooseSource,source],@[chooseDest,destination]]){
        auto row=[NSStackView stackViewWithViews:pair];row.orientation=NSUserInterfaceLayoutOrientationHorizontal;[stack addArrangedSubview:row];[row.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
        [pair[0] setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    }
    raw=[NSButton checkboxWithTitle:@"Include headerless PCM with explicitly approved layout" target:self action:@selector(layoutChanged:)];[stack addArrangedSubview:raw];
    bits=[[NSPopUpButton alloc]init];[bits addItemsWithTitles:@[@"16-bit",@"24-bit"]];
    channels=[[NSPopUpButton alloc]init];[channels addItemsWithTitles:@[@"Stereo",@"Mono"]];
    rates=[[NSPopUpButton alloc]init];[rates addItemsWithTitles:@[@"44100 Hz",@"48000 Hz",@"22050 Hz",@"96000 Hz"]];
    order=[[NSPopUpButton alloc]init];[order addItemsWithTitles:@[@"Little endian",@"Big endian"]];
    for(NSPopUpButton* b in @[bits,channels,rates,order]){b.target=self;b.action=@selector(layoutChanged:);}
    auto format=[NSStackView stackViewWithViews:@[bits,channels,rates,order]];format.orientation=NSUserInterfaceLayoutOrientationHorizontal;[stack addArrangedSubview:format];
    auto note=label(@"For raw files, select a folder with a consistent recording format, audition a representative file, then approve that layout. Signal screening is not proof of sample rate or channel count.");note.textColor=NSColor.secondaryLabelColor;[stack addArrangedSubview:note];[note.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    scan=button(@"Analyze",self,@selector(analyze:));audition=button(@"Audition Sample",self,@selector(audition:));
    convertButton=button(@"Convert",self,@selector(convert:));cancelButton=button(@"Cancel",self,@selector(cancel:));
    auto actions=[NSStackView stackViewWithViews:@[scan,audition,convertButton,cancelButton]];actions.orientation=NSUserInterfaceLayoutOrientationHorizontal;[stack addArrangedSubview:actions];
    progress=[[NSProgressIndicator alloc]init];progress.indeterminate=NO;progress.minValue=0;progress.maxValue=100;[stack addArrangedSubview:progress];[progress.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    status=label(@"Choose source and destination folders.");[stack addArrangedSubview:status];[status.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    auto scroll=[[NSScrollView alloc]init];scroll.hasVerticalScroller=YES;scroll.borderType=NSBezelBorder;
    logView=[[NSTextView alloc]init];logView.editable=NO;logView.textColor=NSColor.textColor;logView.backgroundColor=NSColor.textBackgroundColor;logView.drawsBackground=YES;logView.font=[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];logView.autoresizingMask=NSViewWidthSizable;scroll.documentView=logView;[stack addArrangedSubview:scroll];[scroll.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;[scroll.heightAnchor constraintGreaterThanOrEqualToConstant:120].active=YES;
    [self refresh];[window center];[window makeKeyAndOrderFront:nil];[NSApp activateIgnoringOtherApps:YES];
}
-(BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender{(void)sender;return YES;}
-(BOOL)windowShouldClose:(NSWindow*)sender{(void)sender;if(busy){cancelled.store(true);status.stringValue=@"Cancelling; close after the current file finishes.";return NO;}return YES;}
-(void)refresh {
    BOOL ready=[source.stringValue hasPrefix:@"/"]&&[destination.stringValue hasPrefix:@"/"];
    chooseSource.enabled=chooseDest.enabled=raw.enabled=!busy;
    for(NSPopUpButton* b in @[bits,channels,rates,order])b.enabled=!busy&&raw.state==NSControlStateValueOn;
    scan.enabled=!busy&&ready;
    audition.enabled=!busy&&raw.state==NSControlStateValueOn&&!auditionCandidates.empty();
    audition.title=auditioned?@"Audition Next Sample":@"Audition Sample";
    audition.toolTip=@"Play the next eligible raw recording from Analyze. No file picker needed.";
    convertButton.enabled=!busy&&ready&&(raw.state!=NSControlStateValueOn||auditioned);
    cancelButton.enabled=busy;
}
-(void)layoutChanged:(id)sender{(void)sender;auditioned=NO;auditionCandidates.clear();auditionIndex=0;[sound stop];sound=nil;preview.reset();[self refresh];}
-(void)choose:(NSTextField*)field{
    auto p=[NSOpenPanel openPanel];p.canChooseDirectories=YES;p.canChooseFiles=NO;p.allowsMultipleSelection=NO;p.canCreateDirectories=field==destination;
    if([p runModal]==NSModalResponseOK){field.stringValue=p.URL.path;[self layoutChanged:nil];}
}
-(void)selectSource:(id)sender{(void)sender;[self choose:source];}
-(void)selectDest:(id)sender{(void)sender;[self choose:destination];}
-(Pcm)layout{
    return {bits.indexOfSelectedItem==0?16u:24u,channels.indexOfSelectedItem==0?2u:1u,(unsigned)rates.titleOfSelectedItem.intValue,0,0,order.indexOfSelectedItem==1};
}
-(void)append:(NSString*)s{
    [logView.textStorage appendAttributedString:[[NSAttributedString alloc]initWithString:[s stringByAppendingString:@"\n"] attributes:@{NSFontAttributeName:[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular],NSForegroundColorAttributeName:NSColor.textColor}]];
    [logView scrollRangeToVisible:NSMakeRange(logView.string.length,0)];
}
-(void)error:(NSString*)message{auto a=[[NSAlert alloc]init];a.messageText=@"Conversion issue";a.informativeText=message;[a runModal];}
-(void)audition:(id)sender{
    (void)sender;auditioned=NO;[sound stop];sound=nil;preview.reset();[self refresh];
    if(auditionCandidates.empty()){status.stringValue=@"Analyze the source folder first.";return;}
    try{
        const auto candidate=auditionCandidates[auditionIndex%auditionCandidates.size()];
        auditionIndex=(auditionIndex+1)%auditionCandidates.size();
        auto f=fs::canonical(candidate),root=fs::canonical(path(source.stringValue));
        if(!within(root,f))throw std::runtime_error("Choose a recording inside the selected source folder.");
        auto pcm=[self layout];std::atomic<bool> stop{false};const auto fmt=studio::sampleconverter::analyze(f,pcm,stop);
        if(!fmt.raw)throw std::runtime_error("This is already a WAV container. Select a headerless .audio recording.");
        preview=std::make_unique<TempDirectory>(fs::canonical(path(NSTemporaryDirectory())));
        auto output=preview->path/"preview.wav";
        std::ifstream in(f,std::ios::binary);std::ofstream out(output,std::ios::binary);
        recovery::convert(in,out,fs::file_size(f),fmt.pcm,stop);out.close();
        sound=[[NSSound alloc]initWithContentsOfFile:ns(output.string()) byReference:YES];
        if(!sound||![sound play])throw std::runtime_error("Preview playback failed.");
        auditioned=YES;status.stringValue=[NSString stringWithFormat:@"Playing %@ — listen before approving conversion.",ns(f.filename().string())];
        [self append:[NSString stringWithFormat:@"Audition: %@ — %u-bit, %u channels, %u Hz; screening %.3f",ns(f.filename().string()),fmt.pcm.bits,fmt.pcm.channels,fmt.pcm.rate,fmt.score]];
    }catch(const std::exception& e){[self error:ns(e.what())];}
    [self refresh];
}
-(void)analyze:(id)sender{(void)sender;[self run:NO];}
-(void)convert:(id)sender{
    (void)sender;
    if(raw.state==NSControlStateValueOn){
        if(!auditioned)return;
        auto a=[[NSAlert alloc]init];a.messageText=@"Approve raw PCM layout for this source folder?";
        a.informativeText=@"Confirm that you listened to the audition and verified the layout for this recording family. Different bit depths, rates or channel layouts can sound wrong even if signal screening passes. Select only a consistent family. Originals remain untouched.";
        [a addButtonWithTitle:@"Approve & Convert"];[a addButtonWithTitle:@"Cancel"];if([a runModal]!=NSAlertFirstButtonReturn)return;
    }
    [self run:YES];
}
-(void)cancel:(id)sender{(void)sender;cancelled.store(true);status.stringValue=@"Cancelling…";}
-(void)run:(BOOL)writing{
    [sound stop];sound=nil;preview.reset();
    if(!writing){auditioned=NO;auditionCandidates.clear();auditionIndex=0;}
    busy=YES;cancelled.store(false);progress.doubleValue=0;logView.string=@"";status.stringValue=@"Scanning recordings…";[self refresh];
    const fs::path root=path(source.stringValue),dest=path(destination.stringValue);
    const std::optional<Pcm> layout=raw.state==NSControlStateValueOn?std::optional<Pcm>([self layout]):std::nullopt;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        @autoreleasepool{
            unsigned done=0,ok=0,reused=0,failed=0;std::string fatal;NSString* reportPath=nil;
            NSMutableArray* rows=[NSMutableArray array];
            std::vector<fs::path> candidates;
            try{
                const auto items=inventory(root,dest,cancelled);
                for(const auto& item:items){
                    if(cancelled.load())break;
                    @autoreleasepool{
                        auto row=[NSMutableDictionary dictionary];row[@"source"]=ns(item.relative.generic_string());
                        row[@"output"]=ns(item.output.lexically_relative(fs::canonical(dest)).generic_string());
                        try{
                            Format fmt;
                            if(writing){
                                auto r=convertOne(item,layout,sha,cancelled);fmt=r.format;
                                row[@"source_sha256"]=ns(r.sourceHash);row[@"wav_sha256"]=ns(r.outputHash);row[@"status"]=r.reused?@"reused":@"converted";if(r.reused)++reused;
                            }else{fmt=studio::sampleconverter::analyze(item.source,layout,cancelled);row[@"status"]=fmt.raw?@"candidate; not verified":@"valid WAV";}
                            row[@"bits"]=@(fmt.pcm.bits);row[@"channels"]=@(fmt.pcm.channels);row[@"rate"]=@(fmt.pcm.rate);row[@"frames"]=@(fmt.pcm.frames);
                            row[@"interpretation"]=fmt.raw?(writing?@"user-approved raw PCM":@"raw candidate"):@"WAV header";
                            if(fmt.raw){row[@"signal_score"]=@(fmt.score);row[@"byte_order"]=fmt.pcm.bigEndian?@"big":@"little";}
                            if(!writing&&fmt.raw)candidates.push_back(item.source);
                            ++ok;
                        }catch(const std::exception& e){row[@"status"]=@"skipped";row[@"reason"]=ns(e.what());++failed;}
                        [rows addObject:row];++done;
                        NSString* line=[NSString stringWithFormat:@"%@ | %@%@",row[@"status"],row[@"source"],row[@"reason"]?[NSString stringWithFormat:@" — %@",row[@"reason"]]:@""];
                        double percent=items.empty()?100:100.*done/items.size();NSString* stat=[NSString stringWithFormat:@"%u / %zu — %u ready, %u skipped",done,items.size(),ok,failed];
                        // Log all failures and periodic successes, not thousands of UI messages.
                        BOOL show=row[@"reason"]!=nil||done<=10||done%100==0;
                        dispatch_async(dispatch_get_main_queue(),^{progress.doubleValue=percent;status.stringValue=stat;if(show)[self append:line];});
                    }
                }
                if(writing){
                    auto report=@{@"source_root":ns(fs::canonical(root).string()),@"destination_root":ns(fs::canonical(dest).string()),@"cancelled":@(cancelled.load()),@"recordings":rows};
                    NSError* error=nil;NSData* json=[NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingPrettyPrinted error:&error];
                    if(!json)throw std::runtime_error("Could not serialize report.");
                    auto name=[NSString stringWithFormat:@"Studio Sample Conversion %@.json",NSUUID.UUID.UUIDString];
                    reportPath=[ns(fs::canonical(dest).string()) stringByAppendingPathComponent:name];
                    if(![json writeToFile:reportPath options:NSDataWritingWithoutOverwriting error:&error]){reportPath=nil;throw std::runtime_error("Could not save conversion report.");}
                }
            }catch(const std::exception& e){fatal=e.what();}
            NSString* summary=[NSString stringWithFormat:@"%@ — %u processed, %u %@ (%u reused), %u skipped.",cancelled.load()?@"Cancelled":fatal.empty()?@"Finished":@"Stopped",done,ok,writing?@"converted/ready":@"candidates",reused,failed];
            NSString* errorText=ns(fatal);NSString* report=reportPath;
            dispatch_async(dispatch_get_main_queue(),^{
                if(!writing&&!cancelled.load()&&errorText.length==0){auditionCandidates=candidates;auditionIndex=0;}
                busy=NO;status.stringValue=summary;[self append:summary];
                if(errorText.length)[self append:errorText];
                if(report)[self append:[@"Report: " stringByAppendingString:report]];
                if(!writing&&!auditionCandidates.empty())[self append:@"Click Audition Sample to hear a candidate; click Audition Next Sample to compare others."];
                [self refresh];
            });
        }
    });
}
@end
int main(int argc,const char* argv[]){
    (void)argc;(void)argv;
    @autoreleasepool{
        auto app=[NSApplication sharedApplication];[app setActivationPolicy:NSApplicationActivationPolicyRegular];
        auto delegate=[[ConverterApp alloc]init];app.delegate=delegate;
        auto menu=[[NSMenu alloc]init];auto item=[[NSMenuItem alloc]init];[menu addItem:item];auto sub=[[NSMenu alloc]init];
        [sub addItemWithTitle:@"Quit Studio Sample Converter" action:@selector(terminate:) keyEquivalent:@"q"];item.submenu=sub;app.mainMenu=menu;
        [app run];
    }
    return 0;
}
