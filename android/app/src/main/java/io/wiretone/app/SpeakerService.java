package io.wiretone.app;
import android.app.*;
import android.content.*;
import android.media.*;
import android.os.*;

public class SpeakerService extends Service {
    static { System.loadLibrary("wiretone"); }
    private static native String begin(boolean wifi,String host,String pin);
    private static native void end();
    private static native String snapshot();
    private static native void readMetrics(int[] values);
    static final int[] audioStats=new int[3];
    static boolean running;
    static String state="未连接";
    static boolean wifi;
    private final Handler handler=new Handler(Looper.getMainLooper());
    private AudioFocusRequest focus;
    private final Runnable update=new Runnable(){public void run(){
        if(running){state=snapshot();readMetrics(audioStats);handler.postDelayed(this,500);}
    }};
    @Override public int onStartCommand(Intent intent,int flags,int id){
        if(intent==null){stopSelf();return START_NOT_STICKY;}
        NotificationManager notifications=getSystemService(NotificationManager.class);
        notifications.createNotificationChannel(new NotificationChannel("sound","音频接收",NotificationManager.IMPORTANCE_LOW));
        PendingIntent open=PendingIntent.getActivity(this,0,new Intent(this,MainActivity.class),
                PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT);
        Notification n=new Notification.Builder(this,"sound").setSmallIcon(R.drawable.ic_speaker_status)
                .setContentTitle("线声").setContentText("正在接收电脑声音").setContentIntent(open).setOngoing(true).build();
        startForeground(1,n);
        AudioManager manager=getSystemService(AudioManager.class);
        if(focus==null){
            focus=new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setOnAudioFocusChangeListener(change->{if(change==AudioManager.AUDIOFOCUS_LOSS){state="其他应用正在播放";stopSelf();}})
                .build();
        }
        if(manager.requestAudioFocus(focus)!=AudioManager.AUDIOFOCUS_REQUEST_GRANTED){state="无法取得媒体播放权限";stopSelf();return START_NOT_STICKY;}
        wifi=intent.getBooleanExtra("wifi",false);
        String error=begin(wifi,intent.getStringExtra("host"),intent.getStringExtra("pin"));
        if(error!=null){running=false;state="无法打开音频设备："+error;stopSelf();return START_NOT_STICKY;}
        running=true;handler.removeCallbacks(update);handler.post(update);return START_NOT_STICKY;
    }
    @Override public void onDestroy(){
        handler.removeCallbacks(update);end();if(running && !state.equals("其他应用正在播放"))state="未连接";
        running=false;if(focus!=null)getSystemService(AudioManager.class).abandonAudioFocusRequest(focus);
        stopForeground(STOP_FOREGROUND_REMOVE);super.onDestroy();
    }
    @Override public IBinder onBind(Intent i){return null;}
}
