#define BLYNK_TEMPLATE_ID "TMPL6UwOlHhJK"
#define BLYNK_TEMPLATE_NAME "Tutubert"
#define BLYNK_AUTH_TOKEN "80159sAcA6CDuFIZKIYpD1M_tQhNG0ds"
#define BLYNK_PRINT Serial


#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <BlynkSimpleEsp32.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ===== EDIT THESE =====
const char* HOME_SSID    = "";
const char* HOME_PASS    = "";
const char* HOTSPOT_SSID = "Tutu";
const char* HOTSPOT_PASS = "12345678";
// Backup network made by the buddy if both above fail
const char* AP_SSID = "DeskBuddy";
const char* AP_PASS = "buddy1234";   // 8+ characters

#define SDA_PIN 8
#define SCL_PIN 9
#define TOUCH_PIN 3
#define SPEAKER_PIN 2
#define LED_PIN 10

Adafruit_SSD1306 display(128, 64, &Wire, -1);
WebServer server(80);

enum { FACE, STOPWATCH, JUMP, REFLEX, LIGHT, ROCKET, SNAKE, STACKER, MODES };
int mode = FACE;
String ip;

// Face and speech
int mood = 0;                       // 0 normal, 1 happy, 2 sleepy
unsigned long moodUntil = 0, lastActive = 0, sayUntil = 0;
String sayText;
int saySeq = 0;                     // tells the phone to speak a new phrase
const char* PHRASES[] = {"Hi there!", "You are doing great!", "Time to drink water",
                         "I like it when you pet me", "Stretch your back!"};

// Touch
bool touching = false;
unsigned long touchStart = 0;

// Stopwatch
bool swRunning = false;
unsigned long swStart = 0, swSaved = 0;

// Light: 0 off, 1 on, 2 blink, 3 SOS
int ledMode = 0;

// Jump game
bool over = true;
int h = 0, vel = 0, obsX = 128, score = 0, best[MODES];

// Rocket run
float ry = 30, rv = 0;
int wx = 128, gapY = 20;

// Snake (32 x 13 grid of 4px cells)
int sx[100], sy[100], len = 3, dir = 0, fx = 20, fy = 6;
bool turned = false;
unsigned long lastStep = 0;

// Stacker: the last 6 placed blocks
int lx[6], lw[6], layers = 1, bx = 0, bdir = 1;

// Reflex game: 0 idle, 1 wait, 2 go, 3 result
int rx = 0;
unsigned long rxAt = 0, rxTime = 0;
bool tooSoon = false;

// ---------- sound (ESP32 queues tones, so no delay needed) ----------
void beep(int f, int ms) { tone(SPEAKER_PIN, f, ms); }
void happySound() { beep(1200, 100); beep(1600, 100); beep(2000, 200); }
void sleepSound() { beep(800, 200); beep(600, 200); beep(400, 400); }

// Robot chatter; real words come from the phone
void say(String text, bool phoneShouldSpeak) {
  sayText = text;
  sayUntil = millis() + 3500;
  if (phoneShouldSpeak) saySeq++;
  int n = min((int)text.length(), 24);
  for (int i = 0; i < n; i++) {
    if (text[i] == ' ') beep(100, 40);
    else beep(500 + (text[i] % 26) * 45, 55);
  }
}

// ---------- actions ----------
void addPoint() { score++; if (score > best[mode]) best[mode] = score; }
void crash() { over = true; beep(250, 400); }
void newFood() { fx = random(32); fy = random(13); }

void tapGame() {
  if (over) {                          // start a new round
    over = false; score = 0;
    ry = 30; rv = 0; wx = 128; gapY = random(12, 32);
    len = 3; dir = 0; turned = false; newFood();
    for (int i = 0; i < len; i++) { sx[i] = 10 - i; sy[i] = 6; }
    layers = 1; lx[0] = 44; lw[0] = 40; bx = 0; bdir = 1;
  } else if (mode == ROCKET) {
    rv = -2.6; beep(1400, 20);
  } else if (mode == SNAKE) {          // each tap turns clockwise
    if (!turned) { dir = (dir + 1) % 4; turned = true; beep(1400, 20); }
  } else {                             // STACKER: drop the block
    int w = lw[layers - 1], px = lx[layers - 1];
    int left = max(bx, px), right = min(bx + w, px + w);
    if (right <= left) { crash(); return; }
    if (layers == 6) {
      for (int i = 0; i < 5; i++) { lx[i] = lx[i + 1]; lw[i] = lw[i + 1]; }
      layers--;
    }
    lx[layers] = left; lw[layers] = right - left; layers++;
    bx = 0; bdir = 1;
    addPoint(); beep(800 + score * 50, 60);
  }
}

