package io.wiretone.app;

import android.app.Activity;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.*;

public class MainActivity extends Activity {
    private static final int PAPER=0xfff8f7f3, INK=0xff293144, INDIGO=0xff465372;
    private static final int MUTED=0xff626970, MIST=0xffeaf0e9, LINE=0xffe5e5de;
    private static final int FULL=ViewGroup.LayoutParams.MATCH_PARENT, WRAP=ViewGroup.LayoutParams.WRAP_CONTENT;
    private LinearLayout fields;
    private TextView status,hint,queue,burst,underruns;
    private View dot;
    private EditText address,pin;
    private Button action;
    private RadioButton usb,wifi;
    private Boolean showedRunning;
    private final Handler handler=new Handler(Looper.getMainLooper());
    private final Runnable update=new Runnable(){public void run(){refresh();handler.postDelayed(this,500);}};

    private int dp(int n){return Math.round(n*getResources().getDisplayMetrics().density);}
    private void pad(View v,int x,int y){v.setPadding(dp(x),dp(y),dp(x),dp(y));}
    private GradientDrawable shape(int color,int radius){
        GradientDrawable d=new GradientDrawable();d.setColor(color);d.setCornerRadius(dp(radius));return d;
    }
    private Drawable touch(int color,int radius){
        return new RippleDrawable(ColorStateList.valueOf(0x23465372),shape(color,radius),null);
    }
    private LinearLayout column(){LinearLayout v=new LinearLayout(this);v.setOrientation(LinearLayout.VERTICAL);return v;}
    private void add(LinearLayout box,View v,int top){
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(FULL,WRAP);p.topMargin=dp(top);box.addView(v,p);
    }
    private TextView text(String s,float size,int color,boolean medium){
        TextView v=new TextView(this);v.setText(s);v.setTextSize(size);v.setTextColor(color);
        if(medium)v.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));
        return v;
    }
    private LinearLayout surface(int color,int x,int y){
        LinearLayout box=column();box.setBackground(shape(color,20));pad(box,x,y);return box;
    }
    private void line(LinearLayout parent){
        View v=new View(this);v.setBackgroundColor(LINE);parent.addView(v,new LinearLayout.LayoutParams(FULL,1));
    }
    private TextView metric(LinearLayout parent,String label){
        LinearLayout row=new LinearLayout(this);row.setMinimumHeight(dp(46));row.setGravity(Gravity.CENTER_VERTICAL);
        row.addView(text(label,16,INK,false),new LinearLayout.LayoutParams(0,WRAP,1));
        TextView value=text("—",16,INDIGO,true);value.setFontFeatureSettings("tnum");row.addView(value);
        add(parent,row,0);return value;
    }
    private EditText field(String placeholder,int type){
        EditText v=new EditText(this);v.setSingleLine();v.setInputType(type);v.setTextSize(16);
        v.setBackgroundColor(Color.TRANSPARENT);v.setTextColor(INK);v.setHintTextColor(MUTED);
        v.setHint(placeholder);v.setContentDescription(placeholder);v.setMinimumHeight(dp(48));pad(v,0,0);return v;
    }
    private RadioButton segment(RadioGroup group,String title){
        RadioButton item=new RadioButton(this);item.setId(View.generateViewId());item.setText(title);
        item.setButtonDrawable((Drawable)null);item.setBackground(null);item.setGravity(Gravity.CENTER);
        item.setTextSize(15);item.setMinHeight(dp(44));item.setMinWidth(0);pad(item,4,0);
        group.addView(item,new RadioGroup.LayoutParams(0,WRAP,1));return item;
    }
    private void styleModes(){
        for(RadioButton item:new RadioButton[]{usb,wifi}){
            boolean selected=item.isChecked();item.setTextColor(selected?INDIGO:MUTED);
            item.setBackground(touch(selected?Color.WHITE:Color.TRANSPARENT,11));
            item.setTypeface(Typeface.create(selected?"sans-serif-medium":"sans-serif",Typeface.NORMAL));
        }
    }
    @Override public void onCreate(Bundle saved){
        super.onCreate(saved);
        ScrollView scroll=new ScrollView(this);scroll.setBackgroundColor(PAPER);scroll.setFillViewport(true);
        FrameLayout center=new FrameLayout(this);scroll.addView(center);
        LinearLayout panel=column();pad(panel,20,20);panel.setFocusableInTouchMode(true);
        FrameLayout.LayoutParams width=new FrameLayout.LayoutParams(FULL,WRAP,Gravity.TOP|Gravity.CENTER_HORIZONTAL);
        center.addView(panel,width);setContentView(scroll);
        scroll.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob)->{
            int target=Math.min(r-l,dp(600));if(target>0 && width.width!=target){width.width=target;panel.setLayoutParams(width);}
        });

        LinearLayout header=new LinearLayout(this);header.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout identity=column();add(identity,text("线声",40,INK,true),0);add(identity,text("音频接收端",15,MUTED,false),2);
        header.addView(identity,new LinearLayout.LayoutParams(0,WRAP,1));
        ImageView mark=new ImageView(this);mark.setImageResource(R.drawable.receiver_art);
        mark.setScaleType(ImageView.ScaleType.FIT_CENTER);mark.setBackground(shape(0xfffcf7f1,22));
        mark.setClipToOutline(true);mark.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        header.addView(mark,new LinearLayout.LayoutParams(dp(90),dp(90)));add(panel,header,0);

        LinearLayout summary=surface(MIST,22,20);
        LinearLayout caption=new LinearLayout(this);caption.setGravity(Gravity.CENTER_VERTICAL);
        dot=new View(this);dot.setBackground(shape(0xff788198,4));caption.addView(dot,new LinearLayout.LayoutParams(dp(8),dp(8)));
        TextView stateLabel=text("连接状态",14,MUTED,true);stateLabel.setPadding(dp(8),0,0,0);caption.addView(stateLabel);
        add(summary,caption,0);status=text("等待连接",26,INK,true);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);add(summary,status,10);
        hint=text("",14,0xff526160,false);add(summary,hint,4);add(panel,summary,24);

        add(panel,text("连接方式",14,MUTED,true),22);RadioGroup modes=new RadioGroup(this);
        modes.setOrientation(LinearLayout.HORIZONTAL);modes.setBackground(shape(0xffe9e9e5,14));pad(modes,3,3);
        usb=segment(modes,"USB 数据线");wifi=segment(modes,"Wi-Fi");add(panel,modes,8);
        fields=surface(Color.WHITE,16,3);
        address=field("电脑 IPv4 地址",InputType.TYPE_CLASS_PHONE);
        address.setText(saved!=null?saved.getString("address",""):getPreferences(0).getString("host",""));
        pin=field("六位连接码",InputType.TYPE_CLASS_NUMBER);
        if(saved!=null)pin.setText(saved.getString("pin",""));
        add(fields,address,0);line(fields);add(fields,pin,0);add(panel,fields,10);
        action=new Button(this);action.setAllCaps(false);action.setTextSize(16);action.setMinHeight(dp(48));
        action.setStateListAnimator(null);pad(action,12,8);add(panel,action,12);

        add(panel,text("播放详情",14,MUTED,true),22);LinearLayout details=surface(Color.WHITE,18,3);
        queue=metric(details,"播放队列");line(details);burst=metric(details,"设备每批");line(details);
        underruns=metric(details,"缓冲不足");add(panel,details,8);

        boolean useWifi=saved!=null?saved.getBoolean("wifi"):SpeakerService.running&&SpeakerService.wifi;
        modes.check((useWifi?wifi:usb).getId());styleModes();fields.setVisibility(useWifi?View.VISIBLE:View.GONE);
        modes.setOnCheckedChangeListener((g,id)->{
            stopService(new Intent(this,SpeakerService.class));styleModes();
            boolean wireless=id==wifi.getId();fields.setVisibility(wireless?View.VISIBLE:View.GONE);
            if(!wireless)startPlayback();
        });
        action.setOnClickListener(v->{if(SpeakerService.running)stopService(new Intent(this,SpeakerService.class));else startPlayback();});
        if(saved==null && !SpeakerService.running)startPlayback();
        refresh();
    }
    private void assign(TextView v,String next){if(!next.contentEquals(v.getText()))v.setText(next);}
    private void refresh(){
        String message=SpeakerService.state;
        String[] parts=message.split(" · ",2);boolean connected=SpeakerService.running&&message.endsWith("已连接");
        if(!parts[0].contentEquals(status.getText())||dot.getTag()==null||!Boolean.valueOf(connected).equals(dot.getTag())){
            assign(status,parts[0]);dot.setBackground(shape(connected?0xff46765d:0xff788198,4));dot.setTag(connected);
        }
        String detail=parts.length>1?parts[1]:(connected?"48 kHz  ·  16 位  ·  立体声":"");
        assign(hint,detail);hint.setVisibility(detail.isEmpty()?View.GONE:View.VISIBLE);
        int[] stats=SpeakerService.audioStats;
        assign(queue,connected?stats[0]+" ms":"—");assign(burst,connected&&stats[1]>0?stats[1]+" 帧":"—");
        assign(underruns,connected?stats[2]+" 次":"—");
        if(showedRunning==null||showedRunning!=SpeakerService.running){
            showedRunning=SpeakerService.running;action.setText(showedRunning?"断开连接":"开始接收");
            action.setTextColor(showedRunning?INDIGO:Color.WHITE);
            action.setBackground(touch(showedRunning?0xffe7e9f0:INDIGO,14));
        }
    }
    private void startPlayback(){
        boolean wireless=wifi.isChecked();String h=address.getText().toString().trim(),k=pin.getText().toString().trim();
        if(wireless&&(!android.util.Patterns.IP_ADDRESS.matcher(h).matches()||!k.matches("[0-9]{6}"))){
            SpeakerService.state="请填写电脑的 IPv4 地址和六位连接码";refresh();return;
        }
        if(wireless)getPreferences(0).edit().putString("host",h).apply();
        Intent i=new Intent(this,SpeakerService.class).putExtra("wifi",wireless).putExtra("host",h).putExtra("pin",k);
        startForegroundService(i);
    }
    @Override protected void onSaveInstanceState(Bundle out){
        super.onSaveInstanceState(out);out.putBoolean("wifi",wifi.isChecked());out.putString("address",address.getText().toString());
        out.putString("pin",pin.getText().toString());
    }
    @Override protected void onResume(){super.onResume();handler.post(update);}
    @Override protected void onPause(){handler.removeCallbacks(update);super.onPause();}
}
