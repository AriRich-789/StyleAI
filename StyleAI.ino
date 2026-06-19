#include "esp_camera.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <ArduinoJson.h>

#include "secrets.h"

WebServer server(80);

// Camera pins for AI Thinker ESP32-CAM
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

// --- Premium HTML Dashboard ---
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <title>StyleAI Dashboard</title>
    <style>
        body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; text-align: center; background-color: #0d1117; color: #c9d1d9; margin: 0; padding: 20px; }
        .container { max-width: 600px; margin: 0 auto; background: #161b22; border-radius: 16px; padding: 30px; box-shadow: 0 8px 32px rgba(0, 0, 0, 0.5); border: 1px solid #30363d; }
        h1 { color: #58a6ff; font-size: 28px; margin-bottom: 5px; }
        p.subtitle { color: #8b949e; font-size: 14px; margin-bottom: 25px; }
        
        .btn { 
            background: linear-gradient(135deg, #238636 0%, #2ea043 100%); 
            border: none; color: white; padding: 15px 30px; font-size: 18px; 
            border-radius: 8px; cursor: pointer; font-weight: bold; 
            transition: all 0.2s ease; box-shadow: 0 4px 15px rgba(46, 160, 67, 0.3);
            width: 100%; max-width: 300px;
        }
        .btn:hover { filter: brightness(1.1); transform: translateY(-2px); }
        .btn:active { transform: translateY(1px); }
        .btn:disabled { background: #30363d; cursor: not-allowed; color: #8b949e; box-shadow: none; transform: none; }
        
        .image-container { 
            margin: 25px 0; min-height: 200px; background: #010409; 
            border-radius: 12px; border: 1px dashed #30363d; 
            display: flex; align-items: center; justify-content: center;
            overflow: hidden; position: relative;
        }
        #photo { max-width: 100%; height: auto; display: none; border-radius: 12px; }
        .loading { color: #8b949e; font-style: italic; display: none; }
        
        .ai-card {
            background: rgba(13, 17, 23, 0.7); border-radius: 10px; padding: 20px;
            margin-top: 20px; text-align: left; border: 1px solid #58a6ff;
            display: none;
        }
        .ai-title { color: #58a6ff; font-size: 16px; font-weight: bold; margin-bottom: 10px; text-transform: uppercase; letter-spacing: 1px;}
        .ai-text { color: #c9d1d9; font-size: 16px; line-height: 1.6; white-space: pre-wrap; }
        .ai-error { color: #f85149; }
    </style>
</head>
<body>
    <div class="container">
        <h1>StyleAI</h1>
        <p class="subtitle">Vision Analysis by Gemini</p>
        
        <button id="captureBtn" class="btn" onclick="takePicture()">Analyze Picture</button>
        
        <div class="image-container">
            <span class="loading" id="loader">Waiting for camera...</span>
            <img id="photo" src="" alt="Captured Image">
        </div>
        
        <div class="ai-card" id="aiCard">
            <div class="ai-title">AI Analysis</div>
            <div class="ai-text" id="aiText">--</div>
        </div>
    </div>

    <script>
        function takePicture() {
            const btn = document.getElementById('captureBtn');
            const img = document.getElementById('photo');
            const loader = document.getElementById('loader');
            const aiCard = document.getElementById('aiCard');
            const aiText = document.getElementById('aiText');
            
            // UI State updates
            btn.disabled = true;
            btn.innerText = "Analyzing with Gemini...";
            img.style.display = 'none';
            aiCard.style.display = 'none';
            loader.innerText = "Capturing & Analyzing (may take 10 seconds)...";
            loader.style.display = 'block';
            
            // Step 1: Tell the ESP32 to take a picture and send to Gemini
            fetch('/analyze')
                .then(r => r.json())
                .then(data => {
                    // Step 2: Display AI Text
                    if(data.success) {
                        aiText.innerText = data.text;
                        aiText.classList.remove('ai-error');
                    } else {
                        aiText.innerText = "Error: " + data.text;
                        aiText.classList.add('ai-error');
                    }
                    aiCard.style.display = 'block';
                    
                    // Step 3: Fetch the EXACT same image from the ESP32 to display it
                    const timestamp = new Date().getTime();
                    img.onload = () => {
                        loader.style.display = 'none';
                        img.style.display = 'block';
                        btn.disabled = false;
                        btn.innerText = "Analyze Picture";
                    };
                    img.onerror = () => {
                        loader.innerText = "Failed to load image from ESP32!";
                        btn.disabled = false;
                        btn.innerText = "Analyze Picture";
                    };
                    img.src = '/capture?t=' + timestamp;
                })
                .catch(e => {
                    console.error(e);
                    loader.innerText = "Network Error communicating with ESP32!";
                    btn.disabled = false;
                    btn.innerText = "Analyze Picture";
                });
        }
    </script>
</body>
</html>
)rawliteral";

// Global variables to store the held frame buffer
camera_fb_t * held_fb = NULL;

const char* gemini_host = "generativelanguage.googleapis.com";
const int gemini_port = 443;
// gemini_api_key is loaded securely from secrets.h
String gemini_prompt = "Analyze the visual style of this image and describe it using exactly this template - Style: / Shapes: / Colors: / Rendering: / Mood: / Layout: - one line each, keep each answer brief";

const char b64_alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// Efficiently stream Base64 without allocating huge RAM strings
void streamBase64Buffered(WiFiClientSecure& client, const uint8_t* data, size_t length) {
  uint8_t buffer[512];
  size_t buf_idx = 0;
  uint32_t val = 0;
  int valb = -6;
  for (size_t i = 0; i < length; i++) {
    val = (val << 8) + data[i];
    valb += 8;
    while (valb >= 0) {
      buffer[buf_idx++] = b64_alphabet[(val >> valb) & 0x3F];
      valb -= 6;
      if (buf_idx == sizeof(buffer)) {
        client.write(buffer, buf_idx);
        buf_idx = 0;
      }
    }
  }
  if (valb > -6) {
    buffer[buf_idx++] = b64_alphabet[((val << 8) >> (valb + 8)) & 0x3F];
  }
  if (length % 3 == 1) {
    buffer[buf_idx++] = '=';
    buffer[buf_idx++] = '=';
  } else if (length % 3 == 2) {
    buffer[buf_idx++] = '=';
  }
  if (buf_idx > 0) {
    client.write(buffer, buf_idx);
  }
}

String askGemini(camera_fb_t* fb) {
  WiFiClientSecure client;
  client.setInsecure(); // Skip certificate verification to save RAM and Time
  
  Serial.println("\n>>> Connecting to Google Gemini API...");
  if (!client.connect(gemini_host, gemini_port)) {
    Serial.println("Connection to Google AI failed!");
    return "API Network Error";
  }

  // Construct JSON parts
  String url = String("/v1beta/models/gemini-2.5-flash:generateContent?key=") + gemini_api_key;
  String jsonPrefix = "{\"contents\":[{\"parts\":[{\"text\":\"" + gemini_prompt + "\"},{\"inlineData\":{\"mimeType\":\"image/jpeg\",\"data\":\"";
  String jsonSuffix = "\"}}]}]}";
  
  // Calculate Exact Content-Length
  size_t base64Length = 4 * ((fb->len + 2) / 3);
  size_t contentLength = jsonPrefix.length() + base64Length + jsonSuffix.length();

  // Send HTTP Headers
  client.print(String("POST ") + url + " HTTP/1.0\r\n");
  client.print(String("Host: ") + gemini_host + "\r\n");
  client.print("Content-Type: application/json\r\n");
  client.print("Content-Length: " + String(contentLength) + "\r\n\r\n");

  // Stream JSON Payload
  Serial.println(">>> Streaming image data...");
  client.print(jsonPrefix);
  streamBase64Buffered(client, fb->buf, fb->len);
  client.print(jsonSuffix);

  // Wait for response
  unsigned long timeout = millis();
  while (client.available() == 0) {
    if (millis() - timeout > 15000) {
      Serial.println(">>> API Timeout!");
      client.stop();
      return "API Timeout";
    }
  }

  // Skip HTTP headers
  while(client.connected()) {
    String line = client.readStringUntil('\n');
    if (line == "\r" || line == "") {
      break; 
    }
  }

  // Read raw response body to debug 404 error
  String rawResponse = client.readString();
  Serial.println(">>> Raw Google Response:");
  Serial.println(rawResponse);

  // Parse JSON Response
  Serial.println(">>> Parsing AI Response...");
  JsonDocument responseDoc;
  DeserializationError error = deserializeJson(responseDoc, rawResponse);
  client.stop();
  
  if (error) {
    Serial.print("JSON Parse failed: ");
    Serial.println(error.c_str());
    return "Parse Error";
  }
  
  if (responseDoc.containsKey("error")) {
    int errorCode = responseDoc["error"]["code"];
    String errorStatus = responseDoc["error"]["status"];
    return "API Error " + String(errorCode) + ": " + errorStatus;
  }
  
  const char* answer = responseDoc["candidates"][0]["content"]["parts"][0]["text"];
  if (answer) {
    String finalAnswer = String(answer);
    finalAnswer.trim();
    return finalAnswer;
  } else {
    return "Invalid JSON from Google";
  }
}

void setupCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG; 

  if(psramFound()){
    config.frame_size = FRAMESIZE_UXGA; 
    config.jpeg_quality = 10; 
    config.fb_count = 2;      
    config.grab_mode = CAMERA_GRAB_LATEST; 
  } else {
    config.frame_size = FRAMESIZE_UXGA;
    config.jpeg_quality = 12;
    config.fb_count = 1;
    config.grab_mode = CAMERA_GRAB_LATEST;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x\n", err);
    return;
  }
}

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleAnalyze() {
  // Free any previously held frame buffer
  if (held_fb) {
    esp_camera_fb_return(held_fb);
    held_fb = NULL;
  }

  // Take a NEW picture
  held_fb = esp_camera_fb_get();
  if (!held_fb) {
    server.send(500, "application/json", "{\"success\":false,\"text\":\"Camera capture failed\"}");
    return;
  }

  // Send to Gemini
  String ai_response = askGemini(held_fb);
  
  // Construct JSON response to frontend
  JsonDocument doc;
  if (ai_response.startsWith("API ") || ai_response.startsWith("Error") || ai_response.startsWith("Parse")) {
    doc["success"] = false;
  } else {
    doc["success"] = true;
  }
  doc["text"] = ai_response;
  
  String jsonOut;
  serializeJson(doc, jsonOut);
  
  server.send(200, "application/json", jsonOut);
  
  // We DO NOT free held_fb here! We hold it so /capture can fetch the exact same image.
}

void handleCapture() {
  if (!held_fb) {
    server.send(404, "text/plain", "No image currently held in memory.");
    return;
  }

  // Stream the held image bytes directly to the browser
  server.setContentLength(held_fb->len);
  server.send(200, "image/jpeg", "");
  
  WiFiClient client = server.client();
  client.write(held_fb->buf, held_fb->len);
  
  // We STILL keep held_fb in memory. It will be freed the next time /analyze is called!
}

void setup() {
  Serial.begin(115200);
  Serial.setDebugOutput(true);
  Serial.println("\nBooting up StyleAI...");

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  WiFi.begin(ssid, password);
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED) {
    delay(1000);
    Serial.print(".");
    attempts++;
    
    if (attempts % 5 == 0) {
      Serial.print(" [Current Status Code: ");
      Serial.print(WiFi.status());
      Serial.println("]");
    }
    
    if (attempts >= 20) {
      Serial.println("\nWiFi Failed to connect after 20 seconds!");
      while(true) delay(100); 
    }
  }
  Serial.println("\nWiFi connected!");

  setupCamera();

  Serial.print(">>> Open your phone browser and go to: http://");
  Serial.println(WiFi.localIP());

  server.on("/", handleRoot);
  server.on("/analyze", handleAnalyze);
  server.on("/capture", handleCapture);

  server.begin();
  Serial.println("Web Server started");
}

void loop() {
  server.handleClient();
}