unsigned long swElapsed() { return swSaved + (swRunning ? millis() - swStart : 0); }

void wake() {
  lastActive = millis();
  if (mood == 2) mood = 0;
}

void setMode(int m) {
  mode = constrain(m, 0, MODES - 1);
  over = true; rx = 0; score = 0;
  wake();
  beep(1000 + mode * 200, 80);
}

void swToggle() {
  if (swRunning) { swSaved = swElapsed(); swRunning = false; }
  else { swStart = millis(); swRunning = true; }
  beep(1500, 60);
}

void swReset() { swRunning = false; swSaved = 0; beep(700, 80); }

void setLed(int m) { ledMode = constrain(m, 0, 3); beep(900, 60); }

void action() {   // a "tap", from the touch pad or the phone
  wake();
  if (mode == FACE) {
    mood = 1; moodUntil = millis() + 3000;
    happySound();
    say(PHRASES[random(5)], true);
  } else if (mode == STOPWATCH) {
    // tap: start, stop, reset
    if (!swRunning && swSaved > 0) swReset(); else swToggle();
  } else if (mode == JUMP) {
    if (over) { over = false; h = 0; vel = 0; obsX = 128; score = 0; }
    else if (h == 0) { vel = 7; beep(1800, 30); }
  } else if (mode == REFLEX) {
    if (rx == 0 || rx == 3) { rx = 1; rxAt = millis() + random(1500, 4000); beep(900, 40); }
    else if (rx == 1) { rx = 3; tooSoon = true; beep(300, 300); }
    else { rx = 3; tooSoon = false; rxTime = millis() - rxAt; happySound(); }
  } else if (mode == LIGHT) {
    setLed((ledMode + 1) % 4);
  } else {
    tapGame();
  }
}

// ---------- Blynk app controls ----------
BLYNK_WRITE(V0) { if (param.asInt() == 1) { setMode(FACE); action(); } }   // pet
BLYNK_WRITE(V1) { setMode(param.asInt()); }                                // mode 0-7
BLYNK_WRITE(V2) { wake(); setLed(param.asInt()); }                         // light 0-3
BLYNK_WRITE(V3) { if (param.asInt() == 1) action(); }                      // tap / play

