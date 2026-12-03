#import <UIKit/UIKit.h>
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#include "../mobile/receiver.hpp"
#include <memory>

static UIColor *paint(uint32_t rgb) {
    return [UIColor colorWithRed:((rgb>>16)&255)/255.0 green:((rgb>>8)&255)/255.0 blue:(rgb&255)/255.0 alpha:1];
}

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
@property(nonatomic,strong) UILabel *hint;
@property(nonatomic,strong) UIView *dot;
@property(nonatomic,strong) UILabel *queue;
@property(nonatomic,strong) UILabel *period;
@property(nonatomic,strong) UILabel *underruns;
@property(nonatomic,strong) UIButton *action;
@property(nonatomic,strong) NSTimer *timer;
@end

@implementation Player
- (UILabel *)label:(UIFontTextStyle)style text:(NSString *)text {
    UILabel *l=[UILabel new]; l.font=[UIFont preferredFontForTextStyle:style];
    l.adjustsFontForContentSizeCategory=YES; l.text=text; l.numberOfLines=0; l.textColor=paint(0x293144); return l;
}
- (UIStackView *)column:(NSArray<UIView *> *)items gap:(CGFloat)gap {
    UIStackView *s=[[UIStackView alloc] initWithArrangedSubviews:items];
    s.axis=UILayoutConstraintAxisVertical; s.spacing=gap; return s;
}
- (void)surface:(UIStackView *)stack color:(UIColor *)color horizontal:(CGFloat)h vertical:(CGFloat)v {
    stack.backgroundColor=color; stack.layer.cornerRadius=20; stack.layer.cornerCurve=kCACornerCurveContinuous;
    stack.layoutMarginsRelativeArrangement=YES; stack.directionalLayoutMargins=NSDirectionalEdgeInsetsMake(v,h,v,h);
}
- (UILabel *)section:(NSString *)text {
    UILabel *label=[self label:UIFontTextStyleSubheadline text:text];
    label.font=[[UIFontMetrics metricsForTextStyle:UIFontTextStyleSubheadline] scaledFontForFont:[UIFont systemFontOfSize:14 weight:UIFontWeightSemibold]];
    label.textColor=paint(0x59616B);label.accessibilityTraits|=UIAccessibilityTraitHeader;return label;
}
- (UIView *)line {
    UIView *line=[UIView new]; line.backgroundColor=paint(0xE5E5DE);
    [line.heightAnchor constraintEqualToConstant:1/UIScreen.mainScreen.scale].active=YES; return line;
}
- (UIStackView *)row:(NSString *)name value:(UILabel *)value {
    UILabel *key=[self label:UIFontTextStyleBody text:name];
    value.textAlignment=NSTextAlignmentRight;
    value.font=[[UIFontMetrics metricsForTextStyle:UIFontTextStyleBody] scaledFontForFont:[UIFont monospacedDigitSystemFontOfSize:16 weight:UIFontWeightMedium]];
    value.textColor=paint(0x465372);
    UIStackView *row=[[UIStackView alloc] initWithArrangedSubviews:@[key,value]];
    row.alignment=UIStackViewAlignmentCenter;row.spacing=12;
    [value setContentHuggingPriority:UILayoutPriorityDefaultHigh forAxis:UILayoutConstraintAxisHorizontal];
    [row.heightAnchor constraintGreaterThanOrEqualToConstant:45].active=YES;
    return row;
}
- (UITextField *)field:(NSString *)hint {
    UITextField *t=[UITextField new]; t.placeholder=hint; t.textColor=paint(0x283144);
    t.font=[UIFont preferredFontForTextStyle:UIFontTextStyleBody];t.adjustsFontForContentSizeCategory=YES;
    t.accessibilityLabel=hint; t.autocorrectionType=UITextAutocorrectionTypeNo; t.delegate=self;
    [t.heightAnchor constraintGreaterThanOrEqualToConstant:44].active=YES; return t;
}
- (void)viewDidLoad {
    [super viewDidLoad]; self.view.backgroundColor=paint(0xF8F7F3);self.view.tintColor=paint(0x465372);
    UILabel *title=[self label:UIFontTextStyleLargeTitle text:@"线声"];
    title.font=[[UIFontMetrics metricsForTextStyle:UIFontTextStyleLargeTitle] scaledFontForFont:[UIFont systemFontOfSize:40 weight:UIFontWeightSemibold]];
    title.accessibilityTraits|=UIAccessibilityTraitHeader;
    UILabel *role=[self label:UIFontTextStyleSubheadline text:@"音频接收端"];role.textColor=paint(0x636A70);
    UIStackView *identity=[self column:@[title,role] gap:4];
    UIImage *art=[UIImage imageWithContentsOfFile:[[NSBundle mainBundle] pathForResource:@"ReceiverMark" ofType:@"png"]];
    UIImageView *mark=[[UIImageView alloc] initWithImage:art];mark.contentMode=UIViewContentModeScaleAspectFit;
    mark.layer.cornerRadius=22;mark.layer.cornerCurve=kCACornerCurveContinuous;mark.clipsToBounds=YES;mark.isAccessibilityElement=NO;
    [mark.widthAnchor constraintEqualToConstant:90].active=YES;[mark.heightAnchor constraintEqualToAnchor:mark.widthAnchor].active=YES;
    UIStackView *heading=[[UIStackView alloc] initWithArrangedSubviews:@[identity,mark]];
    heading.alignment=UIStackViewAlignmentCenter;heading.spacing=16;

    self.dot=[UIView new];self.dot.layer.cornerRadius=4;self.dot.isAccessibilityElement=NO;
    [self.dot.widthAnchor constraintEqualToConstant:8].active=YES;[self.dot.heightAnchor constraintEqualToConstant:8].active=YES;
    UIStackView *caption=[[UIStackView alloc] initWithArrangedSubviews:@[self.dot,[self section:@"连接状态"]]];
    caption.alignment=UIStackViewAlignmentCenter;caption.spacing=8;
    self.state=[self label:UIFontTextStyleTitle2 text:@"等待连接"];
    self.state.font=[[UIFontMetrics metricsForTextStyle:UIFontTextStyleTitle2] scaledFontForFont:[UIFont systemFontOfSize:26 weight:UIFontWeightSemibold]];
    self.state.accessibilityTraits|=UIAccessibilityTraitUpdatesFrequently;
    self.hint=[self label:UIFontTextStyleSubheadline text:@""];self.hint.textColor=paint(0x526160);
    UIStackView *summary=[self column:@[caption,self.state,self.hint] gap:6];[summary setCustomSpacing:14 afterView:caption];
    [self surface:summary color:paint(0xEAF0E9) horizontal:22 vertical:20];

    self.mode=[[UISegmentedControl alloc] initWithItems:@[@"USB 数据线",@"Wi-Fi"]];
    self.mode.selectedSegmentIndex=0;
    self.mode.selectedSegmentTintColor=UIColor.whiteColor;
    [self.mode.heightAnchor constraintGreaterThanOrEqualToConstant:40].active=YES;
    [self.mode addTarget:self action:@selector(modeChanged) forControlEvents:UIControlEventValueChanged];
    self.host=[self field:@"电脑 IPv4 地址"]; self.host.keyboardType=UIKeyboardTypeDecimalPad;
    self.host.text=[[NSUserDefaults standardUserDefaults] stringForKey:@"pcAddress"];
    self.pin=[self field:@"六位连接码"]; self.pin.keyboardType=UIKeyboardTypeNumberPad;
    self.fields=[self column:@[self.host,[self line],self.pin] gap:0];
    [self surface:self.fields color:UIColor.whiteColor horizontal:16 vertical:5];self.fields.hidden=YES;
    self.action=[UIButton buttonWithType:UIButtonTypeSystem];
    [self.action addTarget:self action:@selector(toggle) forControlEvents:UIControlEventTouchUpInside];
    [self.action.heightAnchor constraintGreaterThanOrEqualToConstant:48].active=YES;
    [self updateAction];
    UIStackView *connection=[self column:@[[self section:@"连接方式"],self.mode,self.fields,self.action] gap:12];
    self.queue=[self label:UIFontTextStyleBody text:@"—"];self.period=[self label:UIFontTextStyleBody text:@"—"];
    self.underruns=[self label:UIFontTextStyleBody text:@"—"];
    UIStackView *metrics=[self column:@[[self row:@"播放队列" value:self.queue],[self line],[self row:@"设备周期" value:self.period],[self line],[self row:@"缓冲不足" value:self.underruns]] gap:0];
    [self surface:metrics color:UIColor.whiteColor horizontal:18 vertical:3];
    UIStackView *details=[self column:@[[self section:@"播放详情"],metrics] gap:10];
    UIStackView *stack=[self column:@[heading,summary,connection,details] gap:24];stack.translatesAutoresizingMaskIntoConstraints=NO;
    UIScrollView *scroll=[UIScrollView new]; scroll.keyboardDismissMode=UIScrollViewKeyboardDismissModeOnDrag;
    scroll.translatesAutoresizingMaskIntoConstraints=NO; [self.view addSubview:scroll]; [scroll addSubview:stack];
    UILayoutGuide *safe=self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [scroll.topAnchor constraintEqualToAnchor:safe.topAnchor],[scroll.bottomAnchor constraintEqualToAnchor:self.view.keyboardLayoutGuide.topAnchor],
        [scroll.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],[scroll.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
        [stack.topAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.topAnchor constant:20],
        [stack.bottomAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.bottomAnchor constant:-24],
        [stack.centerXAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.centerXAnchor],
        [stack.widthAnchor constraintLessThanOrEqualToAnchor:scroll.frameLayoutGuide.widthAnchor constant:-40],
        [stack.widthAnchor constraintLessThanOrEqualToConstant:560],
        [scroll.contentLayoutGuide.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor]
    ]];
    NSLayoutConstraint *width=[stack.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor constant:-40];
    width.priority=999;width.active=YES;
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(interrupted:) name:AVAudioSessionInterruptionNotification object:nil];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(mediaReset:) name:AVAudioSessionMediaServicesWereResetNotification object:nil];
    self.timer=[NSTimer scheduledTimerWithTimeInterval:0.5 target:self selector:@selector(refresh) userInfo:nil repeats:YES];
    [self start];
}
- (void)updateAction {
    UIButtonConfiguration *c=[UIButtonConfiguration filledButtonConfiguration];
    c.title=active?@"断开连接":@"开始接收";c.cornerStyle=UIButtonConfigurationCornerStyleLarge;
    c.baseBackgroundColor=active?paint(0xE7E9F0):paint(0x465372);
    c.baseForegroundColor=active?paint(0x38445E):UIColor.whiteColor;
    self.action.configuration=c;
}
- (void)presentState:(NSString *)message {
    NSArray<NSString *> *parts=[message componentsSeparatedByString:@" · "];
    self.state.text=parts.firstObject.length?parts.firstObject:@"等待连接";
    BOOL connected=[message hasSuffix:@"已连接"];
    self.dot.backgroundColor=connected?paint(0x46765D):paint(0x788198);
    if(parts.count>1) self.hint.text=parts[1];
    else if(connected) self.hint.text=@"48 kHz  ·  16 位  ·  立体声";
    else self.hint.text=@"";
    self.hint.hidden=!self.hint.text.length;
    if(!connected){self.queue.text=@"—";self.period.text=@"—";self.underruns.text=@"—";}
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
        [self presentState:@"请填写电脑地址和六位连接码"];return;
    }
    NSString *reason=nil;
    if(![self openAudio:&reason]){[self closeOutput];[[AVAudioSession sharedInstance] setActive:NO error:nullptr];[self presentState:reason];return;}
    if(wifi) [[NSUserDefaults standardUserDefaults] setObject:self.host.text forKey:@"pcAddress"];
    receiver.start(wifi,self.host.text.UTF8String ?: "",self.pin.text.UTF8String ?: "");
    initialUnderruns=receiver.audio.underruns();
    active=YES; [self updateAction];[self refresh];
}
- (void)stop {
    receiver.stop(); [self closeOutput];
    [[AVAudioSession sharedInstance] setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nullptr];
    active=NO;[self updateAction];[self presentState:@"未连接"];
}
- (void)modeChanged {
    [self stop];self.fields.hidden=self.mode.selectedSegmentIndex==0;if(self.fields.hidden) [self start];
}
- (void)toggle {if(active) [self stop];else [self start];}
- (void)refresh {
    if(!active) return;
    NSString *message=[NSString stringWithUTF8String:receiver.status().c_str()];[self presentState:message];
    if([message hasSuffix:@"已连接"]) {
        self.queue.text=[NSString stringWithFormat:@"%u ms",receiver.audio.depthMs()];
        self.period.text=[NSString stringWithFormat:@"%.1f ms",[AVAudioSession sharedInstance].IOBufferDuration*1000.0];
        self.underruns.text=[NSString stringWithFormat:@"%u 次",receiver.audio.underruns()-initialUnderruns];
    }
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
