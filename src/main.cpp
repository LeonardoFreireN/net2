#include <M5StickC.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <Preferences.h>

// DaUmBlock Mini - prototipo independente para M5StickC Basic.
// DNS proxy: bloqueia domínios locais e encaminha os demais ao DNS upstream.
// Configure o roteador para entregar o IP deste aparelho como DNS da LAN.

String wifiSsid;
String wifiPass;
bool configPortal = false;
const char* AP_SSID = "DaUmBlock-Mini";
const char* AP_PASS = "12345678";
const IPAddress DNS_UPSTREAM(1, 1, 1, 1);
const uint16_t DNS_PORT = 53;

WiFiUDP dnsUdp;
WiFiUDP upstreamUdp;
WebServer web(80);
Preferences prefs;

static const int MAX_CUSTOM = 24;
String customDomains[MAX_CUSTOM];
int customCount = 0;
uint32_t blockedCount = 0;
uint32_t forwardedCount = 0;
uint32_t lastUi = 0;

const char* builtInBlocked[] = {
  "doubleclick.net",
  "googlesyndication.com",
  "googleadservices.com",
  "adservice.google.com",
  "adnxs.com",
  "pubmatic.com",
  "openx.net",
  "taboola.com",
  "outbrain.com",
  "ads.yahoo.com",
  "adform.net",
  "scorecardresearch.com",
  "app-measurement.com",
  "branch.io"
};
const size_t BUILTIN_COUNT = sizeof(builtInBlocked) / sizeof(builtInBlocked[0]);

bool domainMatches(const String& domain, const String& rule) {
  if (!rule.length()) return false;
  if (domain == rule) return true;
  return domain.endsWith("." + rule);
}

bool isBlocked(const String& domain) {
  for (size_t i = 0; i < BUILTIN_COUNT; i++) {
    String rule = String(builtInBlocked[i]);
    rule.trim();
    if (domainMatches(domain, rule)) return true;
  }
  for (int i = 0; i < customCount; i++) {
    if (domainMatches(domain, customDomains[i])) return true;
  }
  return false;
}

String readQName(const uint8_t* packet, int len, int& questionEnd) {
  if (len < 17) return "";
  int p = 12;
  String name;
  while (p < len && packet[p] != 0) {
    uint8_t n = packet[p++];
    if ((n & 0xC0) || n > 63 || p + n > len) return "";
    if (name.length()) name += '.';
    for (int i = 0; i < n; i++) {
      char c = (char)packet[p++];
      if (c >= 'A' && c <= 'Z') c += 32;
      name += c;
    }
    if (name.length() > 240) return "";
  }
  if (p + 5 > len) return "";
  p++; // zero terminator
  questionEnd = p + 4; // QTYPE + QCLASS
  return name;
}

void sendBlockedReply(const uint8_t* query, int len, int questionEnd,
                      const IPAddress& client, uint16_t clientPort) {
  if (questionEnd > len || len < 12) return;
  uint8_t reply[512];
  int qlen = questionEnd - 12;
  if (qlen < 5 || qlen + 12 > (int)sizeof(reply)) return;
  memcpy(reply, query, 12);
  reply[2] = 0x81; // QR=1, RD=1
  reply[3] = 0x83; // RA=1, NXDOMAIN
  reply[4] = 0; reply[5] = 1; // QDCOUNT
  reply[6] = 0; reply[7] = 0; // ANCOUNT
  reply[8] = 0; reply[9] = 0; // NSCOUNT
  reply[10] = 0; reply[11] = 0; // ARCOUNT
  memcpy(reply + 12, query + 12, qlen);
  dnsUdp.beginPacket(client, clientPort);
  dnsUdp.write(reply, 12 + qlen);
  dnsUdp.endPacket();
}

void handleDns() {
  int packetSize = dnsUdp.parsePacket();
  if (packetSize <= 0) return;

  uint8_t packet[512];
  int len = dnsUdp.read(packet, min(packetSize, (int)sizeof(packet)));
  IPAddress client = dnsUdp.remoteIP();
  uint16_t clientPort = dnsUdp.remotePort();
  if (len < 17) return;

  int questionEnd = 0;
  String domain = readQName(packet, len, questionEnd);
  if (!domain.length()) return;

  if (isBlocked(domain)) {
    sendBlockedReply(packet, len, questionEnd, client, clientPort);
    blockedCount++;
    return;
  }

  // Encaminha a consulta DNS original para o upstream.
  upstreamUdp.stop();
  uint16_t localPort = 53000 + (esp_random() % 10000);
  if (!upstreamUdp.begin(localPort)) return;
  upstreamUdp.beginPacket(DNS_UPSTREAM, DNS_PORT);
  upstreamUdp.write(packet, len);
  if (!upstreamUdp.endPacket()) return;

  uint32_t start = millis();
  while (millis() - start < 1300) {
    int responseSize = upstreamUdp.parsePacket();
    if (responseSize > 0) {
      uint8_t response[512];
      int rlen = upstreamUdp.read(response, min(responseSize, (int)sizeof(response)));
      if (rlen >= 12) {
        dnsUdp.beginPacket(client, clientPort);
        dnsUdp.write(response, rlen);
        dnsUdp.endPacket();
        forwardedCount++;
      }
      break;
    }
    delay(2);
  }
  upstreamUdp.stop();
}

