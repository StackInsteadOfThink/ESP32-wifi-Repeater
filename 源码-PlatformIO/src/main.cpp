/* ============================================================================
 *  ESP32 WiFi 中继器（STA + AP 共存 + NAPT 转发）
 *  实测硬件：ESP32-D0WD-V3 (WROOM-32) / 4MB Flash / CH340
 *
 *  工作原理：
 *    1) STA 站模式连上一级路由（上行），拿到上游 IP；
 *    2) AP 模式放出自己的热点（下行），手机/电脑连这个热点；
 *    3) 在 AP 接口上使能 NAPT，把下行终端的流量转发到上行，
 *       等价于一个简易无线中继 / 随身路由。
 *
 *  配网方式：第一次上电先连板子热点，浏览器打开 http://192.168.4.1
 *  在网页里选上游 WiFi、输密码，保存后自动重启进入中继模式。
 *  参数存 NVS，掉电不丢。
 * ==========================================================================*/

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_netif.h>
#include "config.h"

/* NAPT 兼容：Arduino-ESP32 v3(IDF5) 用 esp_netif_napt_enable；
 * v2(IDF4) 用 lwip 的 ip_napt_enable */
#if ESP_IDF_VERSION_MAJOR >= 5
  #define HAVE_ESP_NETIF_NAPT 1
#else
  #include "lwip/lwip_napt.h"
#endif

#if USE_TFT
#include <TFT_eSPI.h>
TFT_eSPI tft = TFT_eSPI();
#endif

Preferences prefs;
WebServer server(80);

String staSsid, staPass;          // 上游（要中继的那个 WiFi）
String apSsid, apPass;            // 板子自己的热点
bool   naptOn = false;
uint32_t lastReconnect = 0;
uint32_t lastStatus = 0;

/* ------------------------------------------------------------------ */
/* 工具函数                                                            */
/* ------------------------------------------------------------------ */
String esc(const String &s) {
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') o += '\\';
    if (c == '\n') { o += "\\n"; continue; }
    if (c == '\r') { o += "\\r"; continue; }
    o += c;
  }
  return o;
}

/* ------------------------------------------------------------------ */
/* NAPT                                                                */
/* ------------------------------------------------------------------ */
void enableNapt() {
  if (naptOn) return;
  esp_netif_t *ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
  if (!ap) { Serial.println("[NAPT] 未找到 AP netif"); return; }

#ifdef HAVE_ESP_NETIF_NAPT
  esp_err_t err = esp_netif_napt_enable(ap);
  if (err == ESP_OK) {
    naptOn = true;
    Serial.println("[NAPT] 已使能 (esp_netif)");
  } else {
    Serial.printf("[NAPT] 使能失败, err=%d\n", err);
  }
#else
  esp_netif_ip_info_t ipInfo;
  if (esp_netif_get_ip_info(ap, &ipInfo) == ESP_OK) {
    ip_napt_enable(&ipInfo.ip, 1);
    naptOn = true;
    Serial.println("[NAPT] 已使能 (lwip_napt)");
  } else {
    Serial.println("[NAPT] 读取 AP IP 失败");
  }
#endif
}

/* ------------------------------------------------------------------ */
/* WiFi 启停                                                            */
/* ------------------------------------------------------------------ */
void connectSta() {
  if (staSsid.isEmpty()) return;
  Serial.printf("[STA] 正在连接上游: %s\n", staSsid.c_str());
  WiFi.begin(staSsid.c_str(), staPass.c_str());
}

void startAp() {
  // 用框架默认 AP 网段（192.168.4.1/24）与 DHCP，避免手动 softAPConfig
  // 在新核心上绑定 DHCP 异常；开放热点传 nullptr
  const char *pass = apPass.isEmpty() ? nullptr : apPass.c_str();
  bool ok = WiFi.softAP(apSsid.c_str(), pass, 1, 0, 4);
  delay(300);
  Serial.printf("[AP] 热点: %s  %s  IP=%s  终端=%d\n",
                apSsid.c_str(), ok ? "已开启" : "开启失败",
                WiFi.softAPIP().toString().c_str(),
                WiFi.softAPgetStationNum());
}