// ---------- phone web page ----------
const char PAGE[] PROGMEM = R"HTML(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Desk Buddy</title><style>
body{margin:0 auto;max-width:420px;padding:16px;background:#101a3a;color:#e8f6ff;font-family:system-ui,sans-serif}
#scr{background:#000;border:10px solid #27356b;border-radius:24px;padding:20px;text-align:center;color:#6fe7ff}
#eyes{display:flex;justify-content:center;gap:48px;height:52px;align-items:center}
#eyes i{width:48px;height:48px;border-radius:18px;background:#6fe7ff}
.sleep #eyes i{height:5px}.happy #eyes i{height:24px;border-radius:48px 48px 4px 4px}
#info{font-size:28px;font-weight:700;margin-top:8px;font-variant-numeric:tabular-nums}
h2{font-size:16px;margin:20px 0 8px}
.g{display:grid;grid-template-columns:repeat(2,1fr);gap:8px}
button,input{font:inherit;padding:14px;border:0;border-radius:12px;background:#27356b;color:inherit}
button.on{background:#6fe7ff;color:#000}
#tap{width:100%;margin-top:12px;padding:28px;font-size:22px;background:#6fe7ff;color:#000;touch-action:manipulation}
#sos{background:#ffb020;color:#000}
input{width:100%;box-sizing:border-box;margin-bottom:8px}
</style></head><body>
<div id="scr"><div id="eyes"><i></i><i></i></div><div id="info">Connecting</div></div>
<button id="tap" onpointerdown="c('tap')">Tap</button>
<h2>What should I do?</h2>
<div class="g" id="modes">
<button onclick="c('mode',0)">Face</button><button onclick="c('mode',1)">Stopwatch</button>
<button onclick="c('mode',2)">Jump game</button><button onclick="c('mode',3)">Reflex game</button>
<button onclick="c('mode',4)">Light</button><button onclick="c('mode',5)">Rocket run</button>
<button onclick="c('mode',6)">Snake</button><button onclick="c('mode',7)">Stacker</button><button onclick="c('sleep')">Sleep</button>
<button onclick="c('mode',1);c('sw','reset')">Reset stopwatch</button></div>
<h2>Emergency light</h2>
<div class="g"><button onclick="c('led',0)">Off</button><button onclick="c('led',1)">On</button>
<button onclick="c('led',2)">Blink</button><button id="sos" onclick="c('led',3)">SOS</button></div>
<h2>Make me speak</h2>
<input id="t" maxlength="60" placeholder="Type something">
<div class="g"><button onclick="talk(t.value)">Speak</button>
<button onclick="talk('Hello! I am your desk buddy')">Say hello</button></div>
<script>
let seq=null;
function speak(s){if(window.speechSynthesis){speechSynthesis.cancel();let u=new SpeechSynthesisUtterance(s);u.pitch=1.6;speechSynthesis.speak(u)}}
function c(n,v=''){fetch('/cmd?c='+n+'&v='+encodeURIComponent(v)).then(poll)}
function talk(s){if(s){speak(s);c('say',s)}}
function poll(){return fetch('/status').then(r=>r.json()).then(d=>{
if(seq!==null&&d.seq>seq)speak(d.say);seq=d.seq;
scr.className=d.mood==1?'happy':d.mood==2?'sleep':'';
let s=(d.sw/1000).toFixed(1)+' s';
info.textContent=[d.mood==2?'Zzz':'Hi!',s,'Score '+d.score+' / best '+d.best,
d.rx==1?'Wait...':d.rx==2?'TAP!':d.rxt?d.rxt+' ms':'Tap to start',
'Light '+['off','on','blinking','SOS'][d.led]][d.mode]||'Score '+d.score+' / best '+d.best;
[...modes.children].slice(0,8).forEach((b,i)=>b.className=i==d.mode?'on':'')
}).catch(()=>info.textContent='Buddy offline')}
(function loop(){poll().finally(()=>setTimeout(loop,500))})();
</script></body></html>
)HTML";

void handleStatus() {
  String j = "{\"mode\":" + String(mode) + ",\"mood\":" + mood +
             ",\"sw\":" + swElapsed() + ",\"led\":" + ledMode +
             ",\"score\":" + score + ",\"best\":" + best[mode] +
             ",\"rx\":" + rx + ",\"rxt\":" + ((rx == 3 && !tooSoon) ? rxTime : 0) +
             ",\"seq\":" + saySeq + ",\"say\":\"" + sayText + "\"}";
  server.send(200, "application/json", j);
}

void handleCmd() {
  String c = server.arg("c"), v = server.arg("v");
  if (c == "tap") action();
  else if (c == "mode") setMode(v.toInt());
  else if (c == "led") { wake(); setLed(v.toInt()); }
  else if (c == "sw") swReset();
  else if (c == "sleep") { setMode(FACE); mood = 2; sleepSound(); }
  else if (c == "say") {
    String clean;
    for (unsigned int i = 0; i < v.length() && clean.length() < 60; i++)
      if (v[i] >= 32 && v[i] < 127 && v[i] != '"' && v[i] != '\\') clean += v[i];
    setMode(FACE);
    say(clean, false);
  }
  server.send(200, "text/plain", "ok");
}

// ---------- Wi-Fi ----------
void message(const String& a, const String& b) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 20); display.print(a);
  display.setCursor(0, 36); display.print(b);
  display.display();
}

bool join(const char* ssid, const char* pass) {
  if (strlen(ssid) == 0) return false;
  message("Connecting to", ssid);
  WiFi.disconnect();
  WiFi.begin(ssid, pass);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);   // helps many C3 SuperMini boards connect
  unsigned long t = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t < 12000) delay(200);
  return WiFi.status() == WL_CONNECTED;
}

void startNetwork() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  if (join(HOME_SSID, HOME_PASS) || join(HOTSPOT_SSID, HOTSPOT_PASS)) {
    ip = WiFi.localIP().toString();
  } else {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    ip = WiFi.softAPIP().toString();
  }
  MDNS.begin("deskbuddy");
  message("Open on your phone:", ip);
  delay(4000);
}