String htmlPage() {
  String s = F("<!doctype html><html lang='pt-br'><meta name='viewport' content='width=device-width,initial-scale=1'>"
               "<title>DaUmBlock Mini</title><style>body{font:16px Arial;background:#101820;color:#eee;margin:22px}"
               ".card{background:#1c2b36;padding:16px;border-radius:12px;margin:12px 0}input,button{padding:11px;border:0;border-radius:7px}"
               "input{width:65%}button{background:#f4c542;font-weight:bold}small{color:#b8c5cc}</style>"
               "<h2>DaUmBlock Mini</h2><small>M5StickC Basic · DNS da rede local</small>");
  s += F("<div class='card'><b>IP do M5Stick:</b> ");
  s += WiFi.localIP().toString();
  s += F("<br><b>Consultas bloqueadas:</b> "); s += String(blockedCount);
  s += F("<br><b>Consultas encaminhadas:</b> "); s += String(forwardedCount);
  s += F("</div><div class='card'><b>Adicionar domínio</b><form action='/add'>"
         "<input name='domain' placeholder='exemplo.com'><button>Adicionar</button></form></div>"
         "<div class='card'><b>Domínios personalizados</b><ul>");
  for (int i = 0; i < customCount; i++) {
    s += "<li>" + customDomains[i] + " <a style='color:#f4c542' href='/del?i=" + String(i) + "'>remover</a></li>";
  }
  s += F("</ul><a style='color:#f4c542' href='/'>Atualizar</a></div>"
         "<small>Protótipo: lista inicial pequena; não equivale às listas completas do DaUmBlock.</small></html>");
  return s;
}

