package io.github.someoneisworking.winehost;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.PorterDuff;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Message;
import android.os.Messenger;
import android.os.RemoteException;
import android.util.Log;
import android.view.Display;
import android.view.InputEvent;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceControlViewHost;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.FrameLayout;

/**
 * Shows the desktop WineService holds under an interface of this process's: a panel that takes the
 * touches on it, while the game gets every other,
 * and a green page while no program shows a picture. The extra "panel" shows it from the start; the
 * volume keys show and hide it.
 */
public final class EmbeddedActivity extends Activity implements ServiceConnection {
    private static final String TAG = "winehost";

    private final Messenger inbox = new Messenger(new Handler(Looper.getMainLooper(), this::handle));
    private SurfaceView game;
    private View loading;
    private Panel panel;
    private Messenger wine;
    private boolean asked;
    private boolean touchOnPanel;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().setDecorFitsSystemWindows(false);
        WindowManager.LayoutParams attributes = getWindow().getAttributes();
        attributes.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        attributes.preferredDisplayModeId = mode(getIntent().getIntExtra("refresh_rate", 0));
        getWindow().setAttributes(attributes);

        FrameLayout content = new FrameLayout(this);
        game = new SurfaceView(this);
        game.addOnLayoutChangeListener((view, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> laidOut());
        content.addView(game);
        loading = new View(this);
        loading.setBackgroundColor(Color.rgb(0, 90, 60));
        content.addView(loading);
        panel = new Panel(this);
        panel.setVisibility(getIntent().getBooleanExtra("panel", false) ? View.VISIBLE : View.GONE);
        content.addView(panel);
        setContentView(content);

        WindowInsetsController insets = getWindow().getDecorView().getWindowInsetsController();
        insets.hide(WindowInsets.Type.systemBars());
        insets.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        bindService(new Intent(this, WineService.class), this, Context.BIND_AUTO_CREATE | Context.BIND_IMPORTANT);
    }

    /** The mode of `rate` Hz at the screen's size; 0 for the system's own choice. */
    private int mode(int rate) {
        Display.Mode current = getDisplay().getMode();
        for (Display.Mode mode : getDisplay().getSupportedModes()) {
            if (mode.getPhysicalWidth() == current.getPhysicalWidth() && Math.round(mode.getRefreshRate()) == rate) {
                return mode.getModeId();
            }
        }
        return 0;
    }

    @Override
    public void onServiceConnected(ComponentName name, IBinder service) {
        wine = new Messenger(service);
        laidOut();
    }

    @Override
    public void onServiceDisconnected(ComponentName name) {
        Log.i(TAG, "Wine's process ended");
        wine = null;
    }

    private void laidOut() {
        if (wine == null || game.getWidth() == 0 || game.getHostToken() == null) {
            return;
        }
        Message message = Message.obtain(null, asked ? WineService.RESIZE : WineService.SHOW, game.getWidth(), game.getHeight());
        if (!asked) {
            asked = true;
            Bundle where = new Bundle();
            where.putBinder(WineService.TOKEN, game.getHostToken());
            where.putInt(WineService.DISPLAY, getDisplay().getDisplayId());
            where.putString(WineService.DESKTOP_SIZE, getIntent().getStringExtra("desktop_size"));
            where.putString(WineService.PROGRAM, getIntent().getStringExtra("program"));
            message.setData(where);
            message.replyTo = inbox;
        }
        send(message);
    }

    private boolean handle(Message message) {
        if (message.what == WineService.PICTURE) {
            loading.setVisibility(message.arg1 != 0 ? View.GONE : View.VISIBLE);
            return true;
        }
        if (message.what != WineService.VIEW) {
            return false;
        }
        Bundle data = message.getData();
        data.setClassLoader(SurfaceControlViewHost.SurfacePackage.class.getClassLoader());
        game.setChildSurfacePackage(data.getParcelable(WineService.SURFACE));
        return true;
    }

    private void send(Message message) {
        try {
            wine.send(message);
        } catch (RemoteException gone) {
            Log.w(TAG, "Wine's process is gone", gone);
        }
    }

    private void pass(InputEvent event) {
        if (wine != null) {
            send(Message.obtain(null, WineService.INPUT, event));
        }
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
            touchOnPanel = panel.getVisibility() == View.VISIBLE && event.getY() >= panel.top();
            if (touchOnPanel) {
                panel.touch(event.getX(), event.getY());
            }
        }
        if (!touchOnPanel) {
            pass(MotionEvent.obtain(event));
        }
        return true;
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        pass(MotionEvent.obtain(event));
        return true;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        switch (event.getKeyCode()) {
        case KeyEvent.KEYCODE_VOLUME_UP:
        case KeyEvent.KEYCODE_VOLUME_DOWN:
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                panel.setVisibility(event.getKeyCode() == KeyEvent.KEYCODE_VOLUME_UP ? View.VISIBLE : View.GONE);
            }
            return true;
        case KeyEvent.KEYCODE_BACK:
            return super.dispatchKeyEvent(event);
        default:
            pass(event);
            return true;
        }
    }

    @Override
    protected void onDestroy() {
        unbindService(this);
        super.onDestroy();
    }

    /** A see-through interface over the lower half, on a surface of its own as openSU's is. */
    private static final class Panel extends SurfaceView implements SurfaceHolder.Callback {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private int touches;
        private float x;
        private float y;

        Panel(Context context) {
            super(context);
            setZOrderMediaOverlay(true);
            getHolder().setFormat(PixelFormat.TRANSLUCENT);
            getHolder().addCallback(this);
        }

        float top() {
            return getHeight() * 0.5f;
        }

        void touch(float atX, float atY) {
            x = atX;
            y = atY;
            touches++;
            Log.i(TAG, "the panel was touched, " + touches);
            draw();
        }

        private void draw() {
            Canvas canvas = getHolder().lockHardwareCanvas();
            canvas.drawColor(Color.TRANSPARENT, PorterDuff.Mode.CLEAR);
            paint.setColor(Color.argb(90, 255, 255, 255));
            canvas.drawRect(0, top(), getWidth(), getHeight(), paint);
            paint.setColor(Color.WHITE);
            paint.setTextSize(48);
            canvas.drawText("The host's side, touched " + touches, 60, top() + 80, paint);
            if (touches > 0) {
                canvas.drawCircle(x, y, 40, paint);
            }
            getHolder().unlockCanvasAndPost(canvas);
        }

        @Override
        public void surfaceCreated(SurfaceHolder holder) {
        }

        @Override
        public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
            draw();
        }

        @Override
        public void surfaceDestroyed(SurfaceHolder holder) {
        }
    }
}