// ---------- inputs and timed things ----------
void handleTouch() {
  bool t = digitalRead(TOUCH_PIN) == HIGH;
  bool game = mode == JUMP || mode == REFLEX || mode >= ROCKET;
  if (t && !touching) {
    touching = true; touchStart = millis();
    if (game) action();                 // games react instantly
  }
  if (!t && touching) {
    touching = false;
    unsigned long dur = millis() - touchStart;
    if (dur >= 3000) { wake(); setLed(ledMode ? 0 : 3); }   // emergency SOS
    else if (dur >= 800) setMode((mode + 1) % MODES);
    else if (dur > 30 && !game) action();
  }
}

void updateLed() {
  const char* SOS = "1010100011101110111000101010000000";
  bool on = ledMode == 1;
  if (ledMode == 2) on = (millis() / 250) % 2;
  if (ledMode == 3) on = SOS[(millis() / 200) % strlen(SOS)] == '1';
  digitalWrite(LED_PIN, on);
}

void updateGames() {
  if (mode == JUMP && !over) {
    h += vel; vel--;
    if (h <= 0) { h = 0; vel = 0; }
    obsX -= 4 + min(score / 5, 3);
    if (obsX < -6) { obsX = 128 + random(40); addPoint(); }
    if (obsX < 23 && obsX + 6 > 15 && h < 12) { over = true; beep(250, 400); }
  }
  if (mode == ROCKET && !over) {
    rv += 0.35; ry += rv;
    wx -= 2 + min(score / 8, 2);
    if (wx < -10) { wx = 128; gapY = random(12, 32); addPoint(); }
    bool hitRock = wx < 28 && wx + 10 > 20 && (ry < gapY || ry + 5 > gapY + 28);
    if (hitRock || ry < 9 || ry > 59) crash();
  }
  if (mode == SNAKE && !over && millis() - lastStep > (unsigned long)(250 - min(len * 4, 120))) {
    lastStep = millis(); turned = false;
    int nx = sx[0] + (dir == 0) - (dir == 2);
    int ny = sy[0] + (dir == 1) - (dir == 3);
    bool hit = nx < 0 || nx > 31 || ny < 0 || ny > 12;
    for (int i = 0; i < len - 1; i++) if (sx[i] == nx && sy[i] == ny) hit = true;
    if (hit) { crash(); return; }
    bool ate = nx == fx && ny == fy;
    if (ate && len < 100) len++;
    for (int i = len - 1; i > 0; i--) { sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; }
    sx[0] = nx; sy[0] = ny;
    if (ate) { addPoint(); newFood(); beep(1800, 40); }
  }
  if (mode == STACKER && !over) {
    bx += bdir * (2 + min(score / 4, 4));
    int maxX = 128 - lw[layers - 1];
    if (bx >= maxX) { bx = maxX; bdir = -1; }
    if (bx <= 0) { bx = 0; bdir = 1; }
  }
  if (rx == 1 && millis() >= rxAt) { rx = 2; rxAt = millis(); beep(2200, 120); }
}

// ---------- screen ----------
void drawEyes() {
  bool blink = millis() % 3200 < 150;
  if (mood == 2 || (mood == 0 && blink)) {
    display.fillRect(30, 28, 21, 3, SSD1306_WHITE);
    display.fillRect(78, 28, 21, 3, SSD1306_WHITE);
  } else {
    for (int x = 40; x <= 88; x += 48) {
      display.fillCircle(x, 28, 11, SSD1306_WHITE);
      display.fillCircle(x + 2, mood == 1 ? 26 : 30, 3, SSD1306_BLACK);
    }
  }
}

