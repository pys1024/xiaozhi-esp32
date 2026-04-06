#ifndef SMART_HOME_DEMO_WEB_SERVER_H
#define SMART_HOME_DEMO_WEB_SERVER_H

#include <esp_http_server.h>

#include <cstring>
#include <stdexcept>
#include <string>

#include <cJSON.h>

#include "board.h"
#include "lamp_controller.h"
#include "smart_home_demo_controller.h"

class SmartHomeDemoWebServer {
private:
    httpd_handle_t server_handle_ = nullptr;
    MultiLampController* lights_ = nullptr;
    SmartHomeDemoController* smart_home_ = nullptr;

    static constexpr const char* kIndexHtml = R"HTML(
<!doctype html>
<html lang="zh-CN">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Smart Home Demo</title>
  <style>
    :root {
      --bg: linear-gradient(135deg, #f2eadf 0%, #d7e3cf 100%);
      --panel: rgba(255,255,255,0.78);
      --line: rgba(57, 70, 54, 0.12);
      --text: #213126;
      --muted: #68786a;
      --accent: #2d6a4f;
      --accent-2: #c46a3a;
      --danger: #9c3d2f;
      --shadow: 0 18px 50px rgba(44, 62, 45, 0.12);
    }
    * { box-sizing: border-box; }
    body {
      margin: 0;
      font-family: "Noto Sans SC", "Source Han Sans SC", sans-serif;
      color: var(--text);
      background: var(--bg);
      min-height: 100vh;
    }
    .shell {
      max-width: 1100px;
      margin: 0 auto;
      padding: 24px;
    }
    .hero {
      display: flex;
      justify-content: space-between;
      align-items: end;
      gap: 16px;
      margin-bottom: 22px;
    }
    .hero h1 {
      margin: 0;
      font-size: clamp(28px, 5vw, 48px);
      line-height: 1;
      letter-spacing: -0.04em;
    }
    .hero p {
      margin: 8px 0 0;
      color: var(--muted);
    }
    .badge {
      padding: 10px 14px;
      border-radius: 999px;
      background: rgba(255,255,255,0.62);
      border: 1px solid var(--line);
      color: var(--muted);
      white-space: nowrap;
    }
    .grid {
      display: grid;
      grid-template-columns: repeat(12, 1fr);
      gap: 18px;
    }
    .card {
      grid-column: span 12;
      background: var(--panel);
      backdrop-filter: blur(14px);
      border: 1px solid var(--line);
      border-radius: 24px;
      box-shadow: var(--shadow);
      padding: 20px;
    }
    .card h2 {
      margin: 0 0 6px;
      font-size: 20px;
    }
    .sub {
      color: var(--muted);
      margin-bottom: 16px;
      font-size: 14px;
    }
    .metrics {
      display: grid;
      grid-template-columns: repeat(3, minmax(0, 1fr));
      gap: 12px;
    }
    .metric {
      padding: 16px;
      border-radius: 18px;
      background: rgba(255,255,255,0.72);
      border: 1px solid var(--line);
    }
    .metric .label {
      color: var(--muted);
      font-size: 13px;
      margin-bottom: 8px;
    }
    .metric .value {
      font-size: clamp(26px, 4vw, 36px);
      font-weight: 700;
      letter-spacing: -0.04em;
    }
    .lights {
      display: grid;
      grid-template-columns: repeat(2, minmax(0, 1fr));
      gap: 12px;
    }
    .light {
      padding: 16px;
      border-radius: 18px;
      border: 1px solid var(--line);
      background: rgba(255,255,255,0.72);
    }
    .light-head {
      display: flex;
      justify-content: space-between;
      align-items: center;
      margin-bottom: 14px;
    }
    .state-dot {
      width: 10px;
      height: 10px;
      border-radius: 50%;
      background: #9aa89d;
      box-shadow: 0 0 0 6px rgba(154,168,157,0.14);
    }
    .state-dot.on {
      background: #f4ab4f;
      box-shadow: 0 0 0 6px rgba(244,171,79,0.18);
    }
    .actions, .curtain-actions {
      display: flex;
      gap: 10px;
      flex-wrap: wrap;
    }
    button {
      border: 0;
      border-radius: 14px;
      padding: 11px 14px;
      font: inherit;
      cursor: pointer;
      transition: transform 120ms ease, opacity 120ms ease, background 120ms ease;
    }
    button:hover { transform: translateY(-1px); }
    button:active { transform: translateY(0); }
    .btn-primary {
      background: var(--accent);
      color: #fff;
    }
    .btn-secondary {
      background: #eef3ee;
      color: var(--text);
      border: 1px solid var(--line);
    }
    .btn-warm {
      background: var(--accent-2);
      color: #fff;
    }
    .btn-danger {
      background: var(--danger);
      color: #fff;
    }
    .curtain-value {
      font-size: clamp(36px, 7vw, 64px);
      font-weight: 700;
      letter-spacing: -0.05em;
      margin: 8px 0;
    }
    input[type="range"] {
      width: 100%;
      accent-color: var(--accent);
      margin: 8px 0 18px;
    }
    .footer {
      margin-top: 18px;
      color: var(--muted);
      font-size: 13px;
      text-align: center;
    }
    .mono {
      font-family: "JetBrains Mono", monospace;
      font-size: 13px;
    }
    @media (min-width: 840px) {
      .env { grid-column: span 5; }
      .lights-card { grid-column: span 7; }
      .curtain-card { grid-column: span 12; }
    }
    @media (max-width: 720px) {
      .metrics, .lights { grid-template-columns: 1fr; }
      .hero { align-items: flex-start; flex-direction: column; }
    }
  </style>
</head>
<body>
  <div class="shell">
    <div class="hero">
      <div>
        <h1>Smart Home Demo</h1>
        <p>传感器读取、灯光控制与窗帘模拟都在同一页面完成。</p>
      </div>
      <div class="badge mono" id="boardInfo">正在连接设备...</div>
    </div>

    <div class="grid">
      <section class="card env">
        <h2>环境传感</h2>
        <div class="sub">DHT11 与 BMP180 实时数据</div>
        <div class="metrics">
          <div class="metric">
            <div class="label">温度</div>
            <div class="value" id="tempValue">--</div>
          </div>
          <div class="metric">
            <div class="label">湿度</div>
            <div class="value" id="humidityValue">--</div>
          </div>
          <div class="metric">
            <div class="label">气压</div>
            <div class="value" id="pressureValue">--</div>
          </div>
        </div>
      </section>

      <section class="card lights-card">
        <h2>灯光控制</h2>
        <div class="sub">通过 GPIO 继电器模拟 4 路灯泡</div>
        <div class="lights" id="lightsList"></div>
        <div class="actions" style="margin-top:14px;">
          <button class="btn-warm" onclick="setLight('all', true)">全部打开</button>
          <button class="btn-secondary" onclick="setLight('all', false)">全部关闭</button>
        </div>
      </section>

      <section class="card curtain-card">
        <h2>窗帘控制</h2>
        <div class="sub">SG90 舵机模拟窗帘开合角度</div>
        <div class="curtain-value" id="curtainValue">--%</div>
        <div class="sub" id="curtainState">状态未知</div>
        <input id="curtainSlider" type="range" min="0" max="100" value="0">
        <div class="curtain-actions">
          <button class="btn-primary" onclick="openCurtain()">打开窗帘</button>
          <button class="btn-danger" onclick="closeCurtain()">关闭窗帘</button>
          <button class="btn-secondary" onclick="setCurtainFromSlider()">设置当前位置</button>
        </div>
      </section>
    </div>

    <div class="footer">页面会自动刷新传感器和设备状态，默认端口为 <span class="mono">8080</span></div>
  </div>

  <script>
    const slider = document.getElementById('curtainSlider');

    async function request(path, options = {}) {
      const res = await fetch(path, {
        headers: {'Content-Type': 'application/json'},
        ...options,
      });
      if (!res.ok) {
        const text = await res.text();
        throw new Error(text || ('HTTP ' + res.status));
      }
      return res.json();
    }

    function renderLights(data) {
      const list = document.getElementById('lightsList');
      list.innerHTML = '';
      (data?.lights || []).forEach((light) => {
        const item = document.createElement('div');
        item.className = 'light';
        const disabled = light.configured === false;
        item.innerHTML = `
          <div class="light-head">
            <strong>${light.name}</strong>
            <span class="state-dot ${light.power ? 'on' : ''}"></span>
          </div>
          <div class="sub">${disabled ? '未配置 GPIO' : (light.power ? '当前已开启' : '当前已关闭')}</div>
          <div class="actions">
            <button class="btn-warm" ${disabled ? 'disabled' : ''}>打开</button>
            <button class="btn-secondary" ${disabled ? 'disabled' : ''}>关闭</button>
          </div>
        `;
        const buttons = item.querySelectorAll('button');
        if (!disabled) {
          buttons[0].onclick = () => setLight(light.room, true);
          buttons[1].onclick = () => setLight(light.room, false);
        }
        list.appendChild(item);
      });
    }

    function renderCurtain(curtain) {
      document.getElementById('curtainValue').textContent = `${curtain?.position_percent ?? '--'}%`;
      document.getElementById('curtainState').textContent = curtain?.state || '状态未知';
      slider.value = curtain?.position_percent ?? 0;
    }

    function renderEnvironment(env) {
      document.getElementById('tempValue').textContent = env?.temperature_celsius != null ? `${Number(env.temperature_celsius).toFixed(1)}°C` : '--';
      document.getElementById('humidityValue').textContent = env?.humidity_percent != null ? `${Number(env.humidity_percent).toFixed(0)}%` : '--';
      document.getElementById('pressureValue').textContent = env?.pressure_hpa != null ? `${Number(env.pressure_hpa).toFixed(1)}hPa` : '--';
    }

    function renderBoard(board) {
      const ip = board?.ip || location.hostname;
      const name = board?.name || 'ESP32';
      document.getElementById('boardInfo').textContent = `${name} @ http://${ip}:8080`;
    }

    async function refreshState() {
      try {
        const data = await request('/api/state');
        renderBoard(data.board);
        renderLights(data.lights);
        renderCurtain(data.curtain);
        renderEnvironment(data.environment);
      } catch (err) {
        console.error(err);
      }
    }

    async function setLight(room, on) {
      await request('/api/light', {
        method: 'POST',
        body: JSON.stringify({ room, on }),
      });
      refreshState();
    }

    async function openCurtain() {
      await request('/api/curtain', { method: 'POST', body: JSON.stringify({ action: 'open' }) });
      refreshState();
    }

    async function closeCurtain() {
      await request('/api/curtain', { method: 'POST', body: JSON.stringify({ action: 'close' }) });
      refreshState();
    }

    async function setCurtainFromSlider() {
      await request('/api/curtain', {
        method: 'POST',
        body: JSON.stringify({ action: 'set_position', position: Number(slider.value) }),
      });
      refreshState();
    }

    slider.addEventListener('change', setCurtainFromSlider);
    refreshState();
    setInterval(refreshState, 3000);
  </script>
</body>
</html>
)HTML";