/* ------------------------------------------------------------------ */
/* 状态输出                                                            */
/* ------------------------------------------------------------------ */
void printStatus() {
  bool linked = WiFi.status() == WL_CONNECTED;
  Serial.println("----------------------------------------");
  Serial.printf("[STA] %s  SSID=%s  IP=%s  RSSI=%d\n",
                linked ? "已连接" : "未连接",
                linked ? WiFi.SSID().c_str() : "-",
                linked ? WiFi.localIP().toString().c_str() : "-",
                linked ? WiFi.RSSI() : 0);
  Serial.printf("[AP ] SSID=%s  IP=%s  终端数=%d  NAPT=%s\n",
                WiFi.softAPSSID().c_str(),
                WiFi.softAPIP().toString().c_str(),
                WiFi.softAPgetStationNum(),
                naptOn ? "ON" : "OFF");

#if USE_TFT
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE);
  tft.setTextSize(2);
  tft.setCursor(8, 10);
  tft.print("STA: "); tft.println(linked ? WiFi.SSID() : "----");
  tft.setCursor(8, 40);
  tft.print("IP: "); tft.println(linked ? WiFi.localIP().toString() : "-.-.-.-");
  tft.setCursor(8, 70);
  tft.print("AP: "); tft.println(WiFi.softAPSSID());
  tft.setCursor(8, 100);
  tft.print("Clients: "); tft.print(WiFi.softAPgetStationNum());
  tft.print("  NAPT: "); tft.print(naptOn ? "ON" : "OFF");
#endif
}

