// SPDX-License-Identifier: GPL-3.0-or-later
#import <Cocoa/Cocoa.h>
#include "Comparator.h"
using namespace studio::compare;
static NSString* ns(const std::string& s){return [NSString stringWithUTF8String:s.c_str()]?:@"(invalid UTF-8)";}
static fs::path path(NSString* s){return fs::path(s.fileSystemRepresentation);}
static NSDictionary* side(const std::vector<Entry>& a,const std::vector<Entry>& b,const std::vector<Row>& rows){
    NSMutableArray* entries=[NSMutableArray array];NSMutableDictionary* counts=[NSMutableDictionary dictionary];
    for(std::size_t i=0;i<a.size();++i){
        const auto& e=a[i];const auto& row=rows[i];NSString* status=ns(row.status);
        counts[status]=@([counts[status] unsignedLongLongValue]+1);
        NSMutableArray* matches=[NSMutableArray array];bool identicalWav=false;
        for(const auto& m:row.matches){
            const auto& t=b[m.target];const auto& v=m.metrics;
            identicalWav|=m.type=="identical_wav";
            NSMutableDictionary* d=[@{@"path":ns(t.relative.generic_string()),@"type":ns(m.type),@"candidate_basis":ns(m.basis),
                @"frames":@(t.pcm.frames),@"rate":@(t.pcm.rate),@"channels":@(t.pcm.channels),@"bits":@(t.pcm.bits),
                @"peak":@(t.peak),@"rms":@(t.rms),@"dc":@(t.dc)} mutableCopy];
            if(v.comparable){
                d[@"correlation"]=@(v.correlation);d[@"gain_b_over_a"]=@(v.gain);
                d[@"relative_residual_rms"]=@(v.residual);d[@"peak_ratio"]=@(v.peakRatio);d[@"rms_ratio"]=@(v.rmsRatio);
                d[@"compared_frames"]=@(v.comparedFrames);
                if(v.gain!=0)d[@"gain_db"]=@(20*std::log10(std::abs(v.gain)));
                d[@"crest_factor_ratio"]=@(v.crestRatio);
                NSMutableArray* section=[NSMutableArray array];
                for(std::size_t k=0;k<3;++k){
                    if(v.sectionValid[k])[section addObject:@(20*std::log10(v.sectionGain[k]))];
                    else [section addObject:[NSNull null]];
                }
                d[@"early_middle_late_rms_gain_db"]=section;
                if(v.highFrequencyValid)d[@"normalized_first_difference_ratio"]=@(v.highFrequencyRatio);
            }
            [matches addObject:d];
        }
        if(row.status=="exact_audio"){
            NSString* key=identicalWav?@"exact_wav_subset":@"pcm_only_subset";
            counts[key]=@([counts[key] unsignedLongLongValue]+1);
        }
        Fingerprint fp;fp.v=e.fingerprint;
        [entries addObject:@{@"path":ns(e.relative.generic_string()),@"status":status,@"bytes":@(e.bytes),
            @"frames":@(e.pcm.frames),@"rate":@(e.pcm.rate),@"channels":@(e.pcm.channels),@"bits":@(e.pcm.bits),
            @"pcm_index_fingerprint":ns(fp.str()),@"peak":@(e.peak),@"rms":@(e.rms),@"dc":@(e.dc),
            @"error":ns(e.error),@"named_candidate_count":@(row.namedCandidates),
            @"same_shape_candidate_count":@(row.shapeCandidates),@"same_shape_compared":@(row.shapeCompared),
            @"same_shape_limit_reached":@(row.shapeLimit),
            @"wav_header":@{@"container":ns(e.header.container),@"format":ns(e.header.format),@"format_tag":@(e.header.tag),
                @"subformat_guid_bytes":ns(e.header.subformat),@"bits":@(e.header.bits),@"valid_bits":@(e.header.validBits),
                @"channels":@(e.header.channels),@"rate":@(e.header.rate),@"block_align":@(e.header.blockAlign),
                @"data_bytes":@(e.header.dataBytes),@"complete_riff":@(e.header.complete)},@"matches":matches}];
    }
    return @{@"file_count":@(a.size()),@"counts":counts,@"entries":entries};
}
@interface ComparatorApp : NSObject<NSApplicationDelegate,NSWindowDelegate>{
    NSWindow* window;NSTextField *a,*b,*status;NSProgressIndicator* progress;
    NSButton *chooseA,*chooseB,*start,*cancelButton;
    std::atomic<bool> cancelled;BOOL busy;
}
@end
@implementation ComparatorApp
-(void)applicationDidFinishLaunching:(NSNotification*)n{
    (void)n;window=[[NSWindow alloc]initWithContentRect:NSMakeRect(0,0,760,365) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    window.title=@"Studio Library Comparator — GOS2";window.delegate=self;window.minSize=NSMakeSize(620,365);
    auto stack=[[NSStackView alloc]init];stack.orientation=NSUserInterfaceLayoutOrientationVertical;stack.alignment=NSLayoutAttributeLeading;stack.spacing=14;stack.translatesAutoresizingMaskIntoConstraints=NO;
    [window.contentView addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[[stack.leadingAnchor constraintEqualToAnchor:window.contentView.leadingAnchor constant:24],[stack.trailingAnchor constraintEqualToAnchor:window.contentView.trailingAnchor constant:-24],[stack.topAnchor constraintEqualToAnchor:window.contentView.topAnchor constant:24]]];
    auto title=[NSTextField labelWithString:@"Studio Library Comparator"];title.font=[NSFont boldSystemFontOfSize:25];[stack addArrangedSubview:title];
    auto info=[NSTextField wrappingLabelWithString:@"Compare two WAV libraries locally. Exact audio, renamed waveform candidates, processing indicators and WAV header diagnostics. Neither library is modified."];[stack addArrangedSubview:info];[info.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    a=[NSTextField labelWithString:@"No library A selected"];b=[NSTextField labelWithString:@"No library B selected"];
    chooseA=[NSButton buttonWithTitle:@"Choose Library A…" target:self action:@selector(selectA:)];
    chooseB=[NSButton buttonWithTitle:@"Choose Library B…" target:self action:@selector(selectB:)];
    for(NSArray* pair in @[@[chooseA,a],@[chooseB,b]]){
        auto field=(NSTextField*)pair[1];field.lineBreakMode=NSLineBreakByTruncatingMiddle;
        auto row=[NSStackView stackViewWithViews:pair];[stack addArrangedSubview:row];[row.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
        [pair[0] setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    }
    start=[NSButton buttonWithTitle:@"Compare and Save Report…" target:self action:@selector(compare:)];
    cancelButton=[NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancel:)];
    [stack addArrangedSubview:[NSStackView stackViewWithViews:@[start,cancelButton]]];
    progress=[[NSProgressIndicator alloc]init];progress.minValue=0;progress.maxValue=100;[stack addArrangedSubview:progress];[progress.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    status=[NSTextField wrappingLabelWithString:@"Select GOS_Samples as A and the entire GPO5 Converted Samples folder as B (not just Orchestral Strings)."];[stack addArrangedSubview:status];[status.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active=YES;
    [self refresh];[window center];[window makeKeyAndOrderFront:nil];[NSApp activateIgnoringOtherApps:YES];
}
-(void)refresh{chooseA.enabled=chooseB.enabled=!busy;cancelButton.enabled=busy;start.enabled=!busy&&[a.stringValue hasPrefix:@"/"]&&[b.stringValue hasPrefix:@"/"];}
-(void)select:(NSTextField*)field{auto p=[NSOpenPanel openPanel];p.canChooseFiles=NO;p.canChooseDirectories=YES;p.allowsMultipleSelection=NO;if([p runModal]==NSModalResponseOK)field.stringValue=p.URL.path;[self refresh];}
-(void)selectA:(id)sender{(void)sender;[self select:a];}
-(void)selectB:(id)sender{(void)sender;[self select:b];}
-(void)cancel:(id)sender{(void)sender;cancelled.store(true);status.stringValue=@"Cancelling…";}
-(BOOL)windowShouldClose:(NSWindow*)w{(void)w;if(busy){[self cancel:nil];return NO;}return YES;}
-(BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app{(void)app;return YES;}
-(NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)app{(void)app;if(busy){[self cancel:nil];return NSTerminateCancel;}return NSTerminateNow;}
-(void)compare:(id)sender{
    (void)sender;auto p=[NSSavePanel savePanel];p.nameFieldStringValue=[NSString stringWithFormat:@"Studio Library Comparison %@.json",NSUUID.UUID.UUIDString];
    if([p runModal]!=NSModalResponseOK)return;
    NSString* dest=p.URL.path;NSString* first=a.stringValue;NSString* second=b.stringValue;
    busy=YES;cancelled.store(false);progress.doubleValue=0;status.stringValue=@"Scanning recordings…";[self refresh];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        @autoreleasepool {
            NSString* outcome=nil;
            try{
                const auto ra=fs::canonical(path(first)),rb=fs::canonical(path(second));
                const auto output=fs::canonical(path(dest).parent_path())/path(dest).filename();
                if(within(ra,output)||within(rb,output)||fs::exists(output))throw std::runtime_error("Save a new report outside both source folders.");
                auto callback=[&](const std::string& name,std::size_t n,std::size_t total){
                    if(n!=total&&n%32!=0)return;
                    NSString* message=[NSString stringWithFormat:@"%zu / %zu — %@",n,total,ns(name)];
                    double value=100.*double(n)/double(total);
                    dispatch_async(dispatch_get_main_queue(),^{if(!cancelled.load()){status.stringValue=message;progress.doubleValue=value;}});
                };
                auto result=run(ra,rb,cancelled,callback);check(cancelled);
                auto left=side(result.a,result.b,result.ab),right=side(result.b,result.a,result.ba);
                NSDictionary* report=@{@"schema":@"studio.library-comparison.gos2.v1",@"state":@"complete",
                    @"library_a":first,@"library_b":second,@"a_to_b":left,@"b_to_a":right,
                    @"method":@"16/24-bit PCM canonicalized to signed 24-bit; exact matches verified sample by sample; byte identity verified separately. Unsupported WAVs include raw RIFF fmt/data header evidence, not guessed decoding. Non-exact candidates use normalized basename (up to eight) and same rate/channel/frame count (up to twelve), retaining only strong waveform candidates for the latter. No resampling or time alignment. Section RMS gains, crest ratio and normalized first-difference energy are processing indicators, not proof of EQ/compression or lineage. Unmatched and capped searches do not prove exclusivity."};
                NSError* error=nil;auto data=[NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingPrettyPrinted error:&error];
                check(cancelled);
                if(!data||![data writeToFile:dest options:NSDataWritingWithoutOverwriting error:&error])throw std::runtime_error(error?error.localizedDescription.UTF8String:"Could not save report.");
                outcome=[NSString stringWithFormat:@"Finished. A: %@ exact audio matches of %@ WAVs. B: %@ of %@. Report: %@",left[@"counts"][@"exact_audio"]?:@0,left[@"file_count"],right[@"counts"][@"exact_audio"]?:@0,right[@"file_count"],dest];
            }catch(const std::exception& e){outcome=ns(e.what());}
            dispatch_async(dispatch_get_main_queue(),^{busy=NO;status.stringValue=outcome;[self refresh];});
        }
    });
}
@end
int main(int argc,const char** argv){(void)argc;(void)argv;@autoreleasepool{auto app=[NSApplication sharedApplication];[app setActivationPolicy:NSApplicationActivationPolicyRegular];auto delegate=[[ComparatorApp alloc]init];app.delegate=delegate;[app run];}return 0;}
