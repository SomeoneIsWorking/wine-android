package io.github.someoneisworking.winehost;

import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.graphics.Rect;
import android.hardware.display.DisplayManager;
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
import android.view.SurfaceControlViewHost;
import android.view.View;

import org.winehq.wine.WineDesktop;

/** Wine in a process of its own whose desktop another process's window shows (EmbeddedActivity). */
public final class WineService extends Service {
    static final int SHOW = 1;
    static final int RESIZE = 2;
    static final int INPUT = 3;
    static final int PICTURE = 4;
    static final String TOKEN = "token";
    static final String DISPLAY = "display";
    static final String DESKTOP_SIZE = "desktop_size";
    static final String SURFACE = "surface";

    private final Messenger inbox = new Messenger(new Handler(Looper.getMainLooper(), this::handle));
    private SurfaceControlViewHost host;
    private Desktop desktop;
    private Messenger shower;

    @Override
    public IBinder onBind(Intent intent) {
        return inbox.getBinder();
    }

    private boolean handle(Message message) {
        switch (message.what) {
        case SHOW:
            shower = message.replyTo;
            show(message.getData(), message.arg1, message.arg2);
            return true;
        case RESIZE:
            if (host != null) {
                host.relayout(message.arg1, message.arg2);
            }
            return true;
        case INPUT:
            if (desktop != null) {
                desktop.send_input((InputEvent) message.obj);
            }
            return true;
        default:
            return false;
        }
    }

    private void show(Bundle where, int width, int height) {
        Display display = getSystemService(DisplayManager.class).getDisplay(where.getInt(DISPLAY));
        Context context = createDisplayContext(display);
        host = new SurfaceControlViewHost(context, display, where.getBinder(TOKEN));
        desktop = new Desktop(context, width, height, where.getString(DESKTOP_SIZE));
        desktop.start();
    }

    private final class Desktop extends WineDesktop {
        private final Rect bounds;
        private final String size;

        Desktop(Context context, int width, int height, String size) {
            super(context);
            bounds = new Rect(0, 0, width, height);
            this.size = size;
        }

        @Override
        protected Rect window_bounds() {
            return bounds;
        }

        @Override
        protected String desktop_size(Rect window) {
            return size != null ? size : super.desktop_size(window);
        }

        @Override
        protected int desktop_dpi() {
            return size != null ? 96 : super.desktop_dpi();
        }

        @Override
        protected void show_view(View view) {
            host.setView(view, bounds.width(), bounds.height());
            Message picture = Message.obtain(null, PICTURE);
            Bundle data = new Bundle();
            data.putParcelable(SURFACE, host.getSurfacePackage());
            picture.setData(data);
            try {
                shower.send(picture);
            } catch (RemoteException gone) {
                Log.w("winehost", "the window that shows Wine is gone", gone);
            }
        }
    }
}
