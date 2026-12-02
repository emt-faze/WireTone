#import <UIKit/UIKit.h>
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#include "../mobile/receiver.hpp"
#include <memory>

static OSStatus renderPhone(void *ctx, AudioUnitRenderActionFlags *, const AudioTimeStamp *,
                            UInt32, UInt32 frames, AudioBufferList *buffers) {
    if (buffers && buffers->mNumberBuffers == 1 && buffers->mBuffers[0].mData)
        static_cast<wt::Playback *>(ctx)->render(static_cast<int16_t *>(buffers->mBuffers[0].mData),frames);
    return noErr;
}

@interface Player : UIViewController <UITextFieldDelegate> {
    wt::Receiver receiver;
    AudioUnit output;
    BOOL active;
    unsigned initialUnderruns;
}
@property(nonatomic,strong) UISegmentedControl *mode;
@property(nonatomic,strong) UITextField *host;
@property(nonatomic,strong) UITextField *pin;
@property(nonatomic,strong) UIStackView *fields;
@property(nonatomic,strong) UILabel *state;
@property(nonatomic,strong) UILabel *stats;
@property(nonatomic,strong) UIButton *action;
@property(nonatomic,strong) NSTimer *timer;
@end

@implementation Player
- (UILabel *)label:(UIFontTextStyle)style text:(NSString *)text {
    UILabel *l=[UILabel new]; l.font=[UIFont preferredFontForTextStyle:style];
    l.adjustsFontForContentSizeCategory=YES; l.text=text; l.numberOfLines=0; return l;
}
- (UITextField *)field:(NSString *)hint {
    UITextField *t=[UITextField new]; t.borderStyle=UITextBorderStyleRoundedRect; t.placeholder=hint;
    t.accessibilityLabel=hint; t.autocorrectionType=UITextAutocorrectionTypeNo; t.delegate=self;
    [t.heightAnchor constraintGreaterThanOrEqualToConstant:44].active=YES; return t;
}
- (void)viewDidLoad {
    [super viewDidLoad]; self.view.backgroundColor=UIColor.systemBackgroundColor;
    self.mode=[[UISegmentedControl alloc] initWithItems:@[@"USB 数据线",@"Wi-Fi"]];
    self.mode.selectedSegmentIndex=0;
    [self.mode addTarget:self action:@selector(modeChanged) forControlEvents:UIControlEventValueChanged];
    self.host=[self field:@"电脑 IPv4 地址"]; self.host.keyboardType=UIKeyboardTypeDecimalPad;
    self.host.text=[[NSUserDefaults standardUserDefaults] stringForKey:@"pcAddress"];
    self.pin=[self field:@"六位连接码"]; self.pin.keyboardType=UIKeyboardTypeNumberPad;
    self.fields=[[UIStackView alloc] initWithArrangedSubviews:@[self.host,self.pin]];
    self.fields.axis=UILayoutConstraintAxisVertical; self.fields.spacing=8; self.fields.hidden=YES;
    self.state=[self label:UIFontTextStyleHeadline text:@"等待连接"];self.state.accessibilityTraits|=UIAccessibilityTraitUpdatesFrequently;
    self.stats=[self label:UIFontTextStyleFootnote text:@""];self.stats.textColor=UIColor.secondaryLabelColor;
    self.action=[UIButton buttonWithType:UIButtonTypeSystem];
    self.action.configuration=[UIButtonConfiguration filledButtonConfiguration];
    [self.action addTarget:self action:@selector(toggle) forControlEvents:UIControlEventTouchUpInside];
    [self.action.heightAnchor constraintGreaterThanOrEqualToConstant:46].active=YES;
    UILabel *title=[self label:UIFontTextStyleLargeTitle text:@"线声"];
    UILabel *caption=[self label:UIFontTextStyleBody text:@"播放这台 Windows 电脑的声音"];
    caption.textColor=UIColor.secondaryLabelColor;
    UIStackView *stack=[[UIStackView alloc] initWithArrangedSubviews:@[title,caption,self.mode,self.fields,self.state,self.stats,self.action]];
    stack.axis=UILayoutConstraintAxisVertical;stack.spacing=16;stack.translatesAutoresizingMaskIntoConstraints=NO;
    UIScrollView *scroll=[UIScrollView new]; scroll.keyboardDismissMode=UIScrollViewKeyboardDismissModeOnDrag;
    scroll.translatesAutoresizingMaskIntoConstraints=NO; [self.view addSubview:scroll]; [scroll addSubview:stack];
    UILayoutGuide *safe=self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [scroll.topAnchor constraintEqualToAnchor:safe.topAnchor],[scroll.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor],
        [scroll.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],[scroll.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
        [stack.topAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.topAnchor constant:28],
        [stack.bottomAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.bottomAnchor constant:-24],
        [stack.centerXAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.centerXAnchor],
        [stack.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor multiplier:0.88]
    ]];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(interrupted:) name:AVAudioSessionInterruptionNotification object:nil];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(mediaReset:) name:AVAudioSessionMediaServicesWereResetNotification object:nil];
    self.timer=[NSTimer scheduledTimerWithTimeInterval:0.5 target:self selector:@selector(refresh) userInfo:nil repeats:YES];
    [self start];
}
- (BOOL)textFieldShouldReturn:(UITextField *)field { [field resignFirstResponder];return YES; }
- (BOOL)openAudio:(NSString **)reason {
    AVAudioSession *session=[AVAudioSession sharedInstance]; NSError *error=nil;
    if(![session setCategory:AVAudioSessionCategoryPlayback error:&error]) {*reason=error.localizedDescription;return NO;}
    [session setPreferredSampleRate:wt::rate error:nullptr];
    [session setPreferredIOBufferDuration:0.005 error:nullptr];
    if(![session setActive:YES error:&error]) {*reason=error.localizedDescription;return NO;}
    AudioComponentDescription description{};description.componentType=kAudioUnitType_Output;
    description.componentSubType=kAudioUnitSubType_RemoteIO;description.componentManufacturer=kAudioUnitManufacturer_Apple;
    AudioComponent component=AudioComponentFindNext(nullptr,&description);
    OSStatus code=component?AudioComponentInstanceNew(component,&output):-1;
    AudioStreamBasicDescription format{};format.mSampleRate=wt::rate;format.mFormatID=kAudioFormatLinearPCM;
    format.mFormatFlags=kAudioFormatFlagIsSignedInteger|kAudioFormatFlagIsPacked|kAudioFormatFlagsNativeEndian;
    format.mBytesPerPacket=4;format.mFramesPerPacket=1;format.mBytesPerFrame=4;
    format.mChannelsPerFrame=2;format.mBitsPerChannel=16;
    if(!code) code=AudioUnitSetProperty(output,kAudioUnitProperty_StreamFormat,kAudioUnitScope_Input,0,&format,sizeof(format));
    AURenderCallbackStruct callback{renderPhone,&receiver.audio};
    if(!code) code=AudioUnitSetProperty(output,kAudioUnitProperty_SetRenderCallback,kAudioUnitScope_Input,0,&callback,sizeof(callback));
    if(!code) code=AudioUnitInitialize(output);
    if(!code) code=AudioOutputUnitStart(output);
    if(code){*reason=[NSString stringWithFormat:@"无法打开扬声器 (%d)",(int)code];return NO;}
    return YES;
}
- (void)closeOutput {
    if(output){AudioOutputUnitStop(output);AudioUnitUninitialize(output);AudioComponentInstanceDispose(output);output=nullptr;}
}
- (void)start {
    [self.view endEditing:YES]; BOOL wifi=self.mode.selectedSegmentIndex==1;
    if(wifi && (!self.host.text.length || self.pin.text.length!=6)){
        self.state.text=@"请填写电脑地址和六位连接码";return;
    }
    NSString *reason=nil;
    if(![self openAudio:&reason]){[self closeOutput];[[AVAudioSession sharedInstance] setActive:NO error:nullptr];self.state.text=reason;return;}
    if(wifi) [[NSUserDefaults standardUserDefaults] setObject:self.host.text forKey:@"pcAddress"];
    receiver.start(wifi,self.host.text.UTF8String ?: "",self.pin.text.UTF8String ?: "");
    initialUnderruns=receiver.audio.underruns();
    active=YES; [self.action setTitle:@"断开连接" forState:UIControlStateNormal];[self refresh];
}
- (void)stop {
    receiver.stop(); [self closeOutput];
    [[AVAudioSession sharedInstance] setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nullptr];
    active=NO;[self.action setTitle:@"开始接收" forState:UIControlStateNormal];
    self.state.text=@"未连接";self.stats.text=@"";
}
- (void)modeChanged {
    [self stop];self.fields.hidden=self.mode.selectedSegmentIndex==0;if(self.fields.hidden) [self start];
}
- (void)toggle {if(active) [self stop];else [self start];}
- (void)refresh {
    if(!active) return;
    self.state.text=[NSString stringWithUTF8String:receiver.status().c_str()];
    self.stats.text=[NSString stringWithFormat:@"播放队列 %u ms   ·   音频设备周期 %.1f ms\n缓冲不足 %u 次",
                     receiver.audio.depthMs(),[AVAudioSession sharedInstance].IOBufferDuration*1000.0,
                     receiver.audio.underruns()-initialUnderruns];
}
- (void)interrupted:(NSNotification *)n {
    if([n.userInfo[AVAudioSessionInterruptionTypeKey] integerValue]==AVAudioSessionInterruptionTypeEnded && active)
        dispatch_async(dispatch_get_main_queue(), ^{if(self->active){[self stop];[self start];}});
}
- (void)mediaReset:(NSNotification *)n {
    dispatch_async(dispatch_get_main_queue(), ^{if(self->active){[self stop];[self start];}});
}
- (void)dealloc {[[NSNotificationCenter defaultCenter] removeObserver:self];[_timer invalidate];receiver.stop();[self closeOutput];}
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic,strong) UIWindow *window;
@end
@implementation AppDelegate
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options {
    self.window=[[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController=[Player new]; [self.window makeKeyAndVisible];return YES;
}
@end
int main(int argc,char **argv) {
    @autoreleasepool { return UIApplicationMain(argc,argv,nil,NSStringFromClass(AppDelegate.class)); }
}