    static esp_err_t IndexHandler(httpd_req_t* req) {
        auto* server = static_cast<SmartHomeDemoWebServer*>(req->user_ctx);
        return server->HandleIndex(req);
    }

    static esp_err_t StateHandler(httpd_req_t* req) {
        auto* server = static_cast<SmartHomeDemoWebServer*>(req->user_ctx);
        return server->HandleState(req);
    }

    static esp_err_t LightHandler(httpd_req_t* req) {
        auto* server = static_cast<SmartHomeDemoWebServer*>(req->user_ctx);
        return server->HandleLight(req);
    }

    static esp_err_t CurtainHandler(httpd_req_t* req) {
        auto* server = static_cast<SmartHomeDemoWebServer*>(req->user_ctx);
        return server->HandleCurtain(req);
    }

    static std::string ReadRequestBody(httpd_req_t* req) {
        std::string body;
        body.resize(req->content_len);
        int received = 0;

        while (received < req->content_len) {
            int ret = httpd_req_recv(req, body.data() + received, req->content_len - received);
            if (ret <= 0) {
                throw std::runtime_error("Failed to read request body");
            }
            received += ret;
        }

        return body;
    }

    static esp_err_t SendJson(httpd_req_t* req, cJSON* json, const char* status = "200 OK") {
        httpd_resp_set_status(req, status);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        char* payload = cJSON_PrintUnformatted(json);
        esp_err_t err = httpd_resp_sendstr(req, payload != nullptr ? payload : "{}");
        if (payload != nullptr) {
            cJSON_free(payload);
        }
        cJSON_Delete(json);
        return err;
    }

