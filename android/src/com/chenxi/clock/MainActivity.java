package com.chenxi.clock;

import android.app.Activity;
import android.Manifest;
import android.app.AlertDialog;
import android.content.pm.PackageManager;
import android.location.Address;
import android.location.Geocoder;
import android.location.Location;
import android.location.LocationManager;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.icu.util.ChineseCalendar;
import android.net.Uri;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.text.Editable;
import android.text.TextWatcher;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.ListView;
import android.widget.NumberPicker;
import android.widget.ScrollView;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Calendar;
import java.util.Locale;
import java.util.Random;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public class MainActivity extends Activity {

    private static final String PREFS = "chenxi_native_prefs";
    private static final String[] WEEKDAYS = {"", "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};
    private static final String[] LUNAR_MONTHS = {
        "正月", "二月", "三月", "四月", "五月", "六月",
        "七月", "八月", "九月", "十月", "冬月", "腊月"
    };
    private static final String[] LUNAR_DAYS = {
        "", "初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
        "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
        "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十"
    };

    private static final String[][] PRESET_CITIES = {
        {"上海", "31.2304", "121.4737"},
        {"北京", "39.9042", "116.4074"},
        {"杭州", "30.2741", "120.1551"},
        {"深圳", "22.5431", "114.0579"},
        {"成都", "30.5728", "104.0668"},
        {"广州", "23.1291", "113.2644"},
        {"南京", "32.0603", "118.7969"},
        {"东京", "35.6762", "139.6503"},
        {"新加坡", "1.3521", "103.8198"}
    };

    private static final String[][] FALLBACK_QUOTES = {
        {"醉后不知天在水，满船清梦压星河。", "《题龙阳县青草湖》· 唐温如"},
        {"行到水穷处，坐看云起时。", "《终南别业》· 王维"},
        {"人间有味是清欢。", "《浣溪沙》· 苏轼"},
        {"慢品人间烟火色，闲观万事岁月长。", "浮生札记"},
        {"万物之中，希望最美；最美之物，永不凋零。", "《肖申克的救赎》"},
        {"须知少日拏云志，曾许人间第一流。", "《题画》· 吴庆坻"},
        {"时光恰好，微风不燥，愿你眼中有光。", "拾光集"}
    };

    // Themes: 0 = 宣纸晨光, 1 = 青瓷晴岚, 2 = 暮色琥珀, 3 = 纯黑省电 (OLED)
    private static final String[] THEME_NAMES = {
        "宣纸晨光（浅色纸感）",
        "青瓷晴岚（清透浅色）",
        "暮色琥珀（沉静暖暗）",
        "纯黑省电（OLED 纯黑）",
        "自适应自动夜间（昼宣纸 / 夜暮色）",
        "自适应自动夜间（昼宣纸 / 夜纯黑）"
    };

    private SharedPreferences prefs;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final ExecutorService executor = Executors.newSingleThreadExecutor();
    private final Random random = new Random();

    // Theme & Auto Night State
    // themeIndex: 0=paper, 1=celadon, 2=dusk, 3=oled
    // autoNightMode: 0=manual, 1=auto(paper/dusk), 2=auto(paper/oled)
    private int themeIndex = 2;
    private int autoNightMode = 0;
    private int lastResolvedTheme = -1;
    private boolean powerSaveMode = false;
    private boolean use24Hour = true;
    private boolean showSeconds = true;
    private boolean showLunar = true;
    private boolean showWeather = true;
    private boolean showQuote = true;
    private boolean showBattery = true;
    private boolean minimalPowerSave = false;
    private int oledBrightnessLevel = 0; // 0=低(0.12), 1=中(0.35), 2=系统自动
    private static class CityRecord {
        final String country, admin, name, lat, lon, sub;
        final boolean online;
        CityRecord(String country, String admin, String name, String lat, String lon, String sub, boolean online) {
            this.country = country;
            this.admin = admin;
            this.name = name;
            this.lat = lat;
            this.lon = lon;
            this.sub = sub;
            this.online = online;
        }
        String fullLabel() {
            if (country != null && country.equals("中国") && admin != null && admin.length() > 0) {
                return admin + " · " + name;
            }
            if (country != null && country.length() > 0) {
                return country + " · " + name;
            }
            return name;
        }
    }

    private final List<CityRecord> cityDb = new ArrayList<>();
    private final ExecutorService searchExecutor = Executors.newSingleThreadExecutor();
    private static final int REQ_LOC_PERM = 2040;
    private int locMode = 0; // 0 = Auto IP, 1 = Manual, 2 = Precise GPS
    private boolean gpsPrompted = false;
    private String gpsCityName = "";
    private String gpsLat = "";
    private String gpsLon = "";
    private boolean autoIp = true;
    private String manualCityName = "北京市";
    private String manualCityLabel = "北京 · 北京市";
    private String manualLat = "39.9042";
    private String manualLon = "116.4074";
    private boolean toolbarVisible = true;
    private int lastMinuteDrift = -1;

    // Pomodoro State
    private boolean pomoActive = false;
    private boolean pomoRunning = false;
    private boolean pomoIsBreak = false;
    private long pomoDurationMs = 25 * 60 * 1000L;
    private long pomoRemainingMs = 25 * 60 * 1000L;
    private long pomoEndMs = 0L;

    private String weatherText = "天气加载中…";
    private String quoteText = "慢品人间烟火色，闲观万事岁月长。";
    private String quoteSource = "—— 浮生札记";
    private int batteryPct = -1;
    private boolean batteryCharging = false;

    // Views
    private FrameLayout rootLayout;
    private LinearLayout topBar;
    private LinearLayout centerStage;
    private LinearLayout dateRow;
    private LinearLayout clockRow;
    private LinearLayout secCol;
    private FrameLayout minuteTrack;
    private View minuteFill;
    private TextView brandTitle;
    private TextView tvBrightness;
    private TextView btnPowerSave;
    private TextView btnMenu;
    private TextView tvDate;
    private TextView tvWeekday;
    private TextView tvLunar;
    private TextView tvTimeHM;
    private TextView tvPeriod;
    private TextView tvSeconds;
    private TextView tvPomodoro;
    private TextView tvInfoPill;
    private TextView tvLocStatus;
    private long lastResumeRefreshMs = 0L;
    private TextView tvQuote;
    private TextView tvQuoteSource;
    private TextView tvHint;
    private TextView tvCredit;

    private final Runnable clockTicker = new Runnable() {
        @Override
        public void run() {
            updateClockUI();
            long now = System.currentTimeMillis();
            long delay = 1000L - (now % 1000L) + 15L;
            handler.postDelayed(this, delay);
        }
    };

    private final Runnable hideToolbarTask = new Runnable() {
        @Override
        public void run() {
            if (powerSaveMode && toolbarVisible) {
                toolbarVisible = false;
                topBar.animate().alpha(0f).setDuration(300).withEndAction(new Runnable() {
                    @Override
                    public void run() {
                        if (!toolbarVisible) topBar.setVisibility(View.INVISIBLE);
                    }
                }).start();
                tvHint.animate().alpha(0f).setDuration(300).start();
            }
        }
    };

    private final Runnable weatherRefreshTask = new Runnable() {
        @Override
        public void run() {
            fetchWeatherAsync(false);
            handler.postDelayed(this, 5 * 60 * 1000L);
        }
    };

    private final BroadcastReceiver batteryReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            int level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
            int scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, -1);
            int status = intent.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
            if (level >= 0 && scale > 0) {
                batteryPct = Math.round((level * 100f) / scale);
            }
            batteryCharging = (status == BatteryManager.BATTERY_STATUS_CHARGING
                || status == BatteryManager.BATTERY_STATUS_FULL);
            updateInfoPill();
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
        loadCityDbFromAssets();
        loadPrefs();

        Window window = getWindow();
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            WindowManager.LayoutParams lp = window.getAttributes();
            lp.layoutInDisplayCutoutMode =
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            window.setAttributes(lp);
        }

        buildUI();
        applyThemeAndMode();
        applyClockSizing();
        applyBrightness();
        applyImmersiveMode();
        updateClockUI();

        registerReceiver(batteryReceiver, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        handler.post(clockTicker);
        handler.postDelayed(weatherRefreshTask, 400);
        fetchQuoteAsync(false);
        maybeShowGpsSoftPrompt();
    }

    private void loadPrefs() {
        themeIndex = prefs.getInt("themeIndex", 2);
        autoNightMode = prefs.getInt("autoNightMode", 0);
        powerSaveMode = prefs.getBoolean("powerSaveMode", false);
        use24Hour = prefs.getBoolean("use24Hour", true);
        showSeconds = prefs.getBoolean("showSeconds", true);
        showLunar = prefs.getBoolean("showLunar", true);
        showWeather = prefs.getBoolean("showWeather", true);
        showQuote = prefs.getBoolean("showQuote", true);
        showBattery = prefs.getBoolean("showBattery", true);
        minimalPowerSave = prefs.getBoolean("minimalPowerSave", false);
        oledBrightnessLevel = prefs.getInt("oledBrightnessLevel", 0);
        if (!prefs.getBoolean("geoDefaultV222", false)) {
            autoIp = true;
            locMode = 0;
            prefs.edit().putBoolean("autoIp", true).putInt("locMode", 0).putBoolean("geoDefaultV222", true).apply();
        } else {
            autoIp = prefs.getBoolean("autoIp", true);
            locMode = prefs.getInt("locMode", autoIp ? 0 : 1);
        }
        gpsPrompted = prefs.getBoolean("gpsPrompted", false);
        gpsCityName = prefs.getString("gpsCityName", "");
        gpsLat = prefs.getString("gpsLat", "");
        gpsLon = prefs.getString("gpsLon", "");
        manualCityName = prefs.getString("manualCityName", "北京市");
        manualCityLabel = prefs.getString("manualCityLabel", manualCityName);
        manualLat = prefs.getString("manualLat", "39.9042");
        manualLon = prefs.getString("manualLon", "116.4074");
        String cachedWeather = prefs.getString("cachedWeather", null);
        if (cachedWeather != null) weatherText = cachedWeather;
    }

    private void savePrefs() {
        prefs.edit()
            .putInt("themeIndex", themeIndex)
            .putInt("autoNightMode", autoNightMode)
            .putBoolean("powerSaveMode", powerSaveMode)
            .putBoolean("use24Hour", use24Hour)
            .putBoolean("showSeconds", showSeconds)
            .putBoolean("showLunar", showLunar)
            .putBoolean("showWeather", showWeather)
            .putBoolean("showQuote", showQuote)
            .putBoolean("showBattery", showBattery)
            .putBoolean("minimalPowerSave", minimalPowerSave)
            .putInt("oledBrightnessLevel", oledBrightnessLevel)
            .putBoolean("autoIp", locMode == 0)
            .putInt("locMode", locMode)
            .putBoolean("gpsPrompted", gpsPrompted)
            .putString("gpsCityName", gpsCityName)
            .putString("gpsLat", gpsLat)
            .putString("gpsLon", gpsLon)
            .putString("manualCityName", manualCityName)
            .putString("manualCityLabel", manualCityLabel)
            .putString("manualLat", manualLat)
            .putString("manualLon", manualLon)
            .apply();
    }

    private int dp(float v) {
        return Math.round(TypedValue.applyDimension(
            TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()));
    }

    private GradientDrawable makePill(int bgColor, int strokeColor, float radiusDp) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(bgColor);
        d.setCornerRadius(dp(radiusDp));
        if (strokeColor != Color.TRANSPARENT) {
            d.setStroke(Math.max(1, dp(1)), strokeColor);
        }
        return d;
    }

    private TextView makeTopButton(String text) {
        TextView btn = new TextView(this);
        btn.setText(text);
        btn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13.5f);
        btn.setGravity(Gravity.CENTER);
        btn.setPadding(dp(15), dp(8), dp(15), dp(8));
        btn.setMinHeight(dp(38));
        btn.setClickable(true);
        btn.setFocusable(true);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = dp(8);
        btn.setLayoutParams(lp);
        return btn;
    }

    private int resolveActiveTheme() {
        if (powerSaveMode) return 3;
        if (autoNightMode == 1 || autoNightMode == 2) {
            int hr = Calendar.getInstance().get(Calendar.HOUR_OF_DAY);
            boolean isDay = (hr >= 6 && hr < 19);
            if (isDay) return 0; // 宣纸晨光
            return (autoNightMode == 2) ? 3 : 2; // 夜纯黑 or 夜暮色
        }
        return themeIndex;
    }

    private void buildUI() {
        rootLayout = new FrameLayout(this);
        rootLayout.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                if (powerSaveMode) {
                    toggleToolbar();
                }
            }
        });

        // Top toolbar
        topBar = new LinearLayout(this);
        topBar.setOrientation(LinearLayout.HORIZONTAL);
        topBar.setGravity(Gravity.CENTER_VERTICAL);
        topBar.setPadding(dp(18), dp(18), dp(18), dp(10));
        FrameLayout.LayoutParams topLp = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP);
        rootLayout.addView(topBar, topLp);

        brandTitle = new TextView(this);
        brandTitle.setText("晨夕时钟");
        brandTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15.5f);
        brandTitle.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        LinearLayout.LayoutParams brandLp = new LinearLayout.LayoutParams(
            0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        topBar.addView(brandTitle, brandLp);

        tvBrightness = makeTopButton("亮度:低");
        tvBrightness.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                oledBrightnessLevel = (oledBrightnessLevel + 1) % 3;
                savePrefs();
                applyBrightness();
                updateBrightnessLabel();
                scheduleToolbarHide();
            }
        });
        topBar.addView(tvBrightness);

        btnPowerSave = makeTopButton("省电");
        btnPowerSave.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                powerSaveMode = !powerSaveMode;
                savePrefs();
                applyThemeAndMode();
                applyBrightness();
                if (powerSaveMode) {
                    Toast.makeText(MainActivity.this, "已开启纯黑省电模式，轻触屏幕唤出按钮", Toast.LENGTH_SHORT).show();
                    scheduleToolbarHide();
                } else {
                    showToolbarNow();
                    centerStage.setTranslationX(0f);
                    centerStage.setTranslationY(0f);
                }
            }
        });
        topBar.addView(btnPowerSave);

        btnMenu = makeTopButton("菜单");
        btnMenu.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                handler.removeCallbacks(hideToolbarTask);
                openMainMenu();
            }
        });
        topBar.addView(btnMenu);

        // Center stage
        centerStage = new LinearLayout(this);
        centerStage.setOrientation(LinearLayout.VERTICAL);
        centerStage.setGravity(Gravity.CENTER_HORIZONTAL);
        centerStage.setPadding(dp(20), dp(12), dp(20), dp(12));
        FrameLayout.LayoutParams centerLp = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER);
        rootLayout.addView(centerStage, centerLp);

        // Date row
        dateRow = new LinearLayout(this);
        dateRow.setOrientation(LinearLayout.HORIZONTAL);
        dateRow.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams dateRowLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        dateRowLp.bottomMargin = dp(8);
        centerStage.addView(dateRow, dateRowLp);

        tvDate = new TextView(this);
        tvDate.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        dateRow.addView(tvDate);

        tvWeekday = new TextView(this);
        tvWeekday.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        tvWeekday.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        LinearLayout.LayoutParams wkLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        wkLp.leftMargin = dp(10);
        dateRow.addView(tvWeekday, wkLp);

        tvLunar = new TextView(this);
        tvLunar.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        LinearLayout.LayoutParams luLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        luLp.leftMargin = dp(12);
        dateRow.addView(tvLunar, luLp);

        // Clock row
        clockRow = new LinearLayout(this);
        clockRow.setOrientation(LinearLayout.HORIZONTAL);
        clockRow.setGravity(Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        centerStage.addView(clockRow);

        tvTimeHM = new TextView(this);
        tvTimeHM.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
        tvTimeHM.setFontFeatureSettings("tnum");
        tvTimeHM.setIncludeFontPadding(false);
        tvTimeHM.setSingleLine(true);
        tvTimeHM.setText("00:00");
        clockRow.addView(tvTimeHM);

        secCol = new LinearLayout(this);
        secCol.setOrientation(LinearLayout.VERTICAL);
        secCol.setGravity(Gravity.START | Gravity.BOTTOM);
        LinearLayout.LayoutParams secColLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        secColLp.leftMargin = dp(8);
        secColLp.bottomMargin = dp(12);
        clockRow.addView(secCol, secColLp);

        tvPeriod = new TextView(this);
        tvPeriod.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        tvPeriod.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        tvPeriod.setLetterSpacing(0.12f);
        secCol.addView(tvPeriod);

        tvSeconds = new TextView(this);
        tvSeconds.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
        tvSeconds.setFontFeatureSettings("tnum");
        tvSeconds.setIncludeFontPadding(false);
        tvSeconds.setText("00");
        secCol.addView(tvSeconds);

        // 60-second hairline progress track
        minuteTrack = new FrameLayout(this);
        LinearLayout.LayoutParams trackLp = new LinearLayout.LayoutParams(
            dp(260), dp(2.5f));
        trackLp.topMargin = dp(14);
        trackLp.bottomMargin = dp(16);
        centerStage.addView(minuteTrack, trackLp);

        minuteFill = new View(this);
        minuteTrack.addView(minuteFill, new FrameLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT));

        // Pomodoro pill (shown only when active)
        tvPomodoro = new TextView(this);
        tvPomodoro.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15.5f);
        tvPomodoro.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        tvPomodoro.setFontFeatureSettings("tnum");
        tvPomodoro.setPadding(dp(18), dp(8), dp(18), dp(8));
        tvPomodoro.setGravity(Gravity.CENTER);
        tvPomodoro.setVisibility(View.GONE);
        tvPomodoro.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                togglePomodoroPause();
            }
        });
        tvPomodoro.setOnLongClickListener(new View.OnLongClickListener() {
            @Override
            public boolean onLongClick(View v) {
                openPomodoroDialog();
                return true;
            }
        });
        LinearLayout.LayoutParams pomoLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        pomoLp.bottomMargin = dp(14);
        centerStage.addView(tvPomodoro, pomoLp);

        // Weather + Battery pill
        tvInfoPill = new TextView(this);
        tvInfoPill.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        tvInfoPill.setPadding(dp(16), dp(8), dp(16), dp(8));
        tvInfoPill.setGravity(Gravity.CENTER);
        tvInfoPill.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                fetchWeatherAsync();
                Toast.makeText(MainActivity.this, "正在刷新天气…", Toast.LENGTH_SHORT).show();
            }
        });
        LinearLayout.LayoutParams pillLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        pillLp.bottomMargin = dp(18);
        centerStage.addView(tvInfoPill, pillLp);

        // Subtle status hint while silently revalidating IP location / weather
        tvLocStatus = new TextView(this);
        tvLocStatus.setText("正在更新位置…");
        tvLocStatus.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        tvLocStatus.setAlpha(0.75f);
        tvLocStatus.setGravity(Gravity.CENTER);
        tvLocStatus.setVisibility(View.GONE);
        LinearLayout.LayoutParams lsLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lsLp.topMargin = -dp(12);
        lsLp.bottomMargin = dp(12);
        centerStage.addView(tvLocStatus, lsLp);

        // Daily quote
        tvQuote = new TextView(this);
        tvQuote.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        tvQuote.setTypeface(Typeface.SERIF);
        tvQuote.setGravity(Gravity.CENTER);
        tvQuote.setLineSpacing(dp(4), 1.0f);
        tvQuote.setText(quoteText);
        tvQuote.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                fetchQuoteAsync(true);
            }
        });
        LinearLayout.LayoutParams quoteLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        quoteLp.leftMargin = dp(18);
        quoteLp.rightMargin = dp(18);
        centerStage.addView(tvQuote, quoteLp);

        tvQuoteSource = new TextView(this);
        tvQuoteSource.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f);
        tvQuoteSource.setGravity(Gravity.CENTER);
        tvQuoteSource.setText(quoteSource);
        LinearLayout.LayoutParams qsLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        qsLp.topMargin = dp(6);
        centerStage.addView(tvQuoteSource, qsLp);

        // Subtle bottom hint for power save mode
        tvHint = new TextView(this);
        tvHint.setText("轻触屏幕可显示 / 隐藏按钮");
        tvHint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        tvHint.setGravity(Gravity.CENTER);
        FrameLayout.LayoutParams hintLp = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
            Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        hintLp.bottomMargin = dp(16);
        rootLayout.addView(tvHint, hintLp);

        // Subtle clickable developer credit (normal mode only, hidden in OLED power-save)
        tvCredit = new TextView(this);
        tvCredit.setText("由iLyk.top 开发制作 · www.iLyk.top");
        tvCredit.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        tvCredit.setAlpha(0.68f);
        tvCredit.setGravity(Gravity.CENTER);
        tvCredit.setPadding(dp(12), dp(6), dp(12), dp(6));
        tvCredit.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                openWebsite();
            }
        });
        FrameLayout.LayoutParams creditLp = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
            Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        creditLp.bottomMargin = dp(14);
        rootLayout.addView(tvCredit, creditLp);

        setContentView(rootLayout);
    }

    private void openWebsite() {
        try {
            Intent i = new Intent(Intent.ACTION_VIEW, Uri.parse("https://www.iLyk.top"));
            startActivity(i);
        } catch (Exception e) {
            Toast.makeText(MainActivity.this, "https://www.iLyk.top", Toast.LENGTH_SHORT).show();
        }
    }

    private void applyClockSizing() {
        int widthDp = getResources().getConfiguration().screenWidthDp;
        int heightDp = getResources().getConfiguration().screenHeightDp;
        boolean isLandscape = getResources().getConfiguration().orientation == Configuration.ORIENTATION_LANDSCAPE;

        float mainSp;
        if (isLandscape) {
            mainSp = Math.min(heightDp * 0.34f, widthDp * 0.21f);
            mainSp = Math.max(70f, Math.min(164f, mainSp));
        } else {
            mainSp = Math.min(widthDp * 0.25f, heightDp * 0.16f);
            mainSp = Math.max(66f, Math.min(126f, mainSp));
        }
        tvTimeHM.setTextSize(TypedValue.COMPLEX_UNIT_SP, mainSp);
        tvSeconds.setTextSize(TypedValue.COMPLEX_UNIT_SP, mainSp * 0.30f);

        ViewGroup.LayoutParams trackLp = minuteTrack.getLayoutParams();
        trackLp.width = dp(isLandscape ? Math.min(420, widthDp * 0.52f) : Math.min(300, widthDp * 0.70f));
        minuteTrack.setLayoutParams(trackLp);
    }

    private void applyThemeAndMode() {
        int bg, primary, secondary, muted, accent, pillBg, pillBorder, trackBg;

        int activeTheme = resolveActiveTheme();
        lastResolvedTheme = activeTheme;

        if (activeTheme == 0) {
            bg = Color.parseColor("#F4F1EA");
            primary = Color.parseColor("#1D1B18");
            secondary = Color.parseColor("#5C564D");
            muted = Color.parseColor("#8A8378");
            accent = Color.parseColor("#C45D36");
            pillBg = Color.parseColor("#EAE5DA");
            pillBorder = Color.parseColor("#1F000000");
            trackBg = Color.parseColor("#18000000");
        } else if (activeTheme == 1) {
            bg = Color.parseColor("#EEF3F1");
            primary = Color.parseColor("#172422");
            secondary = Color.parseColor("#4E615D");
            muted = Color.parseColor("#7C8F8B");
            accent = Color.parseColor("#2C6F66");
            pillBg = Color.parseColor("#E1EAE6");
            pillBorder = Color.parseColor("#1F000000");
            trackBg = Color.parseColor("#18000000");
        } else if (activeTheme == 2) {
            bg = Color.parseColor("#141311");
            primary = Color.parseColor("#EFEAE0");
            secondary = Color.parseColor("#B5AEA2");
            muted = Color.parseColor("#7D776D");
            accent = Color.parseColor("#DB8950");
            pillBg = Color.parseColor("#22201C");
            pillBorder = Color.parseColor("#28FFFFFF");
            trackBg = Color.parseColor("#1FFFFFFF");
        } else {
            bg = Color.parseColor("#000000");
            primary = Color.parseColor("#E2DDD3");
            secondary = Color.parseColor("#8C867C");
            muted = Color.parseColor("#504C46");
            accent = Color.parseColor("#D4864F");
            pillBg = Color.parseColor("#000000");
            pillBorder = Color.parseColor("#26FFFFFF");
            trackBg = Color.parseColor("#1FFFFFFF");
        }

        boolean isPureBlack = (activeTheme == 3);
        rootLayout.setBackgroundColor(bg);
        getWindow().setBackgroundDrawableResource(android.R.color.black);

        brandTitle.setTextColor(isPureBlack ? muted : secondary);
        tvDate.setTextColor(secondary);
        tvWeekday.setTextColor(accent);
        tvLunar.setTextColor(muted);
        tvTimeHM.setTextColor(primary);
        tvPeriod.setTextColor(accent);
        tvSeconds.setTextColor(secondary);
        tvPomodoro.setTextColor(accent);
        tvPomodoro.setBackground(makePill(pillBg, accent, 999f));
        tvInfoPill.setTextColor(secondary);
        tvLocStatus.setTextColor(muted);
        tvInfoPill.setBackground(makePill(pillBg, pillBorder, 999f));
        tvQuote.setTextColor(isPureBlack ? secondary : primary);
        tvQuoteSource.setTextColor(muted);
        tvHint.setTextColor(muted);
        tvCredit.setTextColor(muted);
        minuteTrack.setBackgroundColor(trackBg);
        minuteFill.setBackgroundColor(accent);

        btnPowerSave.setText(powerSaveMode ? "退出省电" : "省电");
        btnPowerSave.setTextColor(powerSaveMode ? accent : primary);
        btnPowerSave.setBackground(makePill(pillBg, powerSaveMode ? accent : pillBorder, 999f));

        btnMenu.setTextColor(primary);
        btnMenu.setBackground(makePill(pillBg, pillBorder, 999f));

        tvBrightness.setTextColor(secondary);
        tvBrightness.setBackground(makePill(pillBg, pillBorder, 999f));
        tvBrightness.setVisibility(View.GONE);
        updateBrightnessLabel();

        boolean hideExtras = powerSaveMode && minimalPowerSave;
        tvLunar.setVisibility(showLunar ? View.VISIBLE : View.GONE);
        secCol.setVisibility((showSeconds || !use24Hour) ? View.VISIBLE : View.GONE);
        tvSeconds.setVisibility(showSeconds ? View.VISIBLE : View.GONE);
        minuteTrack.setVisibility(showSeconds ? View.VISIBLE : View.GONE);
        tvPomodoro.setVisibility(pomoActive ? View.VISIBLE : View.GONE);
        tvInfoPill.setVisibility((!hideExtras && (showWeather || showBattery)) ? View.VISIBLE : View.GONE);
        tvQuote.setVisibility((!hideExtras && showQuote) ? View.VISIBLE : View.GONE);
        tvQuoteSource.setVisibility((!hideExtras && showQuote) ? View.VISIBLE : View.GONE);
        tvHint.setVisibility(powerSaveMode ? View.VISIBLE : View.GONE);
        tvCredit.setVisibility(isPureBlack ? View.GONE : View.VISIBLE);
        updateInfoPill();
    }

    private void updateBrightnessLabel() {
        if (oledBrightnessLevel == 0) tvBrightness.setText("亮度:低");
        else if (oledBrightnessLevel == 1) tvBrightness.setText("亮度:中");
        else tvBrightness.setText("亮度:自动");
    }

    private void applyBrightness() {
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        lp.screenBrightness = WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE;
        getWindow().setAttributes(lp);
    }

    private void toggleToolbar() {
        if (toolbarVisible) {
            handler.removeCallbacks(hideToolbarTask);
            toolbarVisible = false;
            topBar.animate().alpha(0f).setDuration(240).withEndAction(new Runnable() {
                @Override
                public void run() {
                    if (!toolbarVisible) topBar.setVisibility(View.INVISIBLE);
                }
            }).start();
            tvHint.animate().alpha(0f).setDuration(240).start();
        } else {
            showToolbarNow();
            scheduleToolbarHide();
        }
    }

    private void showToolbarNow() {
        handler.removeCallbacks(hideToolbarTask);
        toolbarVisible = true;
        topBar.setVisibility(View.VISIBLE);
        topBar.animate().alpha(1f).setDuration(200).start();
        if (powerSaveMode) {
            tvHint.animate().alpha(1f).setDuration(200).start();
        }
    }

    private void scheduleToolbarHide() {
        handler.removeCallbacks(hideToolbarTask);
        if (powerSaveMode) {
            handler.postDelayed(hideToolbarTask, 4200L);
        }
    }

    /* =====================================================================
       Pomodoro Logic
       ===================================================================== */
    private void startPomodoro(int minutes, boolean isBreak) {
        pomoIsBreak = isBreak;
        pomoDurationMs = minutes * 60L * 1000L;
        pomoRemainingMs = pomoDurationMs;
        pomoEndMs = System.currentTimeMillis() + pomoDurationMs;
        pomoActive = true;
        pomoRunning = true;
        tvPomodoro.setVisibility(View.VISIBLE);
        updatePomodoroUI();
        Toast.makeText(this, (isBreak ? "休息倒计时 " : "番茄钟专注 ") + minutes + " 分钟已开始", Toast.LENGTH_SHORT).show();
        if (powerSaveMode) scheduleToolbarHide();
    }

    private void togglePomodoroPause() {
        if (!pomoActive) return;
        if (pomoRunning) {
            pomoRemainingMs = Math.max(0L, pomoEndMs - System.currentTimeMillis());
            pomoRunning = false;
            Toast.makeText(this, "番茄钟已暂停（长按可切换或关闭）", Toast.LENGTH_SHORT).show();
        } else {
            pomoEndMs = System.currentTimeMillis() + pomoRemainingMs;
            pomoRunning = true;
        }
        updatePomodoroUI();
    }

    private void stopPomodoro() {
        pomoActive = false;
        pomoRunning = false;
        tvPomodoro.setVisibility(View.GONE);
        Toast.makeText(this, "已关闭番茄钟", Toast.LENGTH_SHORT).show();
    }

    private void updatePomodoroUI() {
        if (!pomoActive) return;
        long rem = pomoRunning ? Math.max(0L, pomoEndMs - System.currentTimeMillis()) : pomoRemainingMs;
        if (pomoRunning && rem <= 0L) {
            pomoRunning = false;
            pomoRemainingMs = 0L;
            onPomodoroFinished();
            return;
        }
        long totalSec = (rem + 999L) / 1000L;
        long mm = totalSec / 60L;
        long ss = totalSec % 60L;
        String label = pomoIsBreak ? "休息" : "专注";
        String stateTag = pomoRunning ? "" : " · 已暂停";
        tvPomodoro.setText(String.format(Locale.US, "%s %02d:%02d%s", label, mm, ss, stateTag));
    }

    private void onPomodoroFinished() {
        try {
            Vibrator v = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
            if (v != null && v.hasVibrator()) {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    v.vibrate(VibrationEffect.createWaveform(new long[]{0, 260, 140, 260}, -1));
                } else {
                    v.vibrate(new long[]{0, 260, 140, 260}, -1);
                }
            }
        } catch (Exception ignored) {
        }

        if (!pomoIsBreak) {
            new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("番茄钟完成")
                .setMessage("本轮专注已结束，站起来活动一下、休息 5 分钟吧。")
                .setPositiveButton("开始休息 5 分钟", (d, w) -> startPomodoro(5, true))
                .setNeutralButton("再来 25 分钟", (d, w) -> startPomodoro(25, false))
                .setNegativeButton("关闭", (d, w) -> stopPomodoro())
                .show();
        } else {
            new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("休息结束")
                .setMessage("准备好了吗？继续下一轮专注吧。")
                .setPositiveButton("开始专注 25 分钟", (d, w) -> startPomodoro(25, false))
                .setNegativeButton("关闭", (d, w) -> stopPomodoro())
                .show();
        }
        updatePomodoroUI();
    }

    /* =====================================================================
       Main Menu & Sub-Dialogs
       ===================================================================== */
    private void openMainMenu() {
        String pomoStatus = pomoActive ? "（进行中）" : "";
        String autoStatus = (autoNightMode == 1) ? "（自动·夜暮色）"
            : (autoNightMode == 2 ? "（自动·夜纯黑）" : "（" + getThemeShortName(themeIndex) + "）");

        final String[] options = {
            "番茄钟" + pomoStatus,
            "主题与自动夜间 " + autoStatus,
            "切换天气城市（" + getCurrentCityLabel() + "）",
            "时钟显示设置",
            "关于 · www.iLyk.top"
        };

        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("晨夕时钟菜单")
            .setItems(options, (dialog, which) -> {
                if (which == 0) openPomodoroDialog();
                else if (which == 1) openThemeAndAutoNightDialog();
                else if (which == 2) openCityPicker();
                else if (which == 3) openSettingsDialog();
                else if (which == 4) openAboutDialog();
            })
            .setNegativeButton("关闭", (d, w) -> {
                if (powerSaveMode) scheduleToolbarHide();
            })
            .show();
    }

    private String getThemeShortName(int idx) {
        if (idx == 0) return "宣纸晨光";
        if (idx == 1) return "青瓷晴岚";
        if (idx == 2) return "暮色琥珀";
        return "纯黑省电";
    }

    private void openPomodoroDialog() {
        final String[] items = pomoActive
            ? new String[]{
                pomoRunning ? "暂停当前计时" : "继续当前计时",
                "重新开始 · 专注 25 分钟",
                "专注 45 分钟（深度学习）",
                "短专注 15 分钟",
                "休息 5 分钟",
                "关闭番茄钟"
            }
            : new String[]{
                "开始专注 25 分钟（标准番茄钟）",
                "开始专注 45 分钟（深度学习）",
                "开始短专注 15 分钟",
                "开始休息 5 分钟"
            };

        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("番茄钟")
            .setItems(items, (dialog, which) -> {
                if (pomoActive) {
                    if (which == 0) togglePomodoroPause();
                    else if (which == 1) startPomodoro(25, false);
                    else if (which == 2) startPomodoro(45, false);
                    else if (which == 3) startPomodoro(15, false);
                    else if (which == 4) startPomodoro(5, true);
                    else if (which == 5) stopPomodoro();
                } else {
                    if (which == 0) startPomodoro(25, false);
                    else if (which == 1) startPomodoro(45, false);
                    else if (which == 2) startPomodoro(15, false);
                    else if (which == 3) startPomodoro(5, true);
                }
            })
            .setNegativeButton("取消", (d, w) -> {
                if (powerSaveMode) scheduleToolbarHide();
            })
            .show();
    }

    private void openThemeAndAutoNightDialog() {
        int currentChoice;
        if (autoNightMode == 1) currentChoice = 4;
        else if (autoNightMode == 2) currentChoice = 5;
        else currentChoice = themeIndex;

        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("主题与自适应自动夜间（06:00–19:00 昼）")
            .setSingleChoiceItems(THEME_NAMES, currentChoice, (dialog, which) -> {
                if (which <= 3) {
                    autoNightMode = 0;
                    themeIndex = which;
                    powerSaveMode = (which == 3);
                } else if (which == 4) {
                    autoNightMode = 1;
                    powerSaveMode = false;
                } else if (which == 5) {
                    autoNightMode = 2;
                    powerSaveMode = false;
                }
                savePrefs();
                applyThemeAndMode();
                applyBrightness();
                dialog.dismiss();
                Toast.makeText(MainActivity.this, "已切换：" + THEME_NAMES[which], Toast.LENGTH_SHORT).show();
                if (powerSaveMode) scheduleToolbarHide();
                else showToolbarNow();
            })
            .setNegativeButton("取消", (d, w) -> {
                if (powerSaveMode) scheduleToolbarHide();
            })
            .show();
    }

    private void openAboutDialog() {
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("关于 晨夕时钟 v2.4.1")
            .setMessage("由iLyk.top 开发制作\n个人网站：https://www.iLyk.top\n\n纯原生 Android 桌面时钟，支持纯黑 OLED 省电模式、自适应自动夜间、番茄钟、IP 自动定位与手动天气、离线农历。\n\nIP 定位数据来源：IP.SB (https://ip.sb)")
            .setPositiveButton("访问 www.iLyk.top", (d, w) -> openWebsite())
            .setNegativeButton("关闭", (d, w) -> {
                if (powerSaveMode) scheduleToolbarHide();
            })
            .show();
    }

    private void openSettingsDialog() {
        final String[] items = {
            "24 小时制（关则为 12 小时制）",
            "显示秒数与进度条",
            "显示农历日期",
            "显示实时天气",
            "显示电量状态",
            "显示每日一言",
            "省电模式下极简显示（只看时间与日期）"
        };
        final boolean[] checked = {
            use24Hour, showSeconds, showLunar, showWeather, showBattery, showQuote, minimalPowerSave
        };

        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("时钟显示设置")
            .setMultiChoiceItems(items, checked, (dialog, which, isChecked) -> checked[which] = isChecked)
            .setPositiveButton("确定", (dialog, which) -> {
                use24Hour = checked[0];
                showSeconds = checked[1];
                showLunar = checked[2];
                showWeather = checked[3];
                showBattery = checked[4];
                showQuote = checked[5];
                minimalPowerSave = checked[6];
                savePrefs();
                applyThemeAndMode();
                updateClockUI();
                if (powerSaveMode) scheduleToolbarHide();
            })
            .setNegativeButton("取消", (dialog, which) -> {
                if (powerSaveMode) scheduleToolbarHide();
            })
            .show();
    }

    private void loadCityDbFromAssets() {
        cityDb.clear();
        try {
            BufferedReader br = new BufferedReader(new InputStreamReader(getAssets().open("cities.txt"), "UTF-8"));
            String line;
            while ((line = br.readLine()) != null) {
                String[] parts = line.split("\t");
                if (parts.length >= 5) {
                    cityDb.add(new CityRecord(parts[0], parts[1], parts[2], parts[3], parts[4], parts[0] + " · " + parts[1], false));
                }
            }
            br.close();
        } catch (Exception ignored) {
        }
        if (cityDb.isEmpty()) {
            for (String[] p : PRESET_CITIES) {
                cityDb.add(new CityRecord("中国", p[0], p[0], p[1], p[2], "内置城市", false));
            }
        }
    }

    private boolean hasLocationPermission() {
        return checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED
            || checkSelfPermission(Manifest.permission.ACCESS_COARSE_LOCATION) == PackageManager.PERMISSION_GRANTED;
    }

    private void maybeShowGpsSoftPrompt() {
        if (gpsPrompted || locMode != 0) return;
        handler.postDelayed(() -> {
            if (isFinishing() || isDestroyed() || gpsPrompted || locMode != 0) return;
            new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle("使用更精准的位置同步天气")
                .setMessage("开启系统精准定位后，晨夕时钟会直接将经纬度坐标传给天气接口，精准同步你所在区县的实时天气（仅用于请求天气，不会上传或保存轨迹）。选择「不了，谢谢」将继续使用 IP 自动定位。")
                .setNegativeButton("不了，谢谢", (d, w) -> {
                    gpsPrompted = true;
                    savePrefs();
                })
                .setPositiveButton("继续", (d, w) -> {
                    gpsPrompted = true;
                    savePrefs();
                    requestGpsPermissionAndEnable();
                })
                .setCancelable(true)
                .show();
        }, 650);
    }

    private void requestGpsPermissionAndEnable() {
        if (hasLocationPermission()) {
            locMode = 2;
            autoIp = false;
            savePrefs();
            updateInfoPill();
            fetchWeatherAsync(true);
            if (powerSaveMode) scheduleToolbarHide();
        } else {
            requestPermissions(new String[]{
                Manifest.permission.ACCESS_FINE_LOCATION,
                Manifest.permission.ACCESS_COARSE_LOCATION
            }, REQ_LOC_PERM);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQ_LOC_PERM) {
            boolean granted = false;
            if (grantResults != null) {
                for (int r : grantResults) {
                    if (r == PackageManager.PERMISSION_GRANTED) { granted = true; break; }
                }
            }
            if (granted) {
                locMode = 2;
                autoIp = false;
                savePrefs();
                Toast.makeText(this, "已开启精准定位同步天气", Toast.LENGTH_SHORT).show();
                fetchWeatherAsync(true);
            } else {
                locMode = 0;
                autoIp = true;
                savePrefs();
                Toast.makeText(this, "未授予精准定位权限，将继续使用 IP 自动定位", Toast.LENGTH_SHORT).show();
            }
            if (powerSaveMode) scheduleToolbarHide();
        }
    }

    private String getCurrentCityLabel() {
        if (locMode == 2) {
            return gpsCityName.length() > 0 ? ("精准 · " + gpsCityName) : "精准定位";
        }
        if (locMode == 0) {
            String cached = prefs.getString("ipCityName", "");
            return cached.length() > 0 ? ("自动 · " + cached) : "自动定位";
        }
        return manualCityLabel != null && manualCityLabel.length() > 0 ? manualCityLabel : manualCityName;
    }

    private void applyManualCitySelection(CityRecord rec) {
        locMode = 1;
        autoIp = false;
        manualCityName = rec.name;
        manualCityLabel = rec.fullLabel();
        manualLat = rec.lat;
        manualLon = rec.lon;
        savePrefs();
        weatherText = manualCityName + " · 更新中…";
        updateInfoPill();
        fetchWeatherAsync(true);
        if (powerSaveMode) scheduleToolbarHide();
    }

    private void openCityPicker() {
        // Build 3-level tree from cityDb
        final List<String> countries = new ArrayList<>();
        final Map<String, List<String>> adminMap = new LinkedHashMap<>();
        final Map<String, List<CityRecord>> cityMap = new LinkedHashMap<>();
        for (CityRecord r : cityDb) {
            if (!adminMap.containsKey(r.country)) {
                countries.add(r.country);
                adminMap.put(r.country, new ArrayList<>());
            }
            List<String> admins = adminMap.get(r.country);
            if (!admins.contains(r.admin)) admins.add(r.admin);
            String key = r.country + "|" + r.admin;
            if (!cityMap.containsKey(key)) cityMap.put(key, new ArrayList<>());
            cityMap.get(key).add(r);
        }

        final float d = getResources().getDisplayMetrics().density;
        ScrollView scrollWrap = new ScrollView(this);
        scrollWrap.setFillViewport(true);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding((int) (14 * d), (int) (8 * d), (int) (14 * d), (int) (4 * d));
        scrollWrap.addView(root, new ViewGroup.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        // 0 & 1. Compact side-by-side Precise GPS & Auto-IP buttons (saves vertical height)
        LinearLayout modeRow = new LinearLayout(this);
        modeRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams modeRowLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        modeRowLp.bottomMargin = (int) (6 * d);

        Button btnGps = new Button(this);
        btnGps.setAllCaps(false);
        btnGps.setSingleLine(true);
        btnGps.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f);
        btnGps.setPadding((int) (6 * d), (int) (4 * d), (int) (6 * d), (int) (4 * d));
        btnGps.setText(locMode == 2 ? "✓ 精准定位" : "精准定位(GPS)");
        LinearLayout.LayoutParams gpsLp = new LinearLayout.LayoutParams(0, (int) (40 * d), 1f);
        gpsLp.rightMargin = (int) (6 * d);
        modeRow.addView(btnGps, gpsLp);

        Button btnAuto = new Button(this);
        btnAuto.setAllCaps(false);
        btnAuto.setSingleLine(true);
        btnAuto.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f);
        btnAuto.setPadding((int) (6 * d), (int) (4 * d), (int) (6 * d), (int) (4 * d));
        btnAuto.setText(locMode == 0 ? "✓ IP 自动定位" : "IP 自动定位");
        LinearLayout.LayoutParams autoLp = new LinearLayout.LayoutParams(0, (int) (40 * d), 1f);
        modeRow.addView(btnAuto, autoLp);
        root.addView(modeRow, modeRowLp);

        // 2. Live search EditText
        final EditText etSearch = new EditText(this);
        etSearch.setHint("搜索全球城市 / 区县（中英文均可）…");
        etSearch.setSingleLine(true);
        etSearch.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f);
        LinearLayout.LayoutParams searchLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        searchLp.bottomMargin = (int) (8 * d);
        root.addView(etSearch, searchLp);

        // 3. Search results ListView (hidden when query is empty)
        final List<CityRecord> searchMatches = new ArrayList<>();
        final List<String> searchLabels = new ArrayList<>();
        final ArrayAdapter<String> searchAdapter = new ArrayAdapter<>(this, android.R.layout.simple_list_item_1, searchLabels);
        final ListView lvResults = new ListView(this);
        lvResults.setAdapter(searchAdapter);
        lvResults.setVisibility(View.GONE);
        LinearLayout.LayoutParams lvLp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, (int) (180 * d));
        root.addView(lvResults, lvLp);

        // 4. 3-column NumberPicker wheel container
        final LinearLayout wheelContainer = new LinearLayout(this);
        wheelContainer.setOrientation(LinearLayout.VERTICAL);

        LinearLayout headerRow = new LinearLayout(this);
        headerRow.setOrientation(LinearLayout.HORIZONTAL);
        String[] headers = {"国家 / 地区", "省 / 州", "城市 / 区县"};
        for (String h : headers) {
            TextView tv = new TextView(this);
            tv.setText(h);
            tv.setGravity(Gravity.CENTER);
            tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
            tv.setAlpha(0.75f);
            headerRow.addView(tv, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        }
        wheelContainer.addView(headerRow);

        LinearLayout pickerRow = new LinearLayout(this);
        pickerRow.setOrientation(LinearLayout.HORIZONTAL);
        final NumberPicker npCountry = new NumberPicker(this);
        final NumberPicker npAdmin = new NumberPicker(this);
        final NumberPicker npCity = new NumberPicker(this);
        NumberPicker[] nps = {npCountry, npAdmin, npCity};
        for (NumberPicker np : nps) {
            np.setDescendantFocusability(NumberPicker.FOCUS_BLOCK_DESCENDANTS);
            np.setWrapSelectorWheel(false);
            pickerRow.addView(np, new LinearLayout.LayoutParams(0, (int) (152 * d), 1f));
        }
        wheelContainer.addView(pickerRow);

        final TextView tvWheelPreview = new TextView(this);
        tvWheelPreview.setGravity(Gravity.CENTER);
        tvWheelPreview.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        tvWheelPreview.setPadding(0, (int) (4 * d), 0, (int) (4 * d));
        tvWheelPreview.setAlpha(0.88f);
        wheelContainer.addView(tvWheelPreview, new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(wheelContainer);

        // Helper to safely set NumberPicker displayed values
        final Runnable syncCityWheel = new Runnable() {
            @Override
            public void run() {
                String co = countries.get(npCountry.getValue());
                List<String> admins = adminMap.get(co);
                String ad = admins.get(npAdmin.getValue());
                List<CityRecord> cities = cityMap.get(co + "|" + ad);
                String[] cNames = new String[cities.size()];
                for (int i = 0; i < cities.size(); i++) cNames[i] = cities.get(i).name;
                npCity.setDisplayedValues(null);
                npCity.setMinValue(0);
                npCity.setMaxValue(Math.max(0, cNames.length - 1));
                npCity.setDisplayedValues(cNames);
                npCity.setValue(0);
                if (cNames.length > 0) {
                    tvWheelPreview.setText("已选：" + co + " · " + ad + " · " + cNames[0]);
                }
            }
        };

        final Runnable syncAdminWheel = new Runnable() {
            @Override
            public void run() {
                String co = countries.get(npCountry.getValue());
                List<String> admins = adminMap.get(co);
                String[] aNames = admins.toArray(new String[0]);
                npAdmin.setDisplayedValues(null);
                npAdmin.setMinValue(0);
                npAdmin.setMaxValue(Math.max(0, aNames.length - 1));
                npAdmin.setDisplayedValues(aNames);
                npAdmin.setValue(0);
                syncCityWheel.run();
            }
        };

        npCountry.setMinValue(0);
        npCountry.setMaxValue(Math.max(0, countries.size() - 1));
        npCountry.setDisplayedValues(countries.toArray(new String[0]));

        // Pre-position wheel to current manualCityName if found
        int initCo = 0, initAd = 0, initCi = 0;
        for (CityRecord r : cityDb) {
            if (r.name.equals(manualCityName)) {
                initCo = Math.max(0, countries.indexOf(r.country));
                List<String> adL = adminMap.get(countries.get(initCo));
                initAd = Math.max(0, adL.indexOf(r.admin));
                List<CityRecord> cL = cityMap.get(countries.get(initCo) + "|" + adL.get(initAd));
                for (int k = 0; k < cL.size(); k++) {
                    if (cL.get(k).name.equals(manualCityName)) { initCi = k; break; }
                }
                break;
            }
        }
        npCountry.setValue(initCo);
        syncAdminWheel.run();
        npAdmin.setValue(initAd);
        syncCityWheel.run();
        if (initCi <= npCity.getMaxValue()) npCity.setValue(initCi);
        {
            String co = countries.get(npCountry.getValue());
            String ad = adminMap.get(co).get(npAdmin.getValue());
            List<CityRecord> list = cityMap.get(co + "|" + ad);
            if (list != null && !list.isEmpty()) {
                int idx = Math.min(npCity.getValue(), list.size() - 1);
                tvWheelPreview.setText("已选：" + co + " · " + ad + " · " + list.get(idx).name);
            }
        }

        npCountry.setOnValueChangedListener((picker, oldVal, newVal) -> syncAdminWheel.run());
        npAdmin.setOnValueChangedListener((picker, oldVal, newVal) -> syncCityWheel.run());
        npCity.setOnValueChangedListener((picker, oldVal, newVal) -> {
            String co = countries.get(npCountry.getValue());
            String ad = adminMap.get(co).get(npAdmin.getValue());
            List<CityRecord> list = cityMap.get(co + "|" + ad);
            if (list != null && newVal >= 0 && newVal < list.size()) {
                tvWheelPreview.setText("已选：" + co + " · " + ad + " · " + list.get(newVal).name);
            }
        });

        final AlertDialog dialog = new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("选择天气地区")
            .setView(scrollWrap)
            .setPositiveButton("确认选择", (d1, w1) -> {
                String co = countries.get(npCountry.getValue());
                String ad = adminMap.get(co).get(npAdmin.getValue());
                List<CityRecord> list = cityMap.get(co + "|" + ad);
                if (list != null && !list.isEmpty()) {
                    int idx = Math.min(npCity.getValue(), list.size() - 1);
                    applyManualCitySelection(list.get(idx));
                }
            })
            .setNegativeButton("取消", (d1, w1) -> {
                if (powerSaveMode) scheduleToolbarHide();
            })
            .create();

        btnGps.setOnClickListener(v -> {
            gpsPrompted = true;
            dialog.dismiss();
            requestGpsPermissionAndEnable();
        });

        btnAuto.setOnClickListener(v -> {
            locMode = 0;
            autoIp = true;
            savePrefs();
            dialog.dismiss();
            updateInfoPill();
            fetchWeatherAsync(true);
            if (powerSaveMode) scheduleToolbarHide();
        });

        lvResults.setOnItemClickListener((parent, view, position, id) -> {
            if (position >= 0 && position < searchMatches.size()) {
                CityRecord picked = searchMatches.get(position);
                dialog.dismiss();
                applyManualCitySelection(picked);
            }
        });

        final int[] searchSeq = {0};
        final Runnable[] pendingOnline = {null};
        etSearch.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override
            public void afterTextChanged(Editable s) {
                final String q = s == null ? "" : s.toString().trim();
                if (pendingOnline[0] != null) handler.removeCallbacks(pendingOnline[0]);
                if (q.length() == 0) {
                    lvResults.setVisibility(View.GONE);
                    wheelContainer.setVisibility(View.VISIBLE);
                    return;
                }
                wheelContainer.setVisibility(View.GONE);
                lvResults.setVisibility(View.VISIBLE);

                final String ql = q.toLowerCase(Locale.ROOT);
                final List<CityRecord> local = new ArrayList<>();
                for (CityRecord r : cityDb) {
                    if (r.name.toLowerCase(Locale.ROOT).contains(ql)
                        || r.admin.toLowerCase(Locale.ROOT).contains(ql)
                        || r.country.toLowerCase(Locale.ROOT).contains(ql)) {
                        local.add(r);
                        if (local.size() >= 12) break;
                    }
                }
                searchMatches.clear();
                searchLabels.clear();
                for (CityRecord r : local) {
                    searchMatches.add(r);
                    searchLabels.add(r.name + "  (" + r.sub + " · 内置)");
                }
                searchAdapter.notifyDataSetChanged();

                if (q.length() < 2) return;
                final int mySeq = ++searchSeq[0];
                pendingOnline[0] = () -> searchExecutor.execute(() -> {
                    final List<CityRecord> onlineList = new ArrayList<>();
                    try {
                        String url = "https://geocoding-api.open-meteo.com/v1/search?name="
                            + URLEncoder.encode(q, "UTF-8") + "&count=6&language=zh&format=json";
                        JSONObject resp = new JSONObject(httpGet(url));
                        JSONArray arr = resp.optJSONArray("results");
                        if (arr != null) {
                            for (int i = 0; i < arr.length(); i++) {
                                JSONObject g = arr.getJSONObject(i);
                                String name = g.optString("name", "");
                                if (name.length() == 0 || !g.has("latitude") || !g.has("longitude")) continue;
                                double glat = g.getDouble("latitude");
                                double glon = g.getDouble("longitude");
                                String country = g.optString("country", "");
                                String admin1 = g.optString("admin1", "");
                                String sub = country;
                                if (admin1.length() > 0 && !admin1.equals(name)) {
                                    sub = sub.length() > 0 ? (sub + " · " + admin1) : admin1;
                                }
                                onlineList.add(new CityRecord(country, admin1, name,
                                    String.valueOf(glat), String.valueOf(glon),
                                    sub.length() > 0 ? sub : "全球地区", true));
                            }
                        }
                    } catch (Exception ignored) {
                    }
                    handler.post(() -> {
                        if (mySeq != searchSeq[0] || !dialog.isShowing()) return;
                        for (CityRecord g : onlineList) {
                            boolean dup = false;
                            double glat = Double.parseDouble(g.lat);
                            double glon = Double.parseDouble(g.lon);
                            for (CityRecord ex : searchMatches) {
                                if (ex.name.equals(g.name)) { dup = true; break; }
                                try {
                                    if (Math.abs(Double.parseDouble(ex.lat) - glat) < 0.15
                                        && Math.abs(Double.parseDouble(ex.lon) - glon) < 0.15) {
                                        dup = true; break;
                                    }
                                } catch (Exception ignored2) {}
                            }
                            if (!dup) {
                                searchMatches.add(g);
                                searchLabels.add(g.name + "  (" + g.sub + " · 在线)");
                            }
                        }
                        searchAdapter.notifyDataSetChanged();
                    });
                });
                handler.postDelayed(pendingOnline[0], 350);
            }
        });

        dialog.show();
    }

    /* =====================================================================
       Clock, Lunar, Weather, Quote
       ===================================================================== */
    private void updateClockUI() {
        Calendar cal = Calendar.getInstance();
        int year = cal.get(Calendar.YEAR);
        int month = cal.get(Calendar.MONTH) + 1;
        int day = cal.get(Calendar.DAY_OF_MONTH);
        int dow = cal.get(Calendar.DAY_OF_WEEK);
        int hour24 = cal.get(Calendar.HOUR_OF_DAY);
        int minute = cal.get(Calendar.MINUTE);
        int second = cal.get(Calendar.SECOND);

        // Adaptive auto night mode transition check
        int resolved = resolveActiveTheme();
        if (resolved != lastResolvedTheme) {
            applyThemeAndMode();
        }

        if (use24Hour) {
            tvTimeHM.setText(String.format(Locale.US, "%02d:%02d", hour24, minute));
            tvPeriod.setText("");
            tvPeriod.setVisibility(View.GONE);
        } else {
            int h12 = hour24 % 12;
            if (h12 == 0) h12 = 12;
            tvTimeHM.setText(String.format(Locale.US, "%02d:%02d", h12, minute));
            tvPeriod.setText(hour24 >= 12 ? "PM" : "AM");
            tvPeriod.setVisibility(View.VISIBLE);
        }
        tvSeconds.setText(String.format(Locale.US, "%02d", second));

        if (showSeconds && minuteTrack.getWidth() > 0) {
            int fillW = Math.round((minuteTrack.getWidth() * (second / 60f)));
            ViewGroup.LayoutParams flp = minuteFill.getLayoutParams();
            flp.width = fillW;
            minuteFill.setLayoutParams(flp);
        }

        tvDate.setText(String.format(Locale.US, "%d年%02d月%02d日", year, month, day));
        tvWeekday.setText(WEEKDAYS[dow]);

        if (showLunar) {
            tvLunar.setText(getLunarString());
        }

        updatePomodoroUI();

        // Anti-burn-in pixel shift once per minute in pure-black OLED mode
        if ((powerSaveMode || resolved == 3) && minute != lastMinuteDrift) {
            lastMinuteDrift = minute;
            float dx = (random.nextInt(25) - 12) * getResources().getDisplayMetrics().density;
            float dy = (random.nextInt(25) - 12) * getResources().getDisplayMetrics().density;
            centerStage.animate().translationX(dx).translationY(dy).setDuration(900).start();
        }
    }

    private String getLunarString() {
        try {
            ChineseCalendar cc = new ChineseCalendar();
            int m = cc.get(ChineseCalendar.MONTH);
            int d = cc.get(ChineseCalendar.DAY_OF_MONTH);
            boolean isLeap = cc.get(ChineseCalendar.IS_LEAP_MONTH) == 1;
            String mStr = (isLeap ? "闰" : "") + (m >= 0 && m < 12 ? LUNAR_MONTHS[m] : "");
            String dStr = (d >= 1 && d <= 30) ? LUNAR_DAYS[d] : "";
            return "农历 " + mStr + dStr;
        } catch (Exception e) {
            return "";
        }
    }

    private void updateInfoPill() {
        StringBuilder sb = new StringBuilder();
        if (showWeather) sb.append(weatherText);
        if (showBattery && batteryPct >= 0) {
            if (sb.length() > 0) sb.append("  ·  ");
            sb.append("电量 ").append(batteryPct).append("%");
            if (batteryCharging) sb.append(" 充电中");
        }
        tvInfoPill.setText(sb.toString());
    }

    private String wmoToChinese(int code) {
        if (code == 0) return "晴朗";
        if (code == 1) return "晴间少云";
        if (code == 2) return "多云";
        if (code == 3) return "阴";
        if (code == 45 || code == 48) return "雾";
        if (code >= 51 && code <= 57) return "毛毛雨";
        if (code >= 61 && code <= 67) return "雨";
        if (code >= 71 && code <= 77) return "雪";
        if (code >= 80 && code <= 82) return "阵雨";
        if (code >= 85 && code <= 86) return "阵雪";
        if (code >= 95) return "雷阵雨";
        return "多云";
    }

    private String httpGet(String urlStr) throws Exception {
        HttpURLConnection conn = null;
        try {
            conn = (HttpURLConnection) new URL(urlStr).openConnection();
            conn.setRequestMethod("GET");
            conn.setConnectTimeout(6000);
            conn.setReadTimeout(6000);
            conn.setRequestProperty("User-Agent", "ChenxiClockNative/2.1");
            if (conn.getResponseCode() != 200) throw new Exception("HTTP " + conn.getResponseCode());
            BufferedReader br = new BufferedReader(new InputStreamReader(conn.getInputStream(), "UTF-8"));
            StringBuilder sb = new StringBuilder();
            String line;
            while ((line = br.readLine()) != null) sb.append(line);
            br.close();
            return sb.toString();
        } finally {
            if (conn != null) conn.disconnect();
        }
    }

    private void setLocStatusText(final String msg) {
        handler.post(new Runnable() {
            @Override
            public void run() {
                if (tvLocStatus == null) return;
                boolean hideExtras = powerSaveMode && minimalPowerSave;
                if (msg != null && msg.length() > 0 && showWeather && !hideExtras) {
                    tvLocStatus.setText(msg);
                    tvLocStatus.setVisibility(View.VISIBLE);
                } else {
                    tvLocStatus.setVisibility(View.GONE);
                }
            }
        });
    }

    private String[] resolveIpLocationLive() {
        // 1. api.ip.sb/geoip (fast, no daily 20-call cap, instant VPN/network switch reflection)
        try {
            JSONObject root = new JSONObject(httpGet("https://api.ip.sb/geoip"));
            if (root.has("latitude") && root.has("longitude")) {
                String name = root.optString("city", "");
                if (name.length() == 0) name = root.optString("region", "");
                if (name.length() == 0) name = root.optString("country", "当前位置");
                String lat = String.valueOf(root.getDouble("latitude"));
                String lon = String.valueOf(root.getDouble("longitude"));
                prefs.edit().putString("ipCityName", name).putString("ipLat", lat)
                    .putString("ipLon", lon).putLong("ipUpdatedAt", System.currentTimeMillis()).apply();
                return new String[]{name, lat, lon};
            }
        } catch (Exception ignored) {
        }

        // 2. ipwho.is fallback
        try {
            JSONObject root = new JSONObject(httpGet("https://ipwho.is/"));
            if (root.optBoolean("success", true) && root.has("latitude") && root.has("longitude")) {
                String name = root.optString("city", "");
                if (name.length() == 0) name = root.optString("region", "");
                if (name.length() == 0) name = root.optString("country", "当前位置");
                String lat = String.valueOf(root.getDouble("latitude"));
                String lon = String.valueOf(root.getDouble("longitude"));
                prefs.edit().putString("ipCityName", name).putString("ipLat", lat)
                    .putString("ipLon", lon).putLong("ipUpdatedAt", System.currentTimeMillis()).apply();
                return new String[]{name, lat, lon};
            }
        } catch (Exception ignored) {
        }

        // 3. geojs.io fallback
        try {
            JSONObject root = new JSONObject(httpGet("https://get.geojs.io/v1/ip/geo.json"));
            String lat = root.optString("latitude", "");
            String lon = root.optString("longitude", "");
            if (lat.length() > 0 && lon.length() > 0) {
                String name = root.optString("city", "");
                if (name.length() == 0) name = root.optString("region", "");
                if (name.length() == 0) name = root.optString("country", "当前位置");
                prefs.edit().putString("ipCityName", name).putString("ipLat", lat)
                    .putString("ipLon", lon).putLong("ipUpdatedAt", System.currentTimeMillis()).apply();
                return new String[]{name, lat, lon};
            }
        } catch (Exception ignored) {
        }

        // 4. Last cached coordinates if offline
        String cLat = prefs.getString("ipLat", "");
        String cLon = prefs.getString("ipLon", "");
        String cName = prefs.getString("ipCityName", "");
        if (cLat.length() > 0 && cLon.length() > 0) {
            return new String[]{cName.length() > 0 ? cName : "当前位置", cLat, cLon};
        }
        return null;
    }

    private void fetchWeatherAsync() {
        fetchWeatherAsync(true);
    }

    private String resolveDistrictLabel(double lat, double lon) {
        try {
            if (Geocoder.isPresent()) {
                Geocoder gc = new Geocoder(this, Locale.SIMPLIFIED_CHINESE);
                List<Address> list = gc.getFromLocation(lat, lon, 1);
                if (list != null && !list.isEmpty()) {
                    Address a = list.get(0);
                    String sub = a.getSubLocality();
                    String loc = a.getLocality();
                    if (sub != null && sub.length() > 0) return sub;
                    if (loc != null && loc.length() > 0) return loc;
                }
            }
        } catch (Exception ignored) {
        }
        try {
            String url = String.format(Locale.US,
                "https://api.bigdatacloud.net/data/reverse-geocode-client?latitude=%.4f&longitude=%.4f&localityLanguage=zh",
                lat, lon);
            JSONObject d = new JSONObject(httpGet(url));
            String loc = d.optString("locality", "").trim();
            String city = d.optString("city", "").trim();
            if (loc.length() > 0 && loc.length() <= 12) return loc;
            if (city.length() > 0) return city;
        } catch (Exception ignored) {
        }
        return "";
    }

    private String[] resolveGpsLocationLive() {
        if (!hasLocationPermission()) return null;
        try {
            LocationManager lm = (LocationManager) getSystemService(Context.LOCATION_SERVICE);
            if (lm != null) {
                Location best = null;
                String[] providers = {
                    LocationManager.GPS_PROVIDER,
                    LocationManager.NETWORK_PROVIDER,
                    LocationManager.PASSIVE_PROVIDER
                };
                for (String p : providers) {
                    try {
                        Location l = lm.getLastKnownLocation(p);
                        if (l != null && (best == null || l.getTime() > best.getTime())) {
                            best = l;
                        }
                    } catch (SecurityException ignored) {
                    }
                }
                if (best != null) {
                    double dlat = best.getLatitude();
                    double dlon = best.getLongitude();
                    String latS = String.format(Locale.US, "%.4f", dlat);
                    String lonS = String.format(Locale.US, "%.4f", dlon);
                    String label = resolveDistrictLabel(dlat, dlon);
                    gpsCityName = label;
                    gpsLat = latS;
                    gpsLon = lonS;
                    prefs.edit().putString("gpsCityName", label).putString("gpsLat", latS).putString("gpsLon", lonS).apply();
                    return new String[]{label.length() > 0 ? label : "精准定位", latS, lonS};
                }
            }
        } catch (Exception ignored) {
        }
        if (gpsLat.length() > 0 && gpsLon.length() > 0) {
            return new String[]{gpsCityName.length() > 0 ? gpsCityName : "精准定位", gpsLat, gpsLon};
        }
        return null;
    }

    private void fetchWeatherAsync(final boolean showSubtleHint) {
        final int targetMode = locMode;
        final String targetName = manualCityName;
        final String targetLat = manualLat;
        final String targetLon = manualLon;
        if (showSubtleHint) {
            setLocStatusText(targetMode == 2 ? "正在获取精准位置…" : (targetMode == 0 ? "正在更新位置…" : "正在更新天气…"));
        }
        executor.execute(new Runnable() {
            @Override
            public void run() {
                String cityName;
                String lat;
                String lon;
                int effectiveMode = targetMode;
                if (targetMode == 2) {
                    String[] loc = resolveGpsLocationLive();
                    if (loc != null) {
                        cityName = loc[0];
                        lat = loc[1];
                        lon = loc[2];
                    } else {
                        effectiveMode = 0;
                        String[] ipLoc = resolveIpLocationLive();
                        if (ipLoc != null) {
                            cityName = ipLoc[0];
                            lat = ipLoc[1];
                            lon = ipLoc[2];
                        } else {
                            cityName = "北京市";
                            lat = "39.9042";
                            lon = "116.4074";
                        }
                    }
                } else if (targetMode == 0) {
                    String[] loc = resolveIpLocationLive();
                    if (loc != null) {
                        cityName = loc[0];
                        lat = loc[1];
                        lon = loc[2];
                    } else {
                        cityName = "北京市";
                        lat = "39.9042";
                        lon = "116.4074";
                    }
                } else {
                    cityName = targetName;
                    lat = targetLat;
                    lon = targetLon;
                }

                try {
                    String url = "https://api.open-meteo.com/v1/forecast?latitude=" + lat
                        + "&longitude=" + lon
                        + "&current=temperature_2m,relative_humidity_2m,weather_code"
                        + "&daily=temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=1";
                    String jsonStr = httpGet(url);
                    JSONObject root = new JSONObject(jsonStr);
                    JSONObject cur = root.getJSONObject("current");
                    int temp = Math.round((float) cur.getDouble("temperature_2m"));
                    int code = cur.getInt("weather_code");
                    String cond = wmoToChinese(code);

                    String range = "";
                    JSONObject daily = root.optJSONObject("daily");
                    if (daily != null) {
                        JSONArray mins = daily.optJSONArray("temperature_2m_min");
                        JSONArray maxs = daily.optJSONArray("temperature_2m_max");
                        if (mins != null && maxs != null && mins.length() > 0 && maxs.length() > 0) {
                            range = "  " + Math.round((float) mins.getDouble(0)) + "°/"
                                + Math.round((float) maxs.getDouble(0)) + "°";
                        }
                    }

                    String prefix = (effectiveMode == 2) ? (cityName.equals("精准定位") ? "精准定位" : ("精准 · " + cityName)) : ((effectiveMode == 0) ? ("自动 · " + cityName) : cityName);
                    final String result = prefix + " · " + cond + " " + temp + "°C" + range;
                    prefs.edit().putString("cachedWeather", result).apply();
                    handler.post(new Runnable() {
                        @Override
                        public void run() {
                            weatherText = result;
                            updateInfoPill();
                        }
                    });
                } catch (Exception e) {
                    final String fallbackName = cityName;
                    handler.post(new Runnable() {
                        @Override
                        public void run() {
                            if (weatherText.contains("加载中") || weatherText.contains("更新中")) {
                                weatherText = fallbackName + " · 离线";
                                updateInfoPill();
                            }
                        }
                    });
                } finally {
                    setLocStatusText("");
                }
            }
        });
    }

    private void fetchQuoteAsync(final boolean showFeedback) {
        executor.execute(new Runnable() {
            @Override
            public void run() {
                try {
                    String jsonStr = httpGet("https://v1.hitokoto.cn/?encode=json");
                    JSONObject obj = new JSONObject(jsonStr);
                    final String text = obj.optString("hitokoto", "");
                    String from = obj.optString("from", "");
                    String who = obj.optString("from_who", "");
                    if (text.length() > 0) {
                        StringBuilder src = new StringBuilder("—— ");
                        if (from.length() > 0) src.append("《").append(from).append("》");
                        if (who.length() > 0) {
                            if (from.length() > 0) src.append(" · ");
                            src.append(who);
                        }
                        if (from.length() == 0 && who.length() == 0) src.append("一言");
                        final String finalSrc = src.toString();
                        handler.post(new Runnable() {
                            @Override
                            public void run() {
                                quoteText = text;
                                quoteSource = finalSrc;
                                tvQuote.setText(quoteText);
                                tvQuoteSource.setText(quoteSource);
                            }
                        });
                        return;
                    }
                } catch (Exception ignored) {
                }
                final String[] fb = FALLBACK_QUOTES[random.nextInt(FALLBACK_QUOTES.length)];
                handler.post(new Runnable() {
                    @Override
                    public void run() {
                        quoteText = fb[0];
                        quoteSource = "—— " + fb[1];
                        tvQuote.setText(quoteText);
                        tvQuoteSource.setText(quoteSource);
                        if (showFeedback) {
                            Toast.makeText(MainActivity.this, "已切换一言（离线库）", Toast.LENGTH_SHORT).show();
                        }
                    }
                });
            }
        });
    }

    private void applyImmersiveMode() {
        Window window = getWindow();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.setDecorFitsSystemWindows(false);
            WindowInsetsController controller = window.getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
                controller.setSystemBarsBehavior(
                    WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                );
            }
        } else {
            int flags = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_FULLSCREEN;
            window.getDecorView().setSystemUiVisibility(flags);
        }
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        applyClockSizing();
        applyImmersiveMode();
        updateClockUI();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) applyImmersiveMode();
    }

    @Override
    protected void onResume() {
        super.onResume();
        applyImmersiveMode();
        applyBrightness();
        handler.removeCallbacks(clockTicker);
        handler.post(clockTicker);
        long now = System.currentTimeMillis();
        if ((locMode == 0 || locMode == 2) && (now - lastResumeRefreshMs > 8000L)) {
            lastResumeRefreshMs = now;
            fetchWeatherAsync(true);
        }
    }

    @Override
    protected void onPause() {
        handler.removeCallbacks(clockTicker);
        handler.removeCallbacks(hideToolbarTask);
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        handler.removeCallbacksAndMessages(null);
        try {
            unregisterReceiver(batteryReceiver);
        } catch (Exception ignored) {
        }
        executor.shutdownNow();
        searchExecutor.shutdownNow();
        super.onDestroy();
    }
}
