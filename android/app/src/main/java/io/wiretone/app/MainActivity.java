package io.wiretone.app;
import android.app.*;
import android.content.*;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.os.*;
import android.text.InputType;
import android.view.*;
import android.widget.*;

public class MainActivity extends Activity {
    private LinearLayout panel,fields;
    private TextView status;
    private EditText address,pin;
    private Button action;
    private RadioButton usb,wifi;
    private final Handler handler=new Handler(Looper.getMainLooper());
    private final Runnable update=new Runnable(){public void run(){
        String nextStatus=SpeakerService.state;
        String nextAction=SpeakerService.running?"断开连接":"开始接收";
        if(!nextStatus.contentEquals(status.getText()))status.setText(nextStatus);
        if(!nextAction.contentEquals(action.getText()))action.setText(nextAction);
        handler.postDelayed(this,500);
    }};
    private int dp(int n){return Math.round(n*getResources().getDisplayMetrics().density);}
    private void add(LinearLayout parent,View item,int space){
        LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(-1,-2);params.topMargin=dp(space);parent.addView(item,params);
    }
    private TextView label(String text,int size){
        TextView t=new TextView(this);t.setText(text);t.setTextColor(Color.rgb(28,43,43));t.setTextSize(size);return t;
    }
    @Override public void onCreate(Bundle state){
        super.onCreate(state);getWindow().setStatusBarColor(Color.rgb(26,70,65));
        ScrollView scroll=new ScrollView(this);panel=new LinearLayout(this);panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(24),dp(28),dp(24),dp(24));scroll.addView(panel);setContentView(scroll);
        add(panel,label("线声",32),0);add(panel,label("播放这台 Windows 电脑的声音",16),8);
        RadioGroup modes=new RadioGroup(this);modes.setOrientation(LinearLayout.HORIZONTAL);
        usb=new RadioButton(this);usb.setId(View.generateViewId());usb.setText("USB 数据线");
        wifi=new RadioButton(this);wifi.setId(View.generateViewId());wifi.setText("Wi-Fi");
        modes.addView(usb);modes.addView(wifi);add(panel,modes,24);
        fields=new LinearLayout(this);fields.setOrientation(LinearLayout.VERTICAL);
        address=new EditText(this);address.setSingleLine();address.setHint("电脑 IPv4 地址");
        address.setInputType(InputType.TYPE_CLASS_PHONE);address.setText(getPreferences(0).getString("host",""));
        pin=new EditText(this);pin.setHint("六位连接码");pin.setSingleLine();pin.setInputType(InputType.TYPE_CLASS_NUMBER);
        add(fields,address,0);add(fields,pin,8);add(panel,fields,8);
        status=label("等待连接",16);status.setMinLines(2);add(panel,status,20);
        action=new Button(this);action.setText("开始接收");action.setTextColor(Color.WHITE);
        action.setBackgroundTintList(ColorStateList.valueOf(Color.rgb(22,99,86)));add(panel,action,16);
        boolean useWifi=SpeakerService.running && SpeakerService.wifi;
        modes.check((useWifi?wifi:usb).getId());fields.setVisibility(useWifi?View.VISIBLE:View.GONE);
        modes.setOnCheckedChangeListener((g,id)->{
            stopService(new Intent(this,SpeakerService.class));fields.setVisibility(id==wifi.getId()?View.VISIBLE:View.GONE);
            if(id==usb.getId()) startPlayback();
        });
        action.setOnClickListener(v->{if(SpeakerService.running)stopService(new Intent(this,SpeakerService.class));else startPlayback();});
        if(state==null && !SpeakerService.running)startPlayback();
    }
    private void startPlayback(){
        boolean wireless=wifi.isChecked();String h=address.getText().toString().trim(),k=pin.getText().toString().trim();
        if(wireless && (!android.util.Patterns.IP_ADDRESS.matcher(h).matches()||!k.matches("[0-9]{6}"))){
            SpeakerService.state="请填写电脑的 IPv4 地址和六位连接码";return;
        }
        if(wireless)getPreferences(0).edit().putString("host",h).apply();
        Intent i=new Intent(this,SpeakerService.class).putExtra("wifi",wireless).putExtra("host",h).putExtra("pin",k);
        startForegroundService(i);
    }
    @Override protected void onResume(){super.onResume();handler.post(update);}
    @Override protected void onPause(){handler.removeCallbacks(update);super.onPause();}
}