    static esp_err_t SendErrorJson(httpd_req_t* req, const char* status, const std::string& message) {
        cJSON* json = cJSON_CreateObject();
        cJSON_AddBoolToObject(json, "ok", false);
        cJSON_AddStringToObject(json, "error", message.c_str());
        return SendJson(req, json, status);
    }

    esp_err_t HandleIndex(httpd_req_t* req) {
        httpd_resp_set_type(req, "text/html; charset=utf-8");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, kIndexHtml, HTTPD_RESP_USE_STRLEN);
    }

    esp_err_t HandleState(httpd_req_t* req) {
        try {
            cJSON* root = cJSON_CreateObject();
            cJSON* board = cJSON_Parse(Board::GetInstance().GetBoardJson().c_str());
            cJSON_AddItemToObject(root, "board", board != nullptr ? board : cJSON_CreateObject());
            cJSON_AddItemToObject(root, "lights", lights_ != nullptr ? lights_->GetState() : cJSON_CreateObject());

            try {
                cJSON_AddItemToObject(root, "environment", smart_home_ != nullptr ? smart_home_->GetEnvironmentJson() : cJSON_CreateObject());
            } catch (const std::exception& e) {
                cJSON* error = cJSON_CreateObject();
                cJSON_AddStringToObject(error, "error", e.what());
                cJSON_AddItemToObject(root, "environment", error);
            }

            cJSON_AddItemToObject(root, "curtain", smart_home_ != nullptr ? smart_home_->GetCurtainStateJson() : cJSON_CreateObject());
            cJSON_AddBoolToObject(root, "ok", true);
            return SendJson(req, root);
        } catch (const std::exception& e) {
            return SendErrorJson(req, "500 Internal Server Error", e.what());
        }
    }

    esp_err_t HandleLight(httpd_req_t* req) {
        try {
            if (lights_ == nullptr) {
                throw std::runtime_error("Light controller is not initialized");
            }

            const std::string body = ReadRequestBody(req);
            cJSON* root = cJSON_Parse(body.c_str());
            if (root == nullptr) {
                throw std::runtime_error("Invalid JSON body");
            }

            cJSON* room = cJSON_GetObjectItem(root, "room");
            cJSON* on = cJSON_GetObjectItem(root, "on");
            if (!cJSON_IsString(room) || !cJSON_IsBool(on)) {
                cJSON_Delete(root);
                throw std::runtime_error("`room` and boolean `on` are required");
            }

            lights_->SetRoomPower(room->valuestring, cJSON_IsTrue(on));
            cJSON_Delete(root);
            return SendJson(req, lights_->GetState());
        } catch (const std::exception& e) {
            return SendErrorJson(req, "400 Bad Request", e.what());
        }
    }

    esp_err_t HandleCurtain(httpd_req_t* req) {
        try {
            if (smart_home_ == nullptr) {
                throw std::runtime_error("Curtain controller is not initialized");
            }

            const std::string body = ReadRequestBody(req);
            cJSON* root = cJSON_Parse(body.c_str());
            if (root == nullptr) {
                throw std::runtime_error("Invalid JSON body");
            }

            cJSON* action = cJSON_GetObjectItem(root, "action");
            cJSON* position = cJSON_GetObjectItem(root, "position");
            cJSON* result = nullptr;

            if (cJSON_IsString(action) && std::strcmp(action->valuestring, "open") == 0) {
                result = smart_home_->OpenCurtain();
            } else if (cJSON_IsString(action) && std::strcmp(action->valuestring, "close") == 0) {
                result = smart_home_->CloseCurtain();
            } else if ((cJSON_IsString(action) && std::strcmp(action->valuestring, "set_position") == 0) || cJSON_IsNumber(position)) {
                if (!cJSON_IsNumber(position)) {
                    cJSON_Delete(root);
                    throw std::runtime_error("`position` is required for set_position");
                }
                result = smart_home_->SetCurtainPosition(position->valueint);
            } else {
                cJSON_Delete(root);
                throw std::runtime_error("Unsupported curtain action");
            }

            cJSON_Delete(root);
            return SendJson(req, result);
        } catch (const std::exception& e) {
            return SendErrorJson(req, "400 Bad Request", e.what());
        }
    }

