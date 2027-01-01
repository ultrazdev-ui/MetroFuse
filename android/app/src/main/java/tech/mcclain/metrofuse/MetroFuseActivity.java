package tech.mcclain.metrofuse;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import org.libsdl.app.SDLActivity;

public class MetroFuseActivity extends SDLActivity {
    public static final int REQ_ROM = 1001;
    public static final int REQ_BIOS = 1002;
    public static final int REQ_IMPORT_SAVE = 1003;
    public static final int REQ_IMPORT_STATE = 1004;
    public static final int REQ_EXPORT_SAVE = 1005;
    public static final int REQ_EXPORT_STATE = 1006;

    private static MetroFuseActivity sInstance;
    private static String sPendingExportSrc;

    public static native void nativeOnFilePicked(int reqCode, String path);
    public static native void nativeOnFilePickError(int reqCode, String error);

    @Override
    protected void onCreate(android.os.Bundle savedInstanceState) {
        sInstance = this;
        super.onCreate(savedInstanceState);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        }
        applyImmersiveMode();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) applyImmersiveMode();
    }

    private void applyImmersiveMode() {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                getWindow().setDecorFitsSystemWindows(false);
                WindowInsetsController c = getWindow().getInsetsController();
                if (c != null) {
                    c.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
                    c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                }
            } else {
                getWindow().getDecorView().setSystemUiVisibility(
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                );
            }
        } catch (Exception ignored) {
        }
    }

    @Override
    protected void onDestroy() {
        if (sInstance == this) sInstance = null;
        super.onDestroy();
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {
            "SDL3",
            "main"
        };
    }

    // Unified SAF document picker called from C++ (SDL thread).
    public static void openFilePicker(final int reqCode) {
        final MetroFuseActivity act = sInstance;
        if (act == null) return;
        act.runOnUiThread(() -> {
            try {
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("*/*");
                act.startActivityForResult(intent, reqCode);
            } catch (Exception e) {
                nativeOnFilePickError(reqCode, "No se pudo abrir el selector de archivos: " + e.getMessage());
            }
        });
    }

    // Backward-compatible wrapper used for ROM selection.
    public static void openRomPicker() {
        openFilePicker(REQ_ROM);
    }

    // Unified SAF document creator for exporting saves (.sav) or states (.mfst).
    public static void exportFilePicker(final int reqCode, final String suggestedName, final String srcPath) {
        final MetroFuseActivity act = sInstance;
        if (act == null) return;
        sPendingExportSrc = srcPath;
        act.runOnUiThread(() -> {
            try {
                Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("application/octet-stream");
                intent.putExtra(Intent.EXTRA_TITLE, suggestedName);
                act.startActivityForResult(intent, reqCode);
            } catch (Exception e) {
                nativeOnFilePickError(reqCode, "No se pudo abrir el diálogo para guardar: " + e.getMessage());
            }
        });
    }

    // Short tactile tick for on-screen touch buttons.
    public static void vibrateTap() {
        final MetroFuseActivity act = sInstance;
        if (act == null) return;
        try {
            Vibrator v = (Vibrator) act.getSystemService(Context.VIBRATOR_SERVICE);
            if (v == null || !v.hasVibrator()) return;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                v.vibrate(VibrationEffect.createOneShot(12, 80));
            } else {
                v.vibrate(12);
            }
        } catch (Exception ignored) {
        }
    }

    // Synchronous HTTPS/HTTP request called from native worker threads (RetroAchievements).
    // Returns String[3]: { statusCodeAsString, bodyOrEmpty, errorOrEmpty }.
    public static String[] httpRequest(String urlStr, String postData, String contentType, String userAgent) {
        HttpURLConnection conn = null;
        try {
            URL url = new URL(urlStr);
            conn = (HttpURLConnection) url.openConnection();
            conn.setConnectTimeout(10000);
            conn.setReadTimeout(20000);
            conn.setInstanceFollowRedirects(true);
            conn.setRequestProperty("User-Agent",
                (userAgent != null && !userAgent.isEmpty()) ? userAgent : "MetroFuse/1.12.2 (Android)");
            conn.setRequestProperty("Accept", "application/json, */*");

            if (postData != null && !postData.isEmpty()) {
                conn.setRequestMethod("POST");
                conn.setDoOutput(true);
                conn.setRequestProperty("Content-Type",
                    (contentType != null && !contentType.isEmpty()) ? contentType : "application/x-www-form-urlencoded");
                byte[] bytes = postData.getBytes("UTF-8");
                conn.setFixedLengthStreamingMode(bytes.length);
                try (OutputStream os = conn.getOutputStream()) {
                    os.write(bytes);
                    os.flush();
                }
            } else {
                conn.setRequestMethod("GET");
            }

            int code = conn.getResponseCode();
            InputStream is = (code >= 400) ? conn.getErrorStream() : conn.getInputStream();
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            if (is != null) {
                try (InputStream stream = is) {
                    byte[] buf = new byte[16 * 1024];
                    int n;
                    while ((n = stream.read(buf)) >= 0) {
                        out.write(buf, 0, n);
                    }
                }
            }
            return new String[] { String.valueOf(code), out.toString("UTF-8"), "" };
        } catch (Exception e) {
            String msg = e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
            android.util.Log.e("MetroFuse", "HTTP error for " + urlStr + ": " + msg, e);
            return new String[] { "0", "", msg };
        } finally {
            if (conn != null) conn.disconnect();
        }
    }

    private String targetFilename(int reqCode) {
        switch (reqCode) {
            case REQ_BIOS: return "selected_bios.bin";
            case REQ_IMPORT_SAVE: return "imported_save.sav";
            case REQ_IMPORT_STATE: return "imported_state.mfst";
            default: return "selected_rom.gba";
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode < REQ_ROM || requestCode > REQ_EXPORT_STATE) return;
        if (resultCode != Activity.RESULT_OK || data == null) return;
        final Uri uri = data.getData();
        if (uri == null) return;

        if (requestCode == REQ_EXPORT_SAVE || requestCode == REQ_EXPORT_STATE) {
            final String srcPath = sPendingExportSrc;
            sPendingExportSrc = null;
            if (srcPath == null || srcPath.isEmpty()) return;
            new Thread(() -> {
                try (java.io.FileInputStream fis = new java.io.FileInputStream(srcPath);
                     OutputStream os = getContentResolver().openOutputStream(uri)) {
                    if (os == null) throw new Exception("No se pudo escribir en la ubicación elegida.");
                    byte[] buf = new byte[64 * 1024];
                    int n;
                    while ((n = fis.read(buf)) >= 0) {
                        os.write(buf, 0, n);
                    }
                    nativeOnFilePicked(requestCode, srcPath);
                } catch (Exception e) {
                    nativeOnFilePickError(requestCode, "Error al exportar: " + e.getMessage());
                }
            }).start();
            return;
        }

        final String outName = targetFilename(requestCode);
        new Thread(() -> {
            try {
                File dir = getExternalFilesDir(null);
                if (dir == null) dir = getFilesDir();
                if (!dir.exists()) dir.mkdirs();
                File out = new File(dir, outName);

                try (InputStream in = getContentResolver().openInputStream(uri);
                     FileOutputStream fos = new FileOutputStream(out, false)) {
                    if (in == null) throw new Exception("No se pudo leer el archivo seleccionado.");
                    byte[] buf = new byte[64 * 1024];
                    int n;
                    while ((n = in.read(buf)) >= 0) {
                        fos.write(buf, 0, n);
                    }
                }
                nativeOnFilePicked(requestCode, out.getAbsolutePath());
            } catch (Exception e) {
                nativeOnFilePickError(requestCode, "Error al abrir el archivo: " + e.getMessage());
            }
        }).start();
    }
}