void draw() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  if (mode == FACE) {
    display.print((millis() / 4000) % 2 ? ip : String(Blynk.connected() ? "TUTUBERT  ONLINE" : "TUTUBERT  OFFLINE"));
    drawEyes();
    display.setCursor(0, 46);
    if (millis() < sayUntil) display.print(sayText);
    else if (mood == 2) display.print(F("      Zzz..."));
    else display.fillRect(55, 49, 19, 2, SSD1306_WHITE);
  } else if (mode == STOPWATCH) {
    unsigned long e = swElapsed();
    char buf[12];
    snprintf(buf, sizeof(buf), "%02lu:%02lu.%lu", e / 60000, (e / 1000) % 60, (e / 100) % 10);
    display.print(F("STOPWATCH"));
    display.setTextSize(2); display.setCursor(20, 24); display.print(buf);
    display.setTextSize(1); display.setCursor(0, 56); display.print(F("Tap: start/stop/reset"));
  } else if (mode == JUMP) {
    display.printf("JUMP  %d  best %d", score, best[mode]);
    display.drawLine(0, 55, 127, 55, SSD1306_WHITE);
    display.fillRect(15, 47 - h, 8, 8, SSD1306_WHITE);
    display.fillRect(obsX, 43, 6, 12, SSD1306_WHITE);
    if (over) { display.setCursor(30, 24); display.print(F("Tap to play")); }
  } else if (mode == REFLEX) {
    display.print(F("REFLEX TEST"));
    display.setCursor(10, 28);
    if (rx == 0) display.print(F("Tap to start"));
    else if (rx == 1) display.print(F("Wait for GO..."));
    else if (rx == 2) { display.setTextSize(3); display.setCursor(46, 24); display.print(F("GO")); }
    else if (tooSoon) display.print(F("Too soon! Tap again"));
    else display.printf("%lu ms. Tap again", rxTime);
  } else if (mode == ROCKET) {
    display.printf("ROCKET  %d  best %d", score, best[mode]);
    if (over) { display.setCursor(30, 30); display.print(F("Tap to fly")); }
    else {
      display.fillRect(wx, 9, 10, gapY - 9, SSD1306_WHITE);
      display.fillRect(wx, gapY + 28, 10, 64 - gapY - 28, SSD1306_WHITE);
      display.fillTriangle(20, (int)ry, 20, (int)ry + 5, 28, (int)ry + 2, SSD1306_WHITE);
    }
  } else if (mode == SNAKE) {
    display.printf("SNAKE  %d  best %d", score, best[mode]);
    display.drawFastHLine(0, 10, 128, SSD1306_WHITE);
    if (over) { display.setCursor(30, 30); display.print(F("Tap to play")); }
    else {
      for (int i = 0; i < len; i++) display.fillRect(sx[i] * 4, 12 + sy[i] * 4, 3, 3, SSD1306_WHITE);
      display.drawRect(fx * 4, 12 + fy * 4, 4, 4, SSD1306_WHITE);
    }
  } else if (mode == STACKER) {
    display.printf("STACK  %d  best %d", score, best[mode]);
    if (over) { display.setCursor(30, 30); display.print(F("Tap to stack")); }
    else {
      for (int i = 0; i < layers; i++) display.fillRect(lx[i], 57 - i * 7, lw[i], 6, SSD1306_WHITE);
      display.fillRect(bx, 57 - layers * 7, lw[layers - 1], 6, SSD1306_WHITE);
    }
  } else {
    const char* names[] = {"OFF", "ON", "BLINK", "SOS"};
    display.print(F("EMERGENCY LIGHT"));
    display.setTextSize(3); display.setCursor(20, 24); display.print(names[ledMode]);
  }
  if (touching && millis() - touchStart >= 800) {   // hold hint
    display.fillRect(0, 55, 128, 9, SSD1306_BLACK);
    display.setTextSize(1); display.setCursor(0, 56);
    display.print(millis() - touchStart >= 3000 ? F("Release: SOS on/off") : F("Release: next mode"));
  }
  display.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(TOUCH_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(SPEAKER_PIN, OUTPUT);
  Wire.begin(SDA_PIN, SCL_PIN);
  display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  Wire.setClock(400000);
  display.setTextColor(SSD1306_WHITE);   // without this, text is invisible
  randomSeed(esp_random());
  message("Hi! I'm alive!", "");
  happySound();
  startNetwork();
  server.on("/", []() { server.send_P(200, "text/html", PAGE); });
  server.on("/status", handleStatus);
  server.on("/cmd", handleCmd);
  server.begin();
  Blynk.config(BLYNK_AUTH_TOKEN);
  if (WiFi.status() == WL_CONNECTED) Blynk.connect(5000);
  lastActive = millis();
}

void loop() {
  server.handleClient();
  static unsigned long lastBlynkTry = 0;
  if (Blynk.connected()) {
    Blynk.run();
  } else if (WiFi.status() == WL_CONNECTED && millis() - lastBlynkTry > 30000) {
    lastBlynkTry = millis();
    Blynk.connect(3000);
  }
  handleTouch();
  updateLed();
  if (mood == 1 && millis() > moodUntil) mood = 0;
  if (mode == FACE && mood == 0 && millis() - lastActive > 60000) { mood = 2; sleepSound(); }
  static unsigned long frame = 0;
  if (millis() - frame >= 40) {
    frame = millis();
    updateGames();
    draw();
  }
  delay(2);
}
