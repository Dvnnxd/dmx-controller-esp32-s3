#include <Arduino.h>
#include <atomic>
#include "dmx_controller.h"
#include "test_modes.h"
#include "lan_controller.h"
#include "sm18522ph_addressing.h"
#include "sm18522ph_trial_transport.h"
#include "lan_settings.h"
#include "web_controller.h"
#include "node_network.h"
#include "sd_scene_store.h"
#include <esp_system.h>
#include "diagnostics_runtime.h"
#include "pcb_pinout.h"

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Sketch ini memerlukan ESP32-S3."
#endif

// PCB R2: GPIO ESP32-S3 sesuai tabel sambungan perangkat.
static_assert(PcbPins::DMX1_TX == 38 && PcbPins::DMX1_ENABLE == 39 &&
              PcbPins::DMX2_TX == 40 && PcbPins::DMX2_ENABLE == 42,
              "Periksa pin MAX485 DMX1/DMX2 PCB R2.");
static_assert(PcbPins::LAN_MOSI == 11 && PcbPins::LAN_MISO == 13 &&
              PcbPins::LAN_SCK == 12 && PcbPins::LAN_CS == 10 &&
              PcbPins::LAN_RESET == 14 && PcbPins::LAN_INTERRUPT == 9,
              "Periksa pin W5500 PCB R2.");
static_assert(PcbPins::SD_MOSI == 17 && PcbPins::SD_MISO == 16 &&
              PcbPins::SD_SCK == 18 && PcbPins::SD_CS == 15,
              "Periksa pin microSD PCB R2.");
static_assert(PcbPins::SIG4 == 4 && PcbPins::SIG3 == 5 &&
              PcbPins::SIG2 == 6 && PcbPins::SIG1 == 7 &&
              PcbPins::OLED_SDA == 1 && PcbPins::OLED_SCL == 2,
              "Periksa pin 74HCT245 dan OLED PCB R2.");

DmxController dmx;
TestModes tests(dmx);
LanController lan(dmx);
Sm18522phAddressing addressing(dmx, lan);
Sm18522phNvsSettings addressingSettings;
LanNvsSettings lanSettings;
WifiNvsSettings wifiSettings;
UniversalNvsStore universalStore;
UniversalManager universal;
SdSceneStore sceneStore;
SceneEngine sceneEngine;
NodeNetwork nodeNetwork;
NodeManager nodeManager;
NodeNvsStore nodeSettings;
ControllerNodeRuntime nodeRuntime(sceneEngine,lan,dmx,tests,addressing);
WebController web(lan, addressing, tests, lanSettings);
#if SM18522_ENABLE_ADDRESS_WRITE
Sm18522phTrialTransport trialTransport(dmx);
#endif
// Latest PCB table: W5500 RST14; DMX1 TX38/DE39, DMX2 TX40/DE42.
LanConfig lanConfig;
std::atomic<uint32_t> txErrors{0};
bool running = false;

const char *resetReasonName(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "POWERON";
    case ESP_RST_EXT: return "EXTERNAL_PIN";
    case ESP_RST_SW: return "SOFTWARE";
    case ESP_RST_PANIC: return "PANIC/EXCEPTION";
    case ESP_RST_INT_WDT: return "INTERRUPT_WATCHDOG";
    case ESP_RST_TASK_WDT: return "TASK_WATCHDOG";
    case ESP_RST_WDT: return "OTHER_WATCHDOG";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT: return "BROWNOUT/LOW_VOLTAGE";
    case ESP_RST_SDIO: return "SDIO";
    default: return "UNKNOWN";
  }
}

void transmitTask(void *) {
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
#if SM18522_ENABLE_ADDRESS_WRITE
    if (trialTransport.service()) {
      // RMT sends autonomously; service the other output and abort every tick.
      vTaskDelay(1);
      wake = xTaskGetTickCount();
      continue;
    }
#endif
    if (!dmx.send()) txErrors.fetch_add(1, std::memory_order_relaxed);
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(DMX_FRAME_INTERVAL_MS));
  }
}

