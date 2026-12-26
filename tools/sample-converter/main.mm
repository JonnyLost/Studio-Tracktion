// SPDX-License-Identifier: GPL-3.0-or-later
#import <Cocoa/Cocoa.h>
#import <CommonCrypto/CommonDigest.h>
#include "RecoveryInventory.h"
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
static std::string field(id row, NSString* key){
    id value=[row isKindOfClass:NSDictionary.class]?row[key]:nil;
    return [value isKindOfClass:NSString.class]?std::string([value UTF8String]):std::string{};
}
static unsigned integer(id row,NSString* key){
    id value=row[key];
    if(![value isKindOfClass:NSNumber.class] || [value unsignedLongLongValue]>UINT32_MAX
       || [value doubleValue]!=[value unsignedIntValue])
        throw std::runtime_error("Invalid conversion report PCM dimensions.");
    return [value unsignedIntValue];
}
static Receipt receipt(id row,bool dimensions){
    Receipt r{field(row,@"source"),field(row,@"output"),field(row,@"source_sha256"),field(row,@"wav_sha256"),field(row,@"approval_evidence"),{}};
    if(dimensions){
        r.pcm={integer(row,@"bits"),integer(row,@"channels"),integer(row,@"rate"),0,integer(row,@"frames"),field(row,@"byte_order")=="big"};
        if(r.provenance.empty())r.provenance=field(row,@"interpretation");
    }
    return r;
}
static void writeReport(NSDictionary* report,const fs::path& dest,NSString* label){
    auto data=[NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingPrettyPrinted error:nullptr];
    auto name=[NSString stringWithFormat:@"Studio Sample %@ %@.json",label,NSUUID.UUID.UUIDString];
    const auto file=ns((dest/path(name)).string());
    if(!data||![data writeToFile:file options:NSDataWritingWithoutOverwriting error:nullptr])
        throw std::runtime_error("Could not save report.");
}
@interface ConverterApp : NSObject<NSApplicationDelegate,NSWindowDelegate> {
    NSWindow* window;
    NSTextField *source,*destination,*status,*familyFilter;
    NSTextView* logView;
    NSProgressIndicator* progress;
    NSPopUpButton *bits,*channels,*rates,*order,*formatGroup,*profileMenu;
    NSButton *raw,*autoFormat,*approveGroup,*chooseSource,*chooseDest,*scan,*audition,*convertButton,*cancelButton,*verifyButton,*worldBatchButton;
    NSSound* sound;
    std::unique_ptr<TempDirectory> preview;
    std::atomic<bool> cancelled;
    BOOL busy, auditioned;
    std::vector<fs::path> auditionCandidates;
    std::map<std::string,std::vector<fs::path>> groups;
    std::set<std::string> approvals;
    std::string lastAuditionGroup, auditionedFamily;
    BOOL analyzed;
    std::shared_ptr<const RecoveryInventory> previousRecovery;
    std::size_t auditionIndex;
}
@end
@implementation ConverterApp
-(void)applicationDidFinishLaunching:(NSNotification*)n {
    (void)n;
    auditionIndex=0;
    window=[[NSWindow alloc]initWithContentRect:NSMakeRect(0,0,850,700) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    window.title=@"Studio Sample Converter — WORLD1.1";
    window.delegate=self;window.minSize=NSMakeSize(690,640);
    NSStackView* stack=[[NSStackView alloc]init];stack.orientation=NSUserInterfaceLayoutOrientationVertical;stack.alignment=NSLayoutAttributeLeading;stack.spacing=9;stack.translatesAutoresizingMaskIntoConstraints=NO;
    [window.contentView addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[[stack.leadingAnchor constraintEqualToAnchor:window.contentView.leadingAnchor constant:20],[stack.trailingAnchor constraintEqualToAnchor:window.contentView.trailingAnchor constant:-20],[stack.topAnchor constraintEqualToAnchor:window.contentView.topAnchor constant:20],[stack.bottomAnchor constraintEqualToAnchor:window.contentView.bottomAnchor constant:-20]]];
    auto title=label(@"Studio Sample Converter");title.font=[NSFont boldSystemFontOfSize:25];[stack addArrangedSubview:title];
    auto subtitle=label(@"Analyze, convert, and verify local recordings. Confirm layouts by family. Previously verified reports can be consolidated without reconversion.");[stack addArrangedSubview:subtitle];[subtitle.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    source=label(@"No source selected");source.lineBreakMode=NSLineBreakByTruncatingMiddle;
    destination=label(@"No destination selected");destination.lineBreakMode=NSLineBreakByTruncatingMiddle;
    chooseSource=button(@"Choose Source…",self,@selector(selectSource:));chooseDest=button(@"Choose Destination…",self,@selector(selectDest:));
    for(NSArray* pair in @[@[chooseSource,source],@[chooseDest,destination]]){
        auto row=[NSStackView stackViewWithViews:pair];row.orientation=NSUserInterfaceLayoutOrientationHorizontal;[stack addArrangedSubview:row];[row.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
        [pair[0] setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    }
    profileMenu=[[NSPopUpButton alloc]init];
    for(const auto& profile:profiles)[profileMenu addItemWithTitle:ns(profile.name)];
    profileMenu.target=self;profileMenu.action=@selector(profileChanged:);
    familyFilter=[NSTextField textFieldWithString:@""];
    familyFilter.placeholderString=@"Raw filename suffix, e.g. 0001102c";
    familyFilter.target=self;familyFilter.action=@selector(layoutChanged:);
    [stack addArrangedSubview:[NSStackView stackViewWithViews:@[profileMenu,familyFilter]]];
    raw=[NSButton checkboxWithTitle:@"Include headerless PCM with explicitly approved layout" target:self action:@selector(layoutChanged:)];[stack addArrangedSubview:raw];
    raw.state=NSControlStateValueOn;
    autoFormat=[NSButton checkboxWithTitle:@"Automatic Garritan format selection (proposed from filename)" target:self action:@selector(layoutChanged:)];autoFormat.state=NSControlStateValueOn;[stack addArrangedSubview:autoFormat];
    bits=[[NSPopUpButton alloc]init];[bits addItemsWithTitles:@[@"16-bit",@"24-bit"]];
    channels=[[NSPopUpButton alloc]init];[channels addItemsWithTitles:@[@"Stereo",@"Mono"]];
    rates=[[NSPopUpButton alloc]init];[rates addItemsWithTitles:@[@"44100 Hz",@"48000 Hz",@"22050 Hz",@"96000 Hz"]];
    order=[[NSPopUpButton alloc]init];[order addItemsWithTitles:@[@"Little endian",@"Big endian"]];
    for(NSPopUpButton* b in @[bits,channels,rates,order]){b.target=self;b.action=@selector(layoutChanged:);}
    auto format=[NSStackView stackViewWithViews:@[bits,channels,rates,order]];format.orientation=NSUserInterfaceLayoutOrientationHorizontal;[stack addArrangedSubview:format];
    auto note=label(@"Automatic: analyze, audition and approve each detected format. Manual: select a consistent recording family. SFZ bounds are checked where available; filename and signal screening alone do not prove format.");note.textColor=NSColor.secondaryLabelColor;[stack addArrangedSubview:note];[note.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    scan=button(@"Analyze",self,@selector(analyze:));audition=button(@"Audition Sample",self,@selector(audition:));
    convertButton=button(@"Convert",self,@selector(convert:));cancelButton=button(@"Cancel",self,@selector(cancel:));
    formatGroup=[[NSPopUpButton alloc]init];formatGroup.target=self;formatGroup.action=@selector(groupChanged:);
    [formatGroup addItemWithTitle:@"Analyze to find formats"];
    approveGroup=button(@"Approve Format",self,@selector(approveFormat:));
    auto review=[NSStackView stackViewWithViews:@[formatGroup,approveGroup]];review.orientation=NSUserInterfaceLayoutOrientationHorizontal;[stack addArrangedSubview:review];
    verifyButton=button(@"Verify Conversion Report…",self,@selector(verifyReport:));
    auto actions=[NSStackView stackViewWithViews:@[scan,audition,convertButton,verifyButton,cancelButton]];actions.orientation=NSUserInterfaceLayoutOrientationHorizontal;[stack addArrangedSubview:actions];
    worldBatchButton=button(@"Convert World Percussion Exceptions…",self,@selector(worldBatch:));
    auto recoveryActions=[NSStackView stackViewWithViews:@[
        button(@"Consolidate Reports…",self,@selector(consolidate:)),
        button(@"Review One Recording…",self,@selector(reviewOne:)),worldBatchButton]];
    recoveryActions.orientation=NSUserInterfaceLayoutOrientationHorizontal;
    [stack addArrangedSubview:recoveryActions];
    progress=[[NSProgressIndicator alloc]init];progress.indeterminate=NO;progress.minValue=0;progress.maxValue=100;[stack addArrangedSubview:progress];[progress.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    status=label(@"Choose source and destination folders.");[stack addArrangedSubview:status];[status.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    auto scroll=[[NSScrollView alloc]init];scroll.hasVerticalScroller=YES;scroll.borderType=NSBezelBorder;
    logView=[[NSTextView alloc]init];logView.editable=NO;logView.textColor=NSColor.textColor;logView.backgroundColor=NSColor.textBackgroundColor;logView.drawsBackground=YES;logView.font=[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];logView.autoresizingMask=NSViewWidthSizable;scroll.documentView=logView;[stack addArrangedSubview:scroll];[scroll.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;[scroll.heightAnchor constraintGreaterThanOrEqualToConstant:120].active=YES;
    [self refresh];[window center];[window makeKeyAndOrderFront:nil];[NSApp activateIgnoringOtherApps:YES];
}
-(BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender{(void)sender;return YES;}
-(BOOL)windowShouldClose:(NSWindow*)sender{(void)sender;if(busy){cancelled.store(true);status.stringValue=@"Cancelling; close after the current file finishes.";return NO;}return YES;}
-(BOOL)automatic {return profiles[(std::size_t)profileMenu.indexOfSelectedItem].gpo4Proposals&&raw.state==NSControlStateValueOn&&autoFormat.state==NSControlStateValueOn;}
-(std::string)selectedGroup{
    const auto value=formatGroup.selectedItem.representedObject;
    if(![value isKindOfClass:NSString.class])return {};
    return std::string([(NSString*)value UTF8String]);
}
-(void)updateGroups{
    const auto previous=[self selectedGroup];
    const auto profile=profiles[(std::size_t)profileMenu.indexOfSelectedItem];
    [formatGroup removeAllItems];
    for(const auto& [key,files]:groups){
        if(files.empty())continue;
        const auto pcm=proposedLayout(files.front(),profile);

        auto prior=[NSUserDefaults.standardUserDefaults dictionaryForKey:ns(std::string("format.")+profile.id+"."+key)];
        auto title=[NSString stringWithFormat:@"%@ — %zu recordings%@",ns(key+(pcm?" · "+layoutName(*pcm):" · needs manual layout")),files.size(),
            approvals.count(key)?@" (approved this run)":prior?@" (prior audition on record)":@""];

        [formatGroup addItemWithTitle:title];
        formatGroup.lastItem.representedObject=ns(key);
        if(key==previous)[formatGroup selectItem:formatGroup.lastItem];
    }
    if(formatGroup.numberOfItems==0)[formatGroup addItemWithTitle:@"Analyze to find formats"];
}
-(void)groupChanged:(id)sender{
    (void)sender;[sound stop];sound=nil;preview.reset();
    lastAuditionGroup.clear();auditionIndex=0;
    [self refresh];
}
-(void)approveFormat:(id)sender{
    (void)sender;const auto key=[self selectedGroup];
    if(key.empty()||key!=lastAuditionGroup||!groups.count(key))return;
    auto a=[[NSAlert alloc]init];a.messageText=@"Approve this recording format?";
    a.informativeText=@"Confirm that you listened and the pitch, speed and sound are correct. This approves the proposed format for this filename group in the current analysis, not a proof of every recording's encoding.";
    [a addButtonWithTitle:@"Approve Format"];[a addButtonWithTitle:@"Cancel"];
    if([a runModal]!=NSAlertFirstButtonReturn)return;
    const auto profile=profiles[(std::size_t)profileMenu.indexOfSelectedItem];
    const auto layout=proposedLayout(groups.at(key).front(),profile);
    if(!layout)return;
    const auto evidence=@{@"layout":ns(layoutName(*layout)),@"approved_at":NSDate.date.description,
        @"evidence":@"Operator confirmed an audition in this profile and filename family."};
    [NSUserDefaults.standardUserDefaults setObject:evidence forKey:ns(std::string("format.")+profile.id+"."+key)];
    approvals.insert(key);[self updateGroups];
    [self append:[NSString stringWithFormat:@"Approved: %@ (%zu candidates)",ns(key),groups.at(key).size()]];
    for(NSMenuItem* item in formatGroup.itemArray){
        auto v=item.representedObject;
        if([v isKindOfClass:NSString.class]&&!approvals.count(std::string([(NSString*)v UTF8String]))){
            [formatGroup selectItem:item];[self groupChanged:nil];break;
        }
    }
    [self refresh];
}
-(void)refresh {
    BOOL ready=[source.stringValue hasPrefix:@"/"]&&[destination.stringValue hasPrefix:@"/"];
    chooseSource.enabled=chooseDest.enabled=raw.enabled=!busy;
    const BOOL automatic=[self automatic];
    profileMenu.enabled=!busy;
    familyFilter.enabled=!busy&&!automatic&&raw.state==NSControlStateValueOn;
    verifyButton.enabled=!busy&&ready;
    worldBatchButton.enabled=!busy&&ready&&std::string_view(profiles[(std::size_t)profileMenu.indexOfSelectedItem].id)=="WORLD";
    autoFormat.enabled=!busy&&profiles[(std::size_t)profileMenu.indexOfSelectedItem].gpo4Proposals&&raw.state==NSControlStateValueOn;
    for(NSPopUpButton* b in @[bits,channels,rates,order])b.enabled=!busy&&raw.state==NSControlStateValueOn;
    formatGroup.enabled=!busy&&automatic&&!groups.empty();
    const auto key=[self selectedGroup];
    approveGroup.enabled=!busy&&automatic&&!key.empty()&&key==lastAuditionGroup&&!approvals.count(key);
    scan.enabled=!busy&&ready;
    audition.enabled=!busy&&raw.state==NSControlStateValueOn&&(automatic?groups.count(key)!=0:!auditionCandidates.empty());
    audition.title=(automatic?!lastAuditionGroup.empty():auditioned)?@"Audition Next Sample":@"Audition Sample";
    audition.toolTip=@"Play the next eligible raw recording from Analyze. No file picker needed.";
    convertButton.title=automatic?@"Convert All":@"Convert";
    convertButton.enabled=!busy&&ready&&(raw.state!=NSControlStateValueOn||(automatic?(analyzed&&(groups.empty()||!approvals.empty())):auditioned));
    cancelButton.enabled=busy;
}
-(void)layoutChanged:(id)sender{(void)sender;auditioned=NO;analyzed=NO;auditionCandidates.clear();groups.clear();approvals.clear();lastAuditionGroup.clear();auditionIndex=0;[sound stop];sound=nil;preview.reset();[self updateGroups];[self refresh];}
-(void)profileChanged:(id)sender{previousRecovery.reset();[self layoutChanged:sender];}
-(void)choose:(NSTextField*)field{
    auto p=[NSOpenPanel openPanel];p.canChooseDirectories=YES;p.canChooseFiles=NO;p.allowsMultipleSelection=NO;p.canCreateDirectories=field==destination;
    if([p runModal]==NSModalResponseOK){field.stringValue=p.URL.path;previousRecovery.reset();[self layoutChanged:nil];}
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
    lastAuditionGroup.clear();
    const auto key=[self selectedGroup];
    const BOOL automatic=[self automatic];
    const auto found=groups.find(key);
    if(automatic&&found==groups.end()){status.stringValue=@"Select a detected format first.";[self refresh];return;}
    const auto& files=automatic?found->second:auditionCandidates;
    if(files.empty()){status.stringValue=@"Analyze the source folder first.";[self refresh];return;}
    try{
        const auto candidate=files[auditionIndex%files.size()];
        auditionIndex=(auditionIndex+1)%files.size();
        auto f=fs::canonical(candidate),root=fs::canonical(path(source.stringValue));
        if(!within(root,f))throw std::runtime_error("Choose a recording inside the selected source folder.");
        const auto family=familyKey(familyFilter.stringValue.UTF8String);
        if(!automatic&&!family.empty()&&garritanSuffix(f)!=family)
            throw std::runtime_error("Analyze the selected filename family before auditioning.");
        if(!automatic&&requiresRawFamily(profiles[(std::size_t)profileMenu.indexOfSelectedItem])&&(family.empty()||garritanSuffix(f)!=family))
            throw std::runtime_error("Select and analyze one raw filename family.");
        auto pcm=automatic?proposedLayout(f,profiles[(std::size_t)profileMenu.indexOfSelectedItem]):std::optional<Pcm>([self layout]);std::atomic<bool> stop{false};const auto fmt=studio::sampleconverter::analyze(f,pcm,stop);
        if(!fmt.raw)throw std::runtime_error("This is already a WAV container. Select a headerless .audio recording.");
        preview=std::make_unique<TempDirectory>(fs::canonical(path(NSTemporaryDirectory())));
        auto output=preview->path/"preview.wav";
        std::ifstream in(f,std::ios::binary);std::ofstream out(output,std::ios::binary);
        recovery::convert(in,out,fs::file_size(f),fmt.pcm,stop);out.close();
        sound=[[NSSound alloc]initWithContentsOfFile:ns(output.string()) byReference:YES];
        if(!sound||![sound play])throw std::runtime_error("Preview playback failed.");
        auditionedFamily=family;auditioned=YES;if(automatic)lastAuditionGroup=key;status.stringValue=[NSString stringWithFormat:@"Playing %@ — listen before approving conversion.",ns(f.filename().string())];
        [self append:[NSString stringWithFormat:@"Audition: %@ — %u-bit, %u channels, %u Hz; screening %.3f",ns(f.filename().string()),fmt.pcm.bits,fmt.pcm.channels,fmt.pcm.rate,fmt.score]];
    }catch(const std::exception& e){[self error:ns(e.what())];}
    [self refresh];
}
-(void)analyze:(id)sender{(void)sender;[self run:NO];}
-(void)convert:(id)sender{
    (void)sender;
    if([self automatic]){
        if(!analyzed||(!groups.empty()&&approvals.empty()))return;
        auto a=[[NSAlert alloc]init];a.messageText=@"Convert all approved formats?";
        a.informativeText=@"Only analyzed, approved raw recording candidates and valid WAV containers will be converted. Unrecognized, inconclusive or out-of-bounds recordings are skipped. Originals are untouched.";
        [a addButtonWithTitle:@"Convert All"];[a addButtonWithTitle:@"Cancel"];if([a runModal]!=NSAlertFirstButtonReturn)return;
    }else if(raw.state==NSControlStateValueOn){
        if(!auditioned||auditionedFamily!=familyKey(familyFilter.stringValue.UTF8String))return;
        auto a=[[NSAlert alloc]init];a.messageText=@"Approve raw PCM layout for this source folder?";
        a.informativeText=@"Confirm that you listened to the audition and verified the layout for this recording family. Different bit depths, rates or channel layouts can sound wrong even if signal screening passes. Select only a consistent family. Originals remain untouched.";
        [a addButtonWithTitle:@"Approve & Convert"];[a addButtonWithTitle:@"Cancel"];if([a runModal]!=NSAlertFirstButtonReturn)return;
    }
    [self run:YES];
}
-(void)consolidate:(id)sender{
    (void)sender;
    if(busy||![destination.stringValue hasPrefix:@"/"])return;
    auto picker=[NSOpenPanel openPanel];picker.allowsMultipleSelection=YES;
    if([picker runModal]!=NSModalResponseOK)return;
    NSArray<NSURL*>* urls=picker.URLs;
    const auto dest=path(destination.stringValue);
    const auto profile=profiles[(std::size_t)profileMenu.indexOfSelectedItem];
    busy=YES;cancelled.store(false);[self refresh];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
      @autoreleasepool {
        auto gathered=std::make_shared<RecoveryInventory>();
        NSString* message=nil;
        try{
            auto conversions=[NSMutableDictionary dictionary];
            auto checks=[NSMutableArray array];
            auto fingerprints=[NSMutableArray array];
            std::set<std::string> seen;
            for(NSURL* url in urls){
                if(cancelled.load())throw std::runtime_error("Cancelled.");
                const auto file=path(url.path);
                if(!fs::is_regular_file(file)||fs::file_size(file)>32*1024*1024)
                    throw std::runtime_error("Missing or oversized report.");
                NSData* data=[NSData dataWithContentsOfURL:url];
                if(!data)throw std::runtime_error("Could not read report.");
                unsigned char sum[CC_SHA256_DIGEST_LENGTH];
                CC_SHA256(data.bytes,(CC_LONG)data.length,sum);
                std::ostringstream hex;
                hex<<std::hex<<std::setfill('0');for(unsigned c:sum)hex<<std::setw(2)<<c;
                const auto hash=hex.str();
                if(!seen.insert(hash).second)throw std::runtime_error("The same report was selected twice.");
                id dataObject=[NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr];
                if(![dataObject isKindOfClass:NSDictionary.class]||![dataObject[@"recordings"] isKindOfClass:NSArray.class])
                    throw std::runtime_error("Invalid recovery report.");
                const auto kind=field(dataObject,@"operation");
                if(kind=="convert"){
                    if(field(dataObject,@"library_profile")!=profile.id)
                        throw std::runtime_error("Conversion report belongs to a different library profile.");
                    conversions[ns(hash)]=dataObject;
                }else if(kind=="verify")[checks addObject:dataObject];
                else throw std::runtime_error("Select conversion and verification reports.");
                [fingerprints addObject:@{@"sha256":ns(hash),@"operation":ns(kind)}];
            }
            if(!conversions.count)throw std::runtime_error("Select the original conversion reports.");
            std::map<std::string,Receipt> conversionsByPath;
            for(NSString* hash in conversions){
                id report=conversions[hash];
                auto rows=[NSMutableDictionary dictionary];
                const auto filter=familyKey(field(report,@"raw_family_filter"));
                for(id row in report[@"recordings"]){
                    const auto name=field(row,@"source");
                    const auto key=recordingKey(name);
                    if(rows[ns(key)])throw std::runtime_error("Duplicate source path in conversion report.");
                    rows[ns(key)]=row;
                    gathered->discover(name);
                    const auto state=field(row,@"status");
                    if(state=="converted"||state=="reused"){
                        const auto item=receipt(row,true);
                        checkReceipt(item);
                        const auto [existing,added]=conversionsByPath.emplace(key,item);
                        if(!added&&(existing->second.sourceHash!=item.sourceHash
                           ||existing->second.wavHash!=item.wavHash||existing->second.output!=item.output
                           ||!samePcm(existing->second.pcm,item.pcm)))gathered->conflicts.insert(key);
                    }
                    if(state=="skipped"&&(filter.empty()||garritanSuffix(name)==filter))
                        gathered->failures[key]=field(row,@"reason");
                }
                for(id verification in checks){
                    if(field(verification,@"conversion_report_sha256")!=std::string(hash.UTF8String))continue;
                    std::set<std::string> verifiedPaths;
                    for(id row in verification[@"recordings"]){
                        if(cancelled.load())throw std::runtime_error("Cancelled.");
                        if(field(row,@"status")!="verified")continue;
                        const auto key=recordingKey(field(row,@"source"));
                        if(!verifiedPaths.insert(key).second)throw std::runtime_error("Duplicate verified source path.");
                        id sourceRow=rows[ns(key)];
                        const auto state=field(sourceRow,@"status");
                        if(state!="converted"&&state!="reused")throw std::runtime_error("Verification lacks a converted source row.");
                        auto r=receipt(sourceRow,true);
                        r.provenance+=" | conversion report "+std::string(hash.UTF8String);
                        gathered->accept(r,receipt(row,false));
                    }
                    if(verifiedPaths.size()!=integer(verification,@"verified"))
                        throw std::runtime_error("Verification count differs from its rows.");
                }
            }
            for(id check in checks){
                const auto fingerprint=field(check,@"conversion_report_sha256");
                if(!validSha(fingerprint)||!conversions[ns(fingerprint)])
                    throw std::runtime_error("No selected conversion report matches the verification fingerprint.");
            }
            auto samples=[NSMutableArray array], bodies=[NSMutableArray array];
            auto rows=[NSMutableArray array];
            unsigned ready=0;
            for(const auto& [key,name]:gathered->discovered){
                const auto found=gathered->verified.find(key);
                const bool conflict=gathered->conflicts.count(key);
                auto row=[NSMutableDictionary dictionary];row[@"source"]=ns(name);
                if(found==gathered->verified.end()||conflict){
                    row[@"status"]=@"skipped";
                    row[@"reason"]=conflict?@"Conflicting path or checksum":gathered->failures.count(key)
                        ?ns(gathered->failures.at(key)):@"No matching local verification receipt";
                }else{
                    const auto& r=found->second;
                    [row addEntriesFromDictionary:@{@"output":ns(r.output),@"source_sha256":ns(r.sourceHash),
                        @"wav_sha256":ns(r.wavHash),@"bits":@(r.pcm.bits),@"channels":@(r.pcm.channels),
                        @"rate":@(r.pcm.rate),@"frames":@(r.pcm.frames),@"byte_order":r.pcm.bigEndian?@"big":@"little",
                        @"status":@"reused",@"verification_status":@"documented local verification",
                        @"approval_evidence":ns(r.provenance)}];
                    ++ready;
                }
                [rows addObject:row];
                if(lower(fs::path(name).extension().string())==".pwav")[bodies addObject:row];else [samples addObject:row];
            }
            writeReport(@{@"operation":@"convert",@"report_type":@"consolidated recovery",
                @"cancelled":@NO,@"library_profile":ns(profile.id),@"discovered":@(rows.count),
                @"recordings":rows,@"sample_count":@(samples.count),@"impulse_responses":bodies,
                @"documented_verified":@(ready),@"report_fingerprints":fingerprints,
                @"duplicate_receipts":@(gathered->duplicateReceipts),@"conflicts":@(gathered->conflicts.size())},
                fs::canonical(dest),@"Consolidated Recovery");
            message=[NSString stringWithFormat:@"%u documented verified, %zu unresolved or conflicting. Consolidated Recovery JSON saved.",ready,gathered->discovered.size()-ready];
        }catch(const std::exception& e){
            gathered.reset();
            message=ns(e.what());
        }
        const std::shared_ptr<const RecoveryInventory> result=gathered;
        dispatch_async(dispatch_get_main_queue(), ^{if(result)previousRecovery=result;busy=NO;[self append:message];[self refresh];});
      }
    });
}
-(void)worldBatch:(id)sender{
    (void)sender;
    if(busy||std::string_view(profiles[(std::size_t)profileMenu.indexOfSelectedItem].id)!="WORLD")return;
    auto confirm=[[NSAlert alloc]init];confirm.messageText=@"Approve the 27 World percussion exceptions?";
    confirm.informativeText=@"Convert only the named stereo percussion recordings at 16-bit, 44100 Hz, little endian. Low signal-continuity scores will not block these files. Structural checks and checksums remain mandatory. Individual listening is deferred; 207 TbtnBowl is excluded. Existing files will never be overwritten.";
    [confirm addButtonWithTitle:@"Approve Batch and Convert"];[confirm addButtonWithTitle:@"Cancel"];
    if([confirm runModal]!=NSAlertFirstButtonReturn)return;
    const auto sourcePath=path(source.stringValue),destinationPath=path(destination.stringValue);
    busy=YES;cancelled.store(false);[self refresh];status.stringValue=@"Converting World percussion exceptions…";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
      @autoreleasepool {
        NSString* message=nil;
        try{
            checkRoots(sourcePath,destinationPath);
            const auto root=fs::canonical(sourcePath),dest=fs::canonical(destinationPath);
            const auto items=inventory(root,dest,cancelled,profiles[6]);
            std::map<std::string,Item> indexed;
            for(const auto& item:items)if(isWorldException(item.relative))indexed.emplace(lower(item.relative.generic_string()),item);
            const auto bounds=loopEvidence(root,items,cancelled);
            auto rows=[NSMutableArray array];unsigned passed=0,failed=0;
            for(const auto* stem:worldPercussionExceptions){
                if(cancelled.load())break;
                const auto rel=worldExceptionPath(stem);
                auto output=rel;output.replace_extension(".wav");
                auto row=[NSMutableDictionary dictionary];row[@"source"]=ns(rel.generic_string());row[@"output"]=ns(output.generic_string());
                try{
                    const auto it=indexed.find(lower(rel.generic_string()));
                    if(it==indexed.end())throw std::runtime_error("Recording not found.");
                    const auto& item=it->second;
                    const auto r=convertWorldException(item,sha,cancelled,bounds.required(item.source));
                    verifyHashes(root,dest,item.relative.generic_string(),item.output.lexically_relative(dest).generic_string(),r.sourceHash,r.outputHash,sha);
                    row[@"source"]=ns(item.relative.generic_string());
                    row[@"output"]=ns(item.output.lexically_relative(dest).generic_string());
                    row[@"status"]=r.reused?@"reused":@"converted";
                    row[@"bits"]=@(r.format.pcm.bits);row[@"channels"]=@(r.format.pcm.channels);
                    row[@"rate"]=@(r.format.pcm.rate);row[@"frames"]=@(r.format.pcm.frames);row[@"byte_order"]=@"little";
                    row[@"signal_score"]=@(r.format.score);row[@"source_sha256"]=ns(r.sourceHash);row[@"wav_sha256"]=ns(r.outputHash);
                    row[@"approval_scope"]=@"World percussion exception batch";row[@"approval_evidence"]=ns(worldBatchEvidence);++passed;
                }catch(const std::exception& e){row[@"status"]=@"skipped";row[@"reason"]=ns(e.what());++failed;}
                [rows addObject:row];
                NSString* line=[NSString stringWithFormat:@"%@ | %@%@",row[@"status"],row[@"source"],row[@"reason"]?[NSString stringWithFormat:@" — %@",row[@"reason"]]:@""];
                double percent=100.*rows.count/worldPercussionExceptions.size();
                dispatch_async(dispatch_get_main_queue(),^{progress.doubleValue=percent;[self append:line];});
            }
            writeReport(@{@"operation":@"convert",@"report_type":@"World percussion exception batch",@"library_profile":@"WORLD",
                @"source_root":ns(root.string()),@"destination_root":ns(dest.string()),@"cancelled":@(cancelled.load()),
                @"discovered":@(worldPercussionExceptions.size()),@"recordings":rows},dest,@"Conversion");
            message=[NSString stringWithFormat:@"%u checksum-verified, %u skipped. New conversion JSON saved in World Converted; verify it using Verify Conversion Report.",passed,failed];
        }catch(const std::exception& e){message=ns(e.what());}
        dispatch_async(dispatch_get_main_queue(),^{busy=NO;status.stringValue=@"World percussion batch finished";[self append:message];[self refresh];});
      }
    });
}
-(void)reviewOne:(id)sender{
    (void)sender;
    if(busy||![source.stringValue hasPrefix:@"/"]||![destination.stringValue hasPrefix:@"/"])return;
    try{
        const auto root=fs::canonical(path(source.stringValue)),dest=fs::canonical(path(destination.stringValue));
        checkRoots(root,dest);
        auto picker=[NSOpenPanel openPanel];picker.directoryURL=[NSURL fileURLWithPath:source.stringValue];
        if([picker runModal]!=NSModalResponseOK)return;
        const auto file=normalized(path(picker.URL.path));
        checkNoLinks(file);
        if(!within(root,file)||lower(file.extension().string())!=".audio")
            throw std::runtime_error("Choose one original .audio recording inside the selected source root.");
        const auto layout=[self layout];
        std::atomic<bool> stop{false};
        const auto digest=sha(file);
        const auto format=analyze(file,layout,stop,true);
        if(!format.raw)throw std::runtime_error("This recording has a WAV header. Use ordinary conversion.");
        const auto relative=file.lexically_relative(root);
        auto output=relative;output.replace_extension(".wav");
        const Item item{file,relative,dest/output};
        [sound stop];sound=nil;
        preview=std::make_unique<TempDirectory>(fs::canonical(path(NSTemporaryDirectory())));
        const auto wave=preview->path/"review.wav";
        {
            std::ifstream from(file,std::ios::binary);std::ofstream to(wave,std::ios::binary);
            recovery::convert(from,to,fs::file_size(file),format.pcm,stop);
            to.close();if(!to)throw std::runtime_error("Could not write audition WAV.");
        }
        sound=[[NSSound alloc]initWithContentsOfFile:ns(wave.string()) byReference:YES];
        if(!sound||![sound play])throw std::runtime_error("Could not play the review recording.");
        auto dialog=[[NSAlert alloc]init];dialog.messageText=@"Review this recording only";
        dialog.informativeText=[NSString stringWithFormat:@"%@ · %@ · %llu frames · score %.3f. Verify encoding, speed and sound independently. Record your evidence below.",
            ns(relative.generic_string()),ns(layoutName(format.pcm)),(unsigned long long)format.pcm.frames,format.score];
        auto evidence=[NSTextField textFieldWithString:@""];
        evidence.frame=NSMakeRect(0,0,420,24);evidence.placeholderString=@"Evidence for the exact layout and this recording";
        dialog.accessoryView=evidence;
        [dialog addButtonWithTitle:@"Approve and Convert This File"];[dialog addButtonWithTitle:@"Cancel"];
        if([dialog runModal]!=NSAlertFirstButtonReturn){[sound stop];return;}
        [sound stop];
        const auto detail=studio::sfz::trim(evidence.stringValue.UTF8String);
        if(detail.empty())throw std::runtime_error("Enter layout verification evidence before approval.");
        const IndividualApproval review{relative,digest,detail,format.pcm};
        const auto bounds=loopEvidence(root,{item},stop);
        const auto result=convertOne(item,layout,sha,stop,bounds.required(file),&review);
        writeReport(@{@"operation":@"convert",@"library_profile":ns(profiles[(std::size_t)profileMenu.indexOfSelectedItem].id),
            @"cancelled":@NO,@"discovered":@1,@"recordings":@[@{@"status":result.reused?@"reused":@"converted",
            @"source":ns(relative.generic_string()),@"output":ns(output.generic_string()),@"bits":@(format.pcm.bits),
            @"channels":@(format.pcm.channels),@"rate":@(format.pcm.rate),@"frames":@(format.pcm.frames),
            @"byte_order":format.pcm.bigEndian?@"big":@"little",@"signal_score":@(format.score),@"source_sha256":ns(result.sourceHash),
            @"wav_sha256":ns(result.outputHash),@"approval_evidence":ns(detail),@"approval_scope":@"individual recording",
            @"approval_time":NSDate.date.description}]},dest,@"Individual Conversion");
        [self append:@"Individual conversion report saved. Verify it using Verify Conversion Report."];
    }catch(const std::exception& e){[self error:ns(e.what())];}
}
-(void)verifyReport:(id)sender{
    (void)sender;
    auto panel=[NSOpenPanel openPanel];panel.canChooseFiles=YES;panel.canChooseDirectories=NO;panel.allowsMultipleSelection=NO;
    if([panel runModal]!=NSModalResponseOK)return;
    NSURL* reportURL=panel.URL;
    const auto root=path(source.stringValue),dest=path(destination.stringValue);
    cancelled.store(false);busy=YES;[self refresh];status.stringValue=@"Verifying recording checksums…";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        @autoreleasepool {
            NSString* message=nil;
            try{
                checkRoots(root,dest);
                auto reportFile=path(reportURL.path);
                if(!fs::is_regular_file(reportFile)||fs::file_size(reportFile)>32*1024*1024)
                    throw std::runtime_error("Missing or oversized conversion report.");
                NSData* reportData=[NSData dataWithContentsOfURL:reportURL];
                if(!reportData)throw std::runtime_error("Could not read conversion report.");
                id document=[NSJSONSerialization JSONObjectWithData:reportData options:0 error:nullptr];
                if(![document isKindOfClass:NSDictionary.class]||![document[@"operation"] isEqual:@"convert"]
                   ||![document[@"recordings"] isKindOfClass:NSArray.class]
                   ||![document[@"cancelled"] isKindOfClass:NSNumber.class]
                   ||(document[@"discovered"]&&![document[@"discovered"] isKindOfClass:NSNumber.class]))
                    throw std::runtime_error("Choose a conversion report.");
                auto rows=[NSMutableArray array];unsigned passed=0,failed=0,outside=0;
                const auto filter=familyKey(field(document,@"raw_family_filter"));
                std::set<std::string> paths;
                for(id entry in document[@"recordings"]){
                    if(cancelled.load())break;
                    auto row=[NSMutableDictionary dictionary];
                    const auto state=field(entry,@"status");
                    const auto name=field(entry,@"source");
                    if(state=="outside_batch"||(state=="skipped"&&!filter.empty()&&garritanSuffix(name)!=filter)){
                        [rows addObject:@{@"source":ns(name),@"status":@"outside_batch"}];
                        ++outside;
                        continue;
                    }
                    try{
                        if(![entry isKindOfClass:NSDictionary.class])throw std::runtime_error("Invalid recording row.");
                        for(NSString* key in @[@"source",@"output",@"source_sha256",@"wav_sha256"])
                            if(![entry[key] isKindOfClass:NSString.class])throw std::runtime_error("No checksums for this recording.");
                        row[@"source"]=entry[@"source"];
                        row[@"output"]=entry[@"output"];
                        if(!paths.insert(lower(std::string([entry[@"source"] UTF8String]))).second)
                            throw std::runtime_error("Duplicate source path.");
                        verifyHashes(root,dest,[entry[@"source"] UTF8String],[entry[@"output"] UTF8String],
                            [entry[@"source_sha256"] UTF8String],[entry[@"wav_sha256"] UTF8String],sha);
                        row[@"source_sha256"]=entry[@"source_sha256"];
                        row[@"wav_sha256"]=entry[@"wav_sha256"];
                        row[@"status"]=@"verified";++passed;
                    }catch(const std::exception& e){row[@"status"]=@"unverified";row[@"reason"]=ns(e.what());++failed;}
                    [rows addObject:row];
                }
                const auto expected=[document[@"recordings"] count];
                const bool complete=!cancelled.load()&&![document[@"cancelled"] boolValue]
                    && failed==0&&passed==expected&&expected>0
                    && (!document[@"discovered"]||[document[@"discovered"] unsignedLongLongValue]==expected);
                auto result=@{@"operation":@"verify",@"complete":@(complete),@"recordings":rows,@"conversion_report_sha256":ns(sha(reportFile)),
                    @"cancelled":@(cancelled.load()),@"expected":@(expected),@"verified":@(passed),@"unverified":@(failed),@"outside_batch":@(outside)};
                auto name=[NSString stringWithFormat:@"Studio Sample Verification %@.json",NSUUID.UUID.UUIDString];
                auto output=[ns(fs::canonical(dest).string()) stringByAppendingPathComponent:name];
                NSData* json=[NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:nullptr];
                if(![json writeToFile:output options:NSDataWritingWithoutOverwriting error:nullptr])throw std::runtime_error("Could not write verification report.");
                message=[NSString stringWithFormat:@"%u verified, %u unverified, %u outside batch. Report: %@",passed,failed,outside,output];
            }catch(const std::exception& e){message=ns(e.what());}
            dispatch_async(dispatch_get_main_queue(), ^{busy=NO;status.stringValue=@"Verification finished";[self append:message];[self refresh];});
        }
    });
}
-(void)cancel:(id)sender{(void)sender;cancelled.store(true);status.stringValue=@"Cancelling…";}
-(void)run:(BOOL)writing{
    [sound stop];sound=nil;preview.reset();
    if(!writing){auditioned=NO;analyzed=NO;auditionCandidates.clear();groups.clear();approvals.clear();lastAuditionGroup.clear();auditionIndex=0;[self updateGroups];}
    busy=YES;cancelled.store(false);progress.doubleValue=0;logView.string=@"";status.stringValue=@"Scanning recordings…";[self refresh];
    const fs::path root=path(source.stringValue),dest=path(destination.stringValue);
    const std::optional<Pcm> layout=raw.state==NSControlStateValueOn?std::optional<Pcm>([self layout]):std::nullopt;
    const bool automatic=[self automatic];
    const auto profile=profiles[(std::size_t)profileMenu.indexOfSelectedItem];
    const auto family=familyKey(familyFilter.stringValue.UTF8String);
    const auto approved=approvals;
    const auto prior=previousRecovery;
    std::set<fs::path> allowed;
    if(automatic&&writing)for(const auto& [key,files]:groups)if(approved.count(key))allowed.insert(files.begin(),files.end());
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        @autoreleasepool{
            unsigned done=0,ok=0,reused=0,failed=0;std::string fatal;NSString* reportPath=nil;
            NSMutableArray* rows=[NSMutableArray array];
            std::vector<fs::path> candidates;
            std::map<std::string,std::vector<fs::path>> detected;
            try{
                const auto items=inventory(root,dest,cancelled,profile);
                const auto bounds=loopEvidence(root,items,cancelled);
                std::map<std::string,unsigned> totals, processed;
                for(const auto& item:items)++totals[garritanSuffix(item.source)];
                unsigned matched=0;
                NSString* evidenceSummary=[NSString stringWithFormat:@"SFZ bounds: %zu unique recordings; %u definitions parsed, %u unresolved.",bounds.minimumFrames.size(),bounds.parsed,bounds.unparsed];
                dispatch_async(dispatch_get_main_queue(),^{[self append:evidenceSummary];});
                for(const auto& item:items){
                    if(cancelled.load())break;
                    @autoreleasepool{
                        auto row=[NSMutableDictionary dictionary];row[@"source"]=ns(item.relative.generic_string());
                        row[@"output"]=ns(item.output.lexically_relative(fs::canonical(dest)).generic_string());
                        const auto key=garritanSuffix(item.source);
                        const auto minimum=bounds.required(item.source);
                        if(minimum){row[@"sfz_minimum_frames"]=@(minimum);++matched;}
                        if(!key.empty())row[@"filename_suffix"]=ns(key);
                        if(lower(item.source.extension().string())==".pwav")row[@"asset_kind"]=@"body impulse response";
                        auto proposed=automatic?proposedLayout(item.source,profile):layout;
                        if(!writing&&automatic&&!key.empty())detected[key].push_back(item.source);
                        if(!automatic&&requiresRawFamily(profile)&&(family.empty()||family!=key))proposed.reset();
                        if(!automatic&&!family.empty()&&family!=key)proposed.reset();
                        if(automatic&&writing&&!allowed.count(item.source))proposed.reset();
                        if(proposed){row[@"proposed_bits"]=@(proposed->bits);row[@"proposed_channels"]=@(proposed->channels);row[@"proposed_rate"]=@(proposed->rate);}
                        try{
                            Format fmt;
                            if(writing){
                                const auto rel=recordingKey(item.relative.generic_string());
                                if(prior&&prior->conflicts.count(rel))throw std::runtime_error("Conflicting prior receipts.");
                                Result r;
                                if(prior&&prior->verified.count(rel)&&fs::exists(item.output))
                                    r=reuseVerified(item,prior->verified.at(rel),sha,cancelled);
                                else r=convertOne(item,proposed,sha,cancelled,minimum);
                                fmt=r.format;
                                row[@"approval_evidence"]=r.reused&&prior&&prior->verified.count(rel)
                                    ?ns(prior->verified.at(rel).provenance):(fmt.raw?@"Operator audition approval":@"PCM WAV header");
                                row[@"source_sha256"]=ns(r.sourceHash);row[@"wav_sha256"]=ns(r.outputHash);row[@"status"]=r.reused?@"reused":@"converted";if(r.reused)++reused;
                            }else{fmt=studio::sampleconverter::analyze(item.source,proposed,cancelled);validateBounds(fmt,minimum);row[@"status"]=fmt.raw?@"candidate; not verified":@"valid WAV";}
                            row[@"bits"]=@(fmt.pcm.bits);row[@"channels"]=@(fmt.pcm.channels);row[@"rate"]=@(fmt.pcm.rate);row[@"frames"]=@(fmt.pcm.frames);
                            row[@"interpretation"]=fmt.raw?(writing?@"user-approved raw PCM":@"raw candidate"):@"WAV header";
                            row[@"byte_order"]=fmt.pcm.bigEndian?@"big":@"little";
                            if(fmt.raw)row[@"signal_score"]=@(fmt.score);
                            if(!writing&&fmt.raw)candidates.push_back(item.source);
                            if(minimum)row[@"sfz_bounds_fit"]=@YES;
                            ++ok;
                        }catch(const std::exception& e){
                            const bool outside=(!automatic&&!family.empty()&&family!=key)
                                ||(automatic&&writing&&!key.empty()&&proposedLayout(item.source,profile)&&!approved.count(key));
                            row[@"status"]=outside?@"outside_batch":@"skipped";
                            row[@"reason"]=outside?@"Outside the selected raw filename family":ns(e.what());
                            if(!outside)++failed;
                        }
                        [rows addObject:row];++done;
                        NSString* line=[NSString stringWithFormat:@"%@ | %@%@",row[@"status"],row[@"source"],row[@"reason"]?[NSString stringWithFormat:@" — %@",row[@"reason"]]:@""];
                        double percent=items.empty()?100:100.*done/items.size();NSString* stat=[NSString stringWithFormat:@"%u / %zu overall · %@ %u / %u · %u ready, %u skipped",done,items.size(),key.empty()?@"Container/other":ns(key),++processed[key],totals[key],ok,failed];
                        // Log all failures and periodic successes, not thousands of UI messages.
                        BOOL show=row[@"reason"]!=nil||done<=10||done%100==0;
                        dispatch_async(dispatch_get_main_queue(),^{progress.doubleValue=percent;status.stringValue=stat;if(show)[self append:line];});
                    }
                }
                {
                    auto bodyRows=[NSMutableArray array];
                    for(NSDictionary* row in rows)if(row[@"asset_kind"])[bodyRows addObject:row];
                    auto report=@{@"impulse_responses":bodyRows,@"library_profile":ns(profile.id),@"raw_family_filter":ns(family),@"discovered":@(items.size()),@"source_root":ns(fs::canonical(root).string()),@"destination_root":ns(fs::canonical(dest).string()),@"cancelled":@(cancelled.load()),@"mode":automatic?@"automatic suffix proposal":@"manual",@"operation":writing?@"convert":@"analyze",@"sfz_definitions_parsed":@(bounds.parsed),@"sfz_definitions_unresolved":@(bounds.unparsed),@"sfz_recordings_matched":@(matched),@"recordings":rows};
                    NSError* error=nil;NSData* json=[NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingPrettyPrinted error:&error];
                    if(!json)throw std::runtime_error("Could not serialize report.");
                    auto name=[NSString stringWithFormat:@"Studio Sample %@ %@.json",writing?@"Conversion":@"Analysis",NSUUID.UUID.UUIDString];
                    reportPath=[ns(fs::canonical(dest).string()) stringByAppendingPathComponent:name];
                    if(![json writeToFile:reportPath options:NSDataWritingWithoutOverwriting error:&error]){reportPath=nil;throw std::runtime_error("Could not save conversion report.");}
                }
            }catch(const std::exception& e){fatal=e.what();}
            NSString* summary=[NSString stringWithFormat:@"%@ — %u processed, %u %@ (%u reused), %u skipped.",cancelled.load()?@"Cancelled":fatal.empty()?@"Finished":@"Stopped",done,ok,writing?@"converted/ready":@"candidates",reused,failed];
            NSString* errorText=ns(fatal);NSString* report=reportPath;
            dispatch_async(dispatch_get_main_queue(),^{
                if(!writing&&!cancelled.load()&&errorText.length==0){auditionCandidates=candidates;groups=detected;auditionIndex=0;analyzed=YES;[self updateGroups];}
                busy=NO;status.stringValue=summary;[self append:summary];
                if(errorText.length)[self append:errorText];
                if(report)[self append:[@"Report: " stringByAppendingString:report]];
                if(!writing&&!auditionCandidates.empty()){
                    if(automatic){for(const auto& [key,files]:groups)if(!files.empty())[self append:[NSString stringWithFormat:@"%@: %zu candidates",ns(key),files.size()]];[self append:@"Select each detected format, audition, then Approve Format. Convert All unlocks after all detected formats are approved."];}
                    else [self append:@"Click Audition Sample to hear a candidate; click Audition Next Sample to compare others."];
                }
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

