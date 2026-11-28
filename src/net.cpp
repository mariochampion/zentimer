#include "net.h"

#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <algorithm>
#include <vector>

namespace {
// Stream that writes into a file but refuses to go past a size limit.
class LimitedFileStream : public Stream {
 public:
  LimitedFileStream(File& f, size_t max) : f_(f), max_(max) {}
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* buf, size_t n) override {
    if (total_ + n > max_) {
      overflow = true;
      return 0;
    }
    total_ += n;
    return f_.write(buf, n);
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  bool overflow = false;

 private:
  File& f_;
  size_t max_;
  size_t total_ = 0;
};
}  // namespace

namespace net {

size_t scan(Network* out, size_t max) {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  int n = WiFi.scanNetworks();
  std::vector<Network> all;
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;  // hidden network
    int rssi = WiFi.RSSI(i);
    auto it = std::find_if(all.begin(), all.end(),
                           [&](const Network& x) { return ssid == x.ssid; });
    if (it != all.end()) {
      it->rssi = std::max(it->rssi, rssi);
      continue;
    }
    Network net{};
    strlcpy(net.ssid, ssid.c_str(), sizeof(net.ssid));
    net.rssi = rssi;
    net.open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
    all.push_back(net);
  }
  WiFi.scanDelete();
  off();
  std::sort(all.begin(), all.end(), [](const Network& a, const Network& b) { return a.rssi > b.rssi; });
  size_t count = std::min(all.size(), max);
  std::copy(all.begin(), all.begin() + count, out);
  Serial.printf("[net] scan: %d raw, %u unique\n", n, (unsigned)all.size());
  return count;
}

bool connect(const String& ssid, const String& pass, uint32_t timeoutMs) {
  Serial.printf("[net] connecting to '%s' (free heap %u)\n", ssid.c_str(), ESP.getFreeHeap());
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.isEmpty() ? nullptr : pass.c_str());
  uint32_t start = millis();
  while (millis() - start < timeoutMs) {
    wl_status_t st = WiFi.status();
    if (st == WL_CONNECTED) {
      Serial.printf("[net] connected, IP %s\n", WiFi.localIP().toString().c_str());
      return true;
    }
    if (st == WL_CONNECT_FAILED || st == WL_NO_SSID_AVAIL) break;
    delay(100);
  }
  Serial.printf("[net] connect failed (status %d)\n", (int)WiFi.status());
  off();
  return false;
}

void off() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool download(const String& url, const char* path, size_t maxBytes, String& msg) {
  bool https = url.startsWith("https://");
  if (!https && !url.startsWith("http://")) {
    msg = "URL must start with http:// or https://";
    return false;
  }

  WiFiClient plain;
  WiFiClientSecure secure;
  // No certificate check: the file is public text, and bundling CA certs for any
  // site is a lot of setup. Worst case of a tampered download is odd quotes.
  if (https) secure.setInsecure();

  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(10000);
  bool ok = https ? http.begin(secure, url) : http.begin(plain, url);
  if (!ok) {
    msg = "Bad URL";
    return false;
  }
  const char* headers[] = {"Content-Type"};
  http.collectHeaders(headers, 1);

  // Diagnostics: DNS and memory are the usual suspects when connect fails
  String host = url.substring(url.indexOf("//") + 2);
  int slash = host.indexOf('/');
  if (slash >= 0) host = host.substring(0, slash);
  IPAddress ip;
  bool dns = WiFi.hostByName(host.c_str(), ip) == 1;
  Serial.printf("[net] host %s -> %s (dns %s)\n", host.c_str(), ip.toString().c_str(), dns ? "ok" : "FAILED");
  Serial.printf("[net] GET %s (free heap %u, largest block %u)\n", url.c_str(), ESP.getFreeHeap(),
                ESP.getMaxAllocHeap());
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    msg = code < 0 ? "Download failed: " + HTTPClient::errorToString(code) : "Server said HTTP " + String(code);
    if (https && code < 0) {
      char err[100] = "";
      int e = secure.lastError(err, sizeof(err));
      Serial.printf("[net] TLS error %d: %s\n", e, err);
    }
    Serial.printf("[net] failed: code %d, free heap %u, largest block %u\n", code, ESP.getFreeHeap(),
                  ESP.getMaxAllocHeap());
    http.end();
    return false;
  }
  String type = http.header("Content-Type");
  if (type.indexOf("html") >= 0) {
    msg = "URL gave a web page, not a text file";
    http.end();
    return false;
  }
  int size = http.getSize();  // -1 if the server doesn't say (chunked)
  if (size > 0 && (size_t)size > maxBytes) {
    msg = "File too big (" + String(size / 1024) + " KB)";
    http.end();
    return false;
  }

  File f = LittleFS.open(path, "w");
  if (!f) {
    msg = "Can't write to storage";
    http.end();
    return false;
  }
  LimitedFileStream out(f, maxBytes);
  int written = http.writeToStream(&out);  // handles chunked transfer too
  f.close();
  http.end();

  if (out.overflow || written < 0) {
    LittleFS.remove(path);
    msg = out.overflow ? "File too big (over " + String(maxBytes / 1024) + " KB)"
                       : "Download failed: " + HTTPClient::errorToString(written);
    return false;
  }
  Serial.printf("[net] downloaded %d bytes\n", written);
  return true;
}

}  // namespace net