bool validDomain(String d) {
  d.trim(); d.toLowerCase();
  if (d.length() < 3 || d.length() > 100 || d.indexOf('.') < 1) return false;
  for (size_t i = 0; i < d.length(); i++) {
    char c = d[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.')) return false;
  }
  return true;
}

void saveCustom() {
  prefs.begin("daum-mini", false);
  prefs.putUInt("count", customCount);
  for (int i = 0; i < customCount; i++) prefs.putString(("d" + String(i)).c_str(), customDomains[i]);
  prefs.end();
}

void loadCustom() {
  prefs.begin("daum-mini", true);
  customCount = min((int)prefs.getUInt("count", 0), MAX_CUSTOM);
  for (int i = 0; i < customCount; i++) customDomains[i] = prefs.getString(("d" + String(i)).c_str(), "");
  prefs.end();
}

String wifiConfigPage(const String& message = "") {
  String s = F("<!doctype html><html lang='pt-br'><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Configurar DaUmBlock Mini</title><style>body{font:17px Arial;background:#101820;color:#eee;margin:22px}"
    ".card{background:#1c2b36;padding:18px;border-radius:12px;max-width:440px;margin:auto}"
    "input,button{box-sizing:border-box;width:100%;padding:13px;margin:9px 0;border:0;border-radius:8px}"
    "button{background:#f4c542;font-weight:bold}</style><div class='card'><h2>DaUmBlock Mini</h2>"
    "<p>Conecte o aparelho ao seu Wi-Fi.</p>");
  if (message.length()) s += "<p>" + message + "</p>";
  s += F("<form method='POST' action='/savewifi'><label>Nome da rede (SSID)</label>"
    "<input name='ssid' maxlength='32' required><label>Senha do Wi-Fi</label>"
    "<input name='pass' type='password' maxlength='63'><button type='submit'>Salvar e conectar</button>"
    "</form><small>Depois de salvar, o aparelho reinicia e entra na sua rede.</small></div></html>");
  return s;
}

void startConfigPortal() {
  configPortal = true;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  IPAddress ip = WiFi.softAPIP();
  web.on("/", []() { web.send(200, "text/html; charset=utf-8", wifiConfigPage()); });
  web.on("/savewifi", HTTP_POST, []() {
    String ssid = web.arg("ssid"); String pass = web.arg("pass");
    ssid.trim();
    if (!ssid.length() || ssid.length() > 32 || pass.length() > 63) {
      web.send(400, "text/html; charset=utf-8", wifiConfigPage("Dados invalidos. Tente novamente."));
      return;
    }
    prefs.begin("daum-mini", false);
    prefs.putString("wifi_ssid", ssid);
    prefs.putString("wifi_pass", pass);
    prefs.end();
    web.send(200, "text/html; charset=utf-8",
      "<meta name='viewport' content='width=device-width'><h2>Dados salvos!</h2><p>Reiniciando...</p>");
    delay(1200);
    ESP.restart();
  });
  web.onNotFound([]() { web.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/"); web.send(302); });
  web.begin();
  M5.Lcd.fillScreen(BLACK); M5.Lcd.setCursor(2, 2); M5.Lcd.setTextSize(1);
  M5.Lcd.println("CONFIGURAR WI-FI");
  M5.Lcd.println(AP_SSID); M5.Lcd.println("Senha: 12345678");
  M5.Lcd.println("Acesse no celular:");
  M5.Lcd.println(ip);
  Serial.print("[AP] Portal: "); Serial.println(ip);
}

void setupWeb() {
  web.on("/", []() { web.send(200, "text/html; charset=utf-8", htmlPage()); });
  web.on("/add", []() {
    String d = web.arg("domain"); d.trim(); d.toLowerCase();
    if (!validDomain(d)) { web.send(400, "text/plain", "Dominio invalido"); return; }
    for (int i = 0; i < customCount; i++) if (customDomains[i] == d) {
      web.sendHeader("Location", "/"); web.send(303); return;
    }
    if (customCount >= MAX_CUSTOM) { web.send(507, "text/plain", "Lista cheia"); return; }
    customDomains[customCount++] = d; saveCustom();
    web.sendHeader("Location", "/"); web.send(303);
  });
  web.on("/del", []() {
    int i = web.arg("i").toInt();
    if (i >= 0 && i < customCount) {
      for (int j = i; j < customCount - 1; j++) customDomains[j] = customDomains[j + 1];
      customCount--; saveCustom();
    }
    web.sendHeader("Location", "/"); web.send(303);
  });
  web.begin();
}

void drawStatus() {
  M5.Lcd.fillScreen(BLACK);
  M5.Lcd.setCursor(4, 4);
  M5.Lcd.setTextSize(2);
  M5.Lcd.println("DaUmBlock");
  M5.Lcd.setTextSize(1);
  M5.Lcd.println("Mini / DNS");
  M5.Lcd.println();
  if (WiFi.status() == WL_CONNECTED) {
    M5.Lcd.println("Wi-Fi: conectado");
    M5.Lcd.println(WiFi.localIP());
  } else {
    M5.Lcd.println("Wi-Fi: conectando...");
  }
  M5.Lcd.printf("Bloqueados: %lu\n", (unsigned long)blockedCount);
  M5.Lcd.printf("Liberados: %lu\n", (unsigned long)forwardedCount);
  M5.Lcd.println();
  M5.Lcd.println("Painel: IP acima");
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\\n[DaUmBlock Mini] Boot iniciado");

  // Inicializacao explicita e teste basico do LCD antes de iniciar Wi-Fi/DNS.
  M5.begin(true, true, true, true);
  delay(150);
  M5.Lcd.setRotation(1);
  M5.Lcd.setTextFont(1);
  M5.Lcd.setTextSize(1);
  M5.Lcd.setTextColor(WHITE, BLACK);

  Serial.println("[LCD] teste vermelho");
  M5.Lcd.fillScreen(RED);
  delay(350);
  Serial.println("[LCD] teste verde");
  M5.Lcd.fillScreen(GREEN);
  delay(350);
  Serial.println("[LCD] teste azul");
  M5.Lcd.fillScreen(BLUE);
  delay(350);
  Serial.println("[LCD] tela principal");
  M5.Lcd.fillScreen(BLACK);
  M5.Lcd.setCursor(4, 4);
  M5.Lcd.setTextColor(WHITE, BLACK);
  M5.Lcd.println("DaUmBlock Mini");
  M5.Lcd.println("Inicializando...");
  Serial.println("[LCD] inicializacao concluida");

  loadCustom();
  prefs.begin("daum-mini", true);
  wifiSsid = prefs.getString("wifi_ssid", "");
  wifiPass = prefs.getString("wifi_pass", "");
  prefs.end();

  if (!wifiSsid.length()) {
    Serial.println("[WiFi] sem credenciais; iniciando portal");
    startConfigPortal();
    return;
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
  Serial.println("[WiFi] tentando conectar");

  M5.Lcd.println("Conectando Wi-Fi...");
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(250); M5.update();
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("[WiFi] conectado: "); Serial.println(WiFi.localIP());
    dnsUdp.begin(DNS_PORT); setupWeb(); drawStatus();
  } else {
    Serial.println("[WiFi] falhou; abrindo portal de configuracao");
    startConfigPortal();
  }
}

void loop() {
  M5.update();
  if (configPortal) {
    web.handleClient();
    delay(2);
    return;
  }
  if (WiFi.status() == WL_CONNECTED) {
    handleDns();
    web.handleClient();
    if (millis() - lastUi > 5000) {
      lastUi = millis();
      drawStatus();
    }
  }
  delay(1);
}