void setup() {
  Serial.begin(115200);
  diagnostics.begin(millis());
  // Bounded USB wait: DMX also starts when no Serial Monitor is attached.
  uint32_t start = millis();
  while (!Serial && millis() - start < 1500) delay(10);
  Serial.println("\n================================\nSM18522PH DMX CONTROLLER\nESP32 W5500 / DMX512\n================================");
  const auto resetReason=esp_reset_reason();
  Serial.printf("Reset reason : %d (%s)\n",int(resetReason),resetReasonName(resetReason));
#if SM18522_ENABLE_ADDRESS_WRITE
  Sm18522phTrialTransport::printRetainedDiagnostic();
#endif
  Serial.println("Board        : ESP32-S3 N16R8 / PCB R2");
  Serial.printf("Flash bytes  : %lu\nPSRAM bytes  : %lu\n",
                static_cast<unsigned long>(ESP.getFlashChipSize()),
                static_cast<unsigned long>(ESP.getPsramSize()));
  Serial.printf("W5500 SPI    : MOSI%d MISO%d SCK%d CS%d RST%d (FSPI)\n",
                PcbPins::LAN_MOSI, PcbPins::LAN_MISO, PcbPins::LAN_SCK,
                PcbPins::LAN_CS, PcbPins::LAN_RESET);
  Serial.printf("microSD SPI  : MOSI%d MISO%d SCK%d CS%d (HSPI)\n",
                PcbPins::SD_MOSI, PcbPins::SD_MISO, PcbPins::SD_SCK, PcbPins::SD_CS);
  Serial.printf("DMX TX Pin   : %d\nDMX Enable   : %d\n", DMX_TX_PIN, DMX_ENABLE_PIN);
  Serial.printf("DMX2 TX Pin  : %d\nDMX2 Enable  : %d\n", DMX2_TX_PIN, DMX2_ENABLE_PIN);
  Serial.println("Output mode  : DMX1 Universe 0 / DMX2 Universe 1 (independent)");
  Serial.println("DMX Channels : 512\nBaud         : 250000\nMode         : DMX512 TX");
  if (!dmx.begin()) {
    Serial.println("ERROR: initialization gagal. Test dinonaktifkan; reset setelah diperbaiki.");
    return;
  }
  Serial.println("DMX driver initialized successfully");
  addressing.begin(addressingSettings); // load plan only; NEVER program at boot
#if SM18522_ENABLE_ADDRESS_WRITE
  addressing.attachTrial(trialTransport);
  Serial.println("Sequential addressing: browser only. No programming at boot.");
#endif
  if (xTaskCreate(transmitTask, "dmx_tx", 4096, nullptr, 2, nullptr) != pdPASS) {
    digitalWrite(DMX_ENABLE_PIN, LOW);
    digitalWrite(DMX2_ENABLE_PIN, LOW);
    Serial.println("ERROR: gagal membuat task DMX. Output dinonaktifkan; reset diperlukan.");
    return;
  }
  running = true;
  Serial.println("Refresh target : 33.3 fps; startup All OFF.");
  tests.attachLan(lan);
  tests.attachAddressing(addressing);
  universal.begin(universalStore, addressing.config());
  tests.attachPatch(universal.config());
  web.attachUniversal(universal);
  const auto networkLoad = lanSettings.load(lanConfig);
  const bool networkSaved = networkLoad == LanSettingsStore::LoadResult::Loaded;
  Serial.println(networkSaved ? "Network settings loaded from NVS." :
      "Network settings: using defaults (IP 192.168.88.161). Save through browser.");
  sceneEngine.begin(sceneStore,universal.config(),millis());
  Serial.printf("Scene storage: %s | %s\n",sceneStore.backend(),sceneStore.storageMessage());
  // Mount SD first: SD must enter SPI mode before W5500 uses the shared bus.
  lan.begin(lanConfig);
  lan.attachSceneSink(sceneEngine);
  tests.setSourceHook([](bool net,void* context){auto& engine=*static_cast<SceneEngine*>(context);if(net){auto s=engine.settings();s.source=SceneSource::ART_NET;engine.setSettings(s);}else engine.emergencyOff();},&sceneEngine);
  web.attachScenes(sceneEngine);
  uint8_t identity[6]{};esp_read_mac(identity,ESP_MAC_WIFI_STA);identity[0]=(identity[0]|0x02)&0xfe;
  NodeConfig nodeConfig=defaultNodeConfig(identity);nodeSettings.load(nodeConfig);
  nodeManager.begin(nodeConfig,identity,lanConfig.ip,esp_random(),nodeNetwork,nodeRuntime,millis());
  if(lan.ready()&&!nodeNetwork.begin(lanConfig))Serial.println("ERROR: node UDP socket unavailable; Master/Slave coordination disabled.");
  web.attachNodes(nodeManager,nodeSettings);
  web.attachWifi(wifiSettings);
  web.begin(lanConfig, networkSaved);
  lan.beginWifi();
  tests.printHelp();
}

void loop() {
  if (running) {
    tests.pollSerial();
    nodeNetwork.update(nodeManager,millis());
    nodeManager.update(millis());
    tests.update(millis());
    addressing.update(millis());
    sceneEngine.update(millis(),addressing.busy()||tests.localActive(),(lan.ready()||lan.wifiReady())&&!lan.enabled(),ESP.getFreeHeap());
    lan.update();
    sceneEngine.publish([](uint8_t output,const uint8_t (&frame)[513],void* context){static_cast<DmxController*>(context)->replaceFrame(frame,output);},&dmx);
    web.update();
    diagnostics.update(millis(), lan, sceneEngine, nodeManager, running,
                       addressing.busy(), tests.localActive());
    static uint32_t lastReport = 0;
    if (millis() - lastReport >= 1000) {
      lastReport = millis();
      uint32_t errors = txErrors.exchange(0, std::memory_order_relaxed);
      if (errors) Serial.printf("ERROR: %lu DMX frame gagal dikirim pada interval terakhir.\n", static_cast<unsigned long>(errors));
    }
  }
  delay(1);
}