public:
    SmartHomeDemoWebServer(MultiLampController* lights, SmartHomeDemoController* smart_home)
        : lights_(lights), smart_home_(smart_home) {}

    bool Start(int port = 8080) {
        if (server_handle_ != nullptr) {
            return true;
        }

        httpd_config_t config = HTTPD_DEFAULT_CONFIG();
        config.server_port = port;
        config.max_uri_handlers = 8;
        config.max_open_sockets = 7;
        config.stack_size = 8192;

        if (httpd_start(&server_handle_, &config) != ESP_OK) {
            server_handle_ = nullptr;
            return false;
        }

        httpd_uri_t index_uri = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = IndexHandler,
            .user_ctx = this,
        };
        httpd_uri_t state_uri = {
            .uri = "/api/state",
            .method = HTTP_GET,
            .handler = StateHandler,
            .user_ctx = this,
        };
        httpd_uri_t light_uri = {
            .uri = "/api/light",
            .method = HTTP_POST,
            .handler = LightHandler,
            .user_ctx = this,
        };
        httpd_uri_t curtain_uri = {
            .uri = "/api/curtain",
            .method = HTTP_POST,
            .handler = CurtainHandler,
            .user_ctx = this,
        };

        httpd_register_uri_handler(server_handle_, &index_uri);
        httpd_register_uri_handler(server_handle_, &state_uri);
        httpd_register_uri_handler(server_handle_, &light_uri);
        httpd_register_uri_handler(server_handle_, &curtain_uri);
        return true;
    }

    void Stop() {
        if (server_handle_ != nullptr) {
            httpd_stop(server_handle_);
            server_handle_ = nullptr;
        }
    }
};

#endif // SMART_HOME_DEMO_WEB_SERVER_H