/* ------------------------------------------------------------------ */
/* Web 配网页面                                                        */
/* ------------------------------------------------------------------ */
const char PAGE_HTML[] = R"HTML(
<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32 中继器配网</title>
<style>
  body{font-family:-apple-system,"Microsoft YaHei",sans-serif;max-width:520px;margin:24px auto;padding:0 16px;background:#f5f6f8;color:#222}
  h1{font-size:20px}
  .card{background:#fff;border-radius:12px;padding:16px;margin:14px 0;box-shadow:0 1px 4px rgba(0,0,0,.08)}
  label{display:block;font-size:14px;margin:10px 0 4px}
  input,select{width:100%;box-sizing:border-box;padding:10px;border:1px solid #ccc;border-radius:8px;font-size:15px}
  button{margin-top:14px;width:100%;padding:12px;border:0;border-radius:8px;background:#2563eb;color:#fff;font-size:16px}
  .row{display:flex;gap:10px}
  .row div{flex:1}
  .ok{color:#16a34a} .bad{color:#dc2626}
  .muted{color:#666;font-size:13px}
  a{color:#2563eb}
</style>
</head>
<body>
<h1>ESP32 WiFi 中继器</h1>

<div class="card">
  <div id="status">状态加载中…</div>
</div>

<div class="card">
  <form method="post" action="/save">
    <label>上游 WiFi（要中继的路由）</label>
    <select name="sta_ssid" id="sta_ssid"></select>
    <label>上游 WiFi 密码</label>
    <input name="sta_pass" type="text" placeholder="路由器密码">

    <label>本机热点名称</label>
    <input name="ap_ssid" id="ap_ssid">
    <label>本机热点密码（留空 = 开放）</label>
    <input name="ap_pass" type="text">

    <button type="submit">保存并重启中继</button>
  </form>
  <p class="muted">保存后板子会自动重启，并用上面的上游 WiFi 建立中继。</p>
  <p><a href="/factory">恢复出厂配置</a></p>
</div>

<script>
function loadStatus(){
  fetch('/status').then(r=>r.json()).then(d=>{
    let s = d.sta
      ? `<span class="ok">上游已连接</span> ${d.staSsid}，IP ${d.staIp}，信号 ${d.rssi} dBm`
      : `<span class="bad">上游未连接</span>，请在下方选择要中继的 WiFi`;
    s += `<br>本机热点 ${d.apSsid}（${d.apIp}），已接 ${d.clients} 台终端，NAPT ${d.napt?'开':'关'}`;
    document.getElementById('status').innerHTML = s;
    document.getElementById('ap_ssid').value = d.apSsid;
  });
}
function loadScan(){
  fetch('/scan').then(r=>r.json()).then(list=>{
    const sel = document.getElementById('sta_ssid');
    sel.innerHTML = '';
    list.forEach(w=>{
      const o = document.createElement('option');
      o.value = w.ssid; o.textContent = `${w.ssid}  (${w.rssi} dBm${w.open?',开放':''})`;
      sel.appendChild(o);
    });
  });
}
loadStatus(); loadScan();
setInterval(loadStatus, 2000);
</script>
</body>
</html>
)HTML";

void handleRoot() {
  Serial.printf("[HTTP] GET /  from %s\n", server.client().remoteIP().toString().c_str());
  server.send(200, "text/html; charset=utf-8", PAGE_HTML);
}

void handleFavicon() {
  server.send(204, "text/plain", "");
}

void handleScan() {
  int n = WiFi.scanNetworks();
  String json = "[";
  for (int i = 0; i < n; i++) {
    if (i) json += ",";
    bool open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
    json += "{\"ssid\":\"" + esc(WiFi.SSID(i)) + "\","
         +  "\"rssi\":" + WiFi.RSSI(i) + ","
         +  "\"chan\":" + WiFi.channel(i) + ","
         +  "\"open\":" + (open ? "true" : "false") + "}";
  }
  json += "]";
  WiFi.scanDelete();
  server.send(200, "application/json; charset=utf-8", json);
}

void handleStatus() {
  bool linked = WiFi.status() == WL_CONNECTED;
  String j = "{";
  j += "\"sta\":" + String(linked ? "true" : "false") + ",";
  j += "\"staSsid\":\"" + esc(linked ? WiFi.SSID() : "") + "\",";
  j += "\"staIp\":\"" + esc(WiFi.localIP().toString()) + "\",";
  j += "\"rssi\":" + String(linked ? WiFi.RSSI() : 0) + ",";
  j += "\"apSsid\":\"" + esc(WiFi.softAPSSID()) + "\",";
  j += "\"apIp\":\"" + esc(WiFi.softAPIP().toString()) + "\",";
  j += "\"clients\":" + String(WiFi.softAPgetStationNum()) + ",";
  j += "\"napt\":" + String(naptOn ? "true" : "false");
  j += "}";
  server.send(200, "application/json; charset=utf-8", j);
}

void handleSave() {
  String s  = server.arg("sta_ssid");
  String p  = server.arg("sta_pass");
  String a  = server.arg("ap_ssid");
  String ap = server.arg("ap_pass");
  s.trim(); p.trim(); a.trim(); ap.trim();

  if (s.isEmpty()) {
    server.send(400, "text/plain; charset=utf-8", "上游 SSID 不能为空");
    return;
  }
  prefs.putString("sta_ssid", s);
  prefs.putString("sta_pass", p);
  prefs.putString("ap_ssid", a.isEmpty() ? DEFAULT_AP_SSID : a);
  prefs.putString("ap_pass", ap);

  server.send(200, "text/html; charset=utf-8",
              "已保存，2 秒后重启…<meta http-equiv='refresh' content='2;url=/'>");
  delay(600);
  ESP.restart();
}

void handleFactory() {
  prefs.clear();
  server.send(200, "text/plain; charset=utf-8", "已恢复出厂，重启中…");
  delay(600);
  ESP.restart();
}

/* ------------------------------------------------------------------ */
/* setup / loop                                                        */
/* ------------------------------------------------------------------ */
void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(200);
  Serial.println("\n=== ESP32 WiFi Repeater ===");

  prefs.begin("cfg", false);
  staSsid = prefs.getString("sta_ssid", "");
  staPass = prefs.getString("sta_pass", "");
  apSsid  = prefs.getString("ap_ssid",  DEFAULT_AP_SSID);
  apPass  = prefs.getString("ap_pass",  DEFAULT_AP_PASS);

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);              // 中继场景关闭 modem-sleep，吞吐更稳
  startAp();

  if (!staSsid.isEmpty()) connectSta();

  server.on("/", handleRoot);
  server.on("/favicon.ico", handleFavicon);
  server.on("/scan",  handleScan);
  server.on("/status", handleStatus);
  server.on("/save",  HTTP_POST, handleSave);
  server.on("/factory", handleFactory);
  server.begin();
  Serial.printf("[Web] 配网页 http://%s\n", AP_IP_ADDR);

#if USE_TFT
  tft.init();
  tft.setRotation(1);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
  tft.fillScreen(TFT_BLACK);
#endif
}

void loop() {
  server.handleClient();

  bool linked = WiFi.status() == WL_CONNECTED;
  if (linked) {
    enableNapt();
  } else {
    naptOn = false;
    if (!staSsid.isEmpty() && millis() - lastReconnect > STA_RECONNECT_MS) {
      lastReconnect = millis();
      WiFi.disconnect();
      connectSta();
    }
  }

  if (millis() - lastStatus > STATUS_REFRESH_MS) {
    lastStatus = millis();
    printStatus();
  }
}
