package eng.viewer;

import android.Manifest;
import android.app.NativeActivity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.PopupWindow;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Arrays;

/**
 * What NativeActivity cannot do without Java (plan F11 Tasks 7 and 8): the button "Open" for the system's file picker, the button
 * "Panel" for the engine's settings, files that another app opens with this one, and the answer for the microphone. The engine reads
 * files by path, so the file is copied into the cache directory first.
 * Everything else is apps/android/main.cpp.
 */
public final class EngineActivity extends NativeActivity {
    static {
        System.loadLibrary("eng_viewer"); // for opened(); NativeActivity itself loads the library without the class loader
    }

    /** main.cpp: the model at `path`, called `name` for the user, is to be shown. The native side deletes the file. */
    private static native void opened(String path, String name);

    /** main.cpp: opens the panel or closes it. */
    private static native void togglePanel();

    /** main.cpp: the pixels at the edges of the window that the system's bars cover, and the height of the buttons below `top`. */
    private static native void insets(int left, int top, int right, int bottom, int buttons);

    /** main.cpp: the answer to the question for the microphone: 1 allowed, 0 not allowed, -1 the system dropped the question. */
    private static native void microphoneAnswer(int granted);

    private static final int PICK = 1;
    /** The picker starts where this file is: in Downloads, then at the last choice. Android 10 does not remember the place itself. */
    private static Uri last = DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", "primary:Download");
    private static int copies;

    private PopupWindow buttons;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (state == null) {
            openFrom(getIntent());
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        openFrom(intent);
    }

    @Override
    public void onAttachedToWindow() {
        super.onAttachedToWindow();
        View decor = getWindow().getDecorView();
        decor.post(this::showButtons);
        decor.addOnLayoutChangeListener((v, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> {
            if (right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop) {
                decor.post(this::showButtons); // the insets of the new size are known now
            }
        });
    }

    @Override
    public void onConfigurationChanged(Configuration config) {
        super.onConfigurationChanged(config);
        getWindow().getDecorView().post(this::showButtons); // the edges of the screen are elsewhere
    }

    @Override
    protected void onDestroy() {
        hideButtons();
        super.onDestroy();
    }

    /** The engine draws the window itself, so the buttons are a small window of their own over it. */
    private void showButtons() {
        hideButtons();
        View decor = getWindow().getDecorView();
        if (isFinishing() || isDestroyed() || decor.getWindowToken() == null) {
            return;
        }
        LinearLayout row = new LinearLayout(this);
        row.addView(button("Open", "Open a .glb file", v -> pick()));
        row.addView(button("Panel", "Settings and information", v -> togglePanel()));
        row.measure(View.MeasureSpec.UNSPECIFIED, View.MeasureSpec.UNSPECIFIED);
        buttons = new PopupWindow(row, ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        int gap = dp(8), left = 0, top = 0, right = 0, bottom = 0;
        WindowInsets insets = decor.getRootWindowInsets();
        if (insets != null) { // status bar, navigation bar and a camera cut-out
            left = insets.getSystemWindowInsetLeft();
            top = insets.getSystemWindowInsetTop();
            right = insets.getSystemWindowInsetRight();
            bottom = insets.getSystemWindowInsetBottom();
        }
        buttons.setClippingEnabled(false); // the offsets count from the edges of the screen
        buttons.showAtLocation(decor, Gravity.TOP | Gravity.RIGHT, right + gap, top + gap);
        insets(left, top, right, bottom, row.getMeasuredHeight() + 2 * gap);
        row.post(() -> { // scripts/ci/android_app.py reads it
            for (int i = 0; i < row.getChildCount(); ++i) {
                Button b = (Button) row.getChildAt(i);
                int[] at = new int[2];
                b.getLocationOnScreen(at);
                Log.i("engine", "viewer: button " + at[0] + " " + at[1] + " " + b.getWidth() + " " + b.getHeight() + " " + b.getText());
            }
        });
    }

    private Button button(String text, String description, View.OnClickListener action) {
        Button b = new Button(this);
        b.setText(text);
        b.setContentDescription(description);
        b.setMinimumHeight(dp(48));
        b.setMinimumWidth(dp(64));
        b.setOnClickListener(action);
        return b;
    }

    private int dp(int size) {
        return Math.round(size * getResources().getDisplayMetrics().density);
    }

    private void hideButtons() {
        if (buttons != null) {
            buttons.dismiss();
            buttons = null;
        }
    }

    private void pick() {
        // No type filter: most apps and drives do not know the type of a .glb file.
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI, last);
        try {
            startActivityForResult(intent, PICK);
        } catch (ActivityNotFoundException e) {
            message("This device has no file picker");
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == PICK && result == RESULT_OK && data != null && data.getData() != null) {
            last = data.getData();
            open(last);
        }
    }

    /** The audio library asks (engine/audio/system/PermissionAndroid.cpp), and nobody else does. */
    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        int at = Arrays.asList(permissions).indexOf(Manifest.permission.RECORD_AUDIO);
        microphoneAnswer(at < 0 ? -1 : results[at] == PackageManager.PERMISSION_GRANTED ? 1 : 0);
    }

    private void openFrom(Intent intent) {
        if (intent != null && Intent.ACTION_VIEW.equals(intent.getAction()) && intent.getData() != null) {
            open(intent.getData());
        }
    }

    private void open(Uri uri) {
        File target = new File(getCacheDir(), "opened-" + copies++ + ".glb");
        new Thread(() -> {
            String name = "the file";
            try {
                name = nameOf(uri);
                copy(uri, target);
                opened(target.getPath(), name);
            } catch (IOException | RuntimeException e) { // RuntimeException: what a foreign provider throws, SecurityException too
                target.delete();
                Log.w("engine", "viewer: cannot read " + name, e);
                message("Cannot read " + name);
            }
        }, "open").start();
    }

    private String nameOf(Uri uri) {
        try (Cursor c = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && c.getString(0) != null) {
                return c.getString(0);
            }
        }
        return uri.getLastPathSegment() != null ? uri.getLastPathSegment() : "the file";
    }

    private void copy(Uri uri, File target) throws IOException {
        try (InputStream in = getContentResolver().openInputStream(uri); OutputStream out = new FileOutputStream(target)) {
            if (in == null) {
                throw new IOException("no stream");
            }
            byte[] buffer = new byte[1 << 16];
            for (int n; (n = in.read(buffer)) > 0; ) {
                out.write(buffer, 0, n);
            }
        }
    }

    /** A short note at the bottom of the screen; any thread. main.cpp calls it too. */
    void message(String text) {
        runOnUiThread(() -> Toast.makeText(this, text, Toast.LENGTH_LONG).show());
    }
}
