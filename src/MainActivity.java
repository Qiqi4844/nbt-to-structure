package com.cvzsfb.structure;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.graphics.drawable.ColorDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.MediaStore;
import android.util.Base64;
import android.view.ViewGroup;
import android.view.animation.DecelerateInterpolator;
import android.webkit.JavascriptInterface;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebSettings;
import android.webkit.WebViewClient;
import android.webkit.WebView;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.OutputStream;

/**
 * 安卓外壳：内置网页界面（assets/index.html），与网页版／exe 完全同源。
 * 与页面约定：AndroidBridge.saveFile / pickFolder / hasFolder / saveToFolder / openUrl
 */
public class MainActivity extends Activity {

    private WebView web;
    private boolean webShown = false;
    private ValueCallback<Uri[]> fileCb;
    private static final int REQ_FILE = 4001, REQ_TREE = 4002;
    private Uri outTree = null;

    @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (getResources().getConfiguration().smallestScreenWidthDp < 600) {
            setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);
        }
        FrameLayout root = new FrameLayout(this);
        root.setLayoutParams(new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        /* 窗口底色跟页面一致，启动时不会先闪一下白/黑 */
        getWindow().setBackgroundDrawable(new ColorDrawable(0xFF111419));
        if (Build.VERSION.SDK_INT >= 21) getWindow().setStatusBarColor(0xFF111419);

        web = new WebView(this);
        web.setBackgroundColor(0xFF111419);
        /* 先透明：等首帧真正画好再淡入。WebView 第一次排版有个几十毫秒的"理顺"过程，
           露在外面就会看到页面抽一下；盖在透明后面就看不见了。 */
        web.setAlpha(0f);
        web.setOverScrollMode(WebView.OVER_SCROLL_NEVER);
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setAllowFileAccess(true);
        s.setAllowContentAccess(true);
        s.setAllowFileAccessFromFileURLs(true);
        s.setAllowUniversalAccessFromFileURLs(true);
        s.setLoadWithOverviewMode(false);
        s.setUseWideViewPort(false);
        s.setSupportZoom(false);
        s.setTextZoom(100);
        s.setCacheMode(WebSettings.LOAD_NO_CACHE);
        web.addJavascriptInterface(new Bridge(), "AndroidBridge");
        web.setWebChromeClient(new WebChromeClient() {
            @Override
            public boolean onShowFileChooser(WebView v, ValueCallback<Uri[]> cb, FileChooserParams params) {
                if (fileCb != null) fileCb.onReceiveValue(null);
                fileCb = cb;
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                i.addCategory(Intent.CATEGORY_OPENABLE);
                i.setType("*/*");
                if (params != null && params.getMode() == FileChooserParams.MODE_OPEN_MULTIPLE) {
                    i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
                }
                String[] acc = params == null ? null : params.getAcceptTypes();
                if (acc != null && acc.length > 0) {
                    StringBuilder sb = new StringBuilder();
                    for (String a : acc) {
                        for (String part : a.split(",")) {
                            String e = part.split(";")[0].trim();
                            if (e.isEmpty()) continue;
                            if (sb.length() > 0) sb.append(",");
                            if (e.startsWith(".")) sb.append("application/octet-stream");
                            else sb.append(e);
                        }
                    }
                }
                try {
                    startActivityForResult(i, REQ_FILE);
                } catch (Exception e) {
                    fileCb = null;
                    return false;
                }
                return true;
            }
        });
        root.addView(web, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        setContentView(root);

        web.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageCommitVisible(WebView v, String url) {
                v.postDelayed(MainActivity.this::revealWeb, 30);
            }
            @Override
            public void onPageFinished(WebView v, String url) {
                v.postDelayed(MainActivity.this::revealWeb, 220);
            }
        });

        web.loadUrl("file:///android_asset/index.html");
        web.postDelayed(this::revealWeb, 2500);   /* 兜底：万一页面没回调，也别一直透明 */
    }

    /* 页面首帧就绪后淡入（只做一次） */
    private void revealWeb() {
        if (webShown || web == null) return;
        webShown = true;
        web.animate().alpha(1f).setDuration(170)
            .setInterpolator(new DecelerateInterpolator(1.5f)).start();
    }

    @Override
    public void onBackPressed() {
        // 1) 软键盘开着时，先收键盘（不然一按返回就把正在编辑的框关掉，像“点一下就退出去”）
        InputMethodManager imm = (InputMethodManager) getSystemService(INPUT_METHOD_SERVICE);
        if (imm != null && imm.isAcceptingText() && web != null) {
            imm.hideSoftInputFromWindow(web.getWindowToken(), 0);
            return;
        }
        // 2) 再让页面关掉打开着的弹窗（改值框/设置/关于/模式菜单），都没有才退出
        if (web != null) {
            web.evaluateJavascript("(window.__onBack&&window.__onBack())?'1':'0'", value -> {
                if (!"\"1\"".equals(value) && !"1".equals(value)) finish();
            });
        } else {
            finish();
        }
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req == REQ_FILE) {
            Uri[] out = null;
            if (res == RESULT_OK && data != null) {
                if (data.getClipData() != null) {
                    int n = data.getClipData().getItemCount();
                    out = new Uri[n];
                    for (int i = 0; i < n; i++) out[i] = data.getClipData().getItemAt(i).getUri();
                } else if (data.getData() != null) {
                    out = new Uri[]{data.getData()};
                }
            }
            if (fileCb != null) {
                fileCb.onReceiveValue(out);
                fileCb = null;
            }
        } else if (req == REQ_TREE) {
            if (res == RESULT_OK && data != null && data.getData() != null) {
                outTree = data.getData();
                try {
                    getContentResolver().takePersistableUriPermission(outTree,
                            Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
                } catch (Exception ignore) {}
            }
            web.post(() -> web.evaluateJavascript("window.__onFolderPicked && window.__onFolderPicked()", null));
        }
    }

    /* ---------- 与页面的桥 ---------- */
    public class Bridge {

        @JavascriptInterface
        public void saveFile(String name, String b64) {
            final String fname = safe(name);
            try {
                byte[] bytes = Base64.decode(b64, Base64.DEFAULT);
                String where;
                if (Build.VERSION.SDK_INT >= 29) {
                    ContentValues cv = new ContentValues();
                    cv.put(MediaStore.Downloads.DISPLAY_NAME, fname);
                    cv.put(MediaStore.Downloads.MIME_TYPE, mimeOf(fname));
                    cv.put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS);
                    Uri uri = getContentResolver().insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, cv);
                    if (uri == null) throw new Exception("无法写入下载目录");
                    OutputStream os = getContentResolver().openOutputStream(uri);
                    os.write(bytes);
                    os.close();
                    where = "下载/" + fname;
                } else {
                    File dir = getExternalFilesDir(null);
                    File f = new File(dir, fname);
                    FileOutputStream fo = new FileOutputStream(f);
                    fo.write(bytes);
                    fo.close();
                    where = f.getAbsolutePath();
                }
                toast("已保存：" + where);
            } catch (Exception e) {
                toast("保存失败：" + e.getMessage());
            }
        }

        @JavascriptInterface
        public void pickFolder() {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                    | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            try {
                startActivityForResult(i, REQ_TREE);
            } catch (Exception e) {
                toast("打不开文件夹选择器");
            }
        }

        @JavascriptInterface
        public boolean hasFolder() {
            return outTree != null;
        }

        @JavascriptInterface
        public boolean saveToFolder(String name, String b64) {
            if (outTree == null) return false;
            try {
                byte[] bytes = Base64.decode(b64, Base64.DEFAULT);
                Uri doc = DocumentsContract.createDocument(getContentResolver(), outTree,
                        mimeOf(name), safe(name));
                if (doc == null) throw new Exception("无法创建文件");
                OutputStream os = getContentResolver().openOutputStream(doc);
                os.write(bytes);
                os.close();
                return true;
            } catch (Exception e) {
                toast("写入失败：" + e.getMessage());
                return false;
            }
        }

        @JavascriptInterface
        public void openUrl(String url) {
            try {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
            } catch (Exception e) {
                toast("没有能打开链接的浏览器");
            }
        }

        @JavascriptInterface
        public void toastMsg(String s) {
            toast(s);
        }
    }

    private String mimeOf(String name) {
        String n = name.toLowerCase();
        if (n.endsWith(".mcstructure") || n.endsWith(".mcpack") || n.endsWith(".zip")) {
            return "application/octet-stream";
        }
        if (n.endsWith(".txt")) return "text/plain";
        return "application/octet-stream";
    }

    private String safe(String n) {
        String s = n == null ? "file" : n.replaceAll("[\\\\/:*?\"<>|]", "_");
        return s.isEmpty() ? "file" : s;
    }

    private void toast(final String s) {
        runOnUiThread(() -> Toast.makeText(MainActivity.this, s, Toast.LENGTH_LONG).show());
    }
}
