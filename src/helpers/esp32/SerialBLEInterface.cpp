#include <sdkconfig.h>
#if defined(CONFIG_NIMBLE_ENABLED) || defined(CONFIG_BT_NIMBLE_ENABLED)
#include <os/queue.h>
extern "C" {   // which it doesn't say itself: before anything else includes it
  #include <host/ble_hs_stop.h>
}
#endif
#include "SerialBLEInterface.h"
#include "../LoopNap.h"
#include "esp_mac.h"
#if defined(CONFIG_NIMBLE_ENABLED)
  #include <esp_bt.h>
  #include <host/ble_hs.h>
  #include <services/gap/ble_svc_gap.h>
  #include <services/gatt/ble_svc_gatt.h>
#endif

// See the following for generating UUIDs:
// https://www.uuidgenerator.net/

#define SERVICE_UUID           "6E400001-B5A3-F393-E0A9-E50E24DCCA9E" // UART service UUID
#define CHARACTERISTIC_UUID_RX "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_UUID_TX "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

#define ADVERT_RESTART_DELAY  1000   // millis

// As the nRF52 interface: 20-30 ms for the first 30 s (the app finds it at
// once), then 152.5 ms. Left alone, the library advertises every 30-60 ms
// for as long as nothing is connected. Units of 0.625 ms.
#define ADV_FAST_MIN          32
#define ADV_FAST_MAX          48
#define ADV_SLOW              244
#define ADV_FAST_MS           30000

// While nothing is connected, every few seconds: is it still advertising? A
// NimBLE host reset (controller error, timeout) ends advertising with no
// disconnect to restart it, and it stayed unfindable until a reboot. A link
// that never pairs (the phone's OS connecting on its own, a PIN left
// unanswered) is dropped after a while: it stops advertising too.
#define ADV_CHECK_MS          5000
#define AUTH_TIMEOUT_MS       60000

void SerialBLEInterface::begin(const char* prefix, char* name, uint32_t pin_code) {
  _pin_code = pin_code;

  if (strcmp(name, "@@MAC") == 0) {
    uint8_t addr[8];
    memset(addr, 0, sizeof(addr));
    esp_efuse_mac_get_default(addr);
    sprintf(name, "%02X%02X%02X%02X%02X%02X",    // modify (IN-OUT param)
          addr[5], addr[4], addr[3], addr[2], addr[1], addr[0]);
  }
  char dev_name[32+16];
  sprintf(dev_name, "%s%s", prefix, name);

  // Create the BLE Device
  BLEDevice::init(dev_name);
  BLEDevice::setSecurityCallbacks(this);
  BLEDevice::setMTU(MAX_FRAME_SIZE + 3);   // a notification carries 3 bytes less: a full frame lost its last ones

#if defined(CONFIG_NIMBLE_ENABLED)
  BLESecurity::setPassKey(true, pin_code);   // static PIN, shown by this device
  BLESecurity::setCapability(ESP_IO_CAP_OUT);
  BLESecurity::setAuthenticationMode(ESP_LE_AUTH_REQ_SC_MITM_BOND);
#else
  BLESecurity  sec;
  sec.setStaticPIN(pin_code);
  sec.setAuthenticationMode(ESP_LE_AUTH_REQ_SC_MITM_BOND);
#endif

  //BLEDevice::setPower(ESP_PWR_LVL_N8);

  // Create the BLE Server
  pServer = BLEDevice::createServer();
  pServer->setCallbacks(this);

  // Create the BLE Service
  pService = pServer->createService(SERVICE_UUID);

  // Create a BLE Characteristic
#if defined(CONFIG_NIMBLE_ENABLED)
  // NimBLE takes the encryption / MITM requirement as properties (its
  // setAccessPermissions() is a no-op) and adds the 2902 descriptor itself.
  pTxCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID_TX,
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY |
      BLECharacteristic::PROPERTY_READ_ENC | BLECharacteristic::PROPERTY_READ_AUTHEN);
  pTxCharacteristic->setCallbacks(this);   // onStatus()
  BLECharacteristic * pRxCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID_RX,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_ENC | BLECharacteristic::PROPERTY_WRITE_AUTHEN);
#else
  pTxCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID_TX, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  pTxCharacteristic->setAccessPermissions(ESP_GATT_PERM_READ_ENC_MITM);
  pTxCharacteristic->addDescriptor(new BLE2902());

  BLECharacteristic * pRxCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID_RX, BLECharacteristic::PROPERTY_WRITE);
  pRxCharacteristic->setAccessPermissions(ESP_GATT_PERM_WRITE_ENC_MITM);
#endif
  pRxCharacteristic->setCallbacks(this);

  pServer->getAdvertising()->addServiceUUID(SERVICE_UUID);
}

#if defined(CONFIG_NIMBLE_ENABLED)
// The host stopped, not taken down: BLEDevice::deinit() would leave the service
// behind, some 1.5 KB each time.
void SerialBLEInterface::suspend() {
  if (_suspended || !pServer) return;
  _was_enabled = _isEnabled;
  if (_isEnabled) disable();
  _suspended = true;
  clearBuffers();
  static ble_hs_stop_listener listener;
  static SemaphoreHandle_t stopped = xSemaphoreCreateBinary();
  xSemaphoreTake(stopped, 0);
  if (ble_hs_stop(&listener, [](int, void* s) { xSemaphoreGive((SemaphoreHandle_t)s); }, stopped) == 0)
    xSemaphoreTake(stopped, pdMS_TO_TICKS(3000));   // a link being closed; it gives up after 2 s
  esp_bt_controller_disable();
}

void SerialBLEInterface::resume() {
  if (!_suspended) return;
  esp_bt_controller_enable(ESP_BT_MODE_BLE);
  // The host wants its services told again, as BLEServer::resetGATT() does it.
  ble_gatts_reset();
  ble_svc_gap_init();
  ble_svc_gatt_init();
  if (_started) pService->start();
  // ble_hs_synced() stays true from before the stop: only this callback tells
  // that the controller has been reset, which would wipe what is set below.
  static SemaphoreHandle_t up = xSemaphoreCreateBinary();
  xSemaphoreTake(up, 0);
  ble_hs_sync_fn* const theirs = ble_hs_cfg.sync_cb;
  ble_hs_cfg.sync_cb = [] { xSemaphoreGive(up); };
  ble_hs_sched_start();
  xSemaphoreTake(up, pdMS_TO_TICKS(1000));   // some 20 ms
  ble_hs_cfg.sync_cb = theirs;
  // The host goes by a random address of its own, too, that the controller has
  // lost: it refused to scan (0x12) until the next start.
  uint8_t random[6];
  if (ble_hs_id_copy_addr(BLE_ADDR_RANDOM, random, nullptr) == 0) ble_hs_id_set_rnd(random);
  if (!_started) { ble_svc_gap_init(); ble_svc_gatt_init(); }   // waiting for the first enable(), as createServer() leaves them
  ble_svc_gap_device_name_set(BLEDevice::getDeviceName().c_str());   // told again it is "nimble"
  _suspended = false;
  if (_was_enabled) enable();
}
#endif

// -------- BLESecurityCallbacks methods

uint32_t SerialBLEInterface::onPassKeyRequest() {
  BLE_DEBUG_PRINTLN("onPassKeyRequest()");
  return _pin_code;
}

void SerialBLEInterface::onPassKeyNotify(uint32_t pass_key) {
  BLE_DEBUG_PRINTLN("onPassKeyNotify(%u)", pass_key);
}

bool SerialBLEInterface::onConfirmPIN(uint32_t pass_key) {
  BLE_DEBUG_PRINTLN("onConfirmPIN(%u)", pass_key);
  return true;
}

bool SerialBLEInterface::onSecurityRequest() {
  BLE_DEBUG_PRINTLN("onSecurityRequest()");
  return true;  // allow
}

#if defined(CONFIG_NIMBLE_ENABLED)
void SerialBLEInterface::onAuthenticationComplete(ble_gap_conn_desc* desc, int status) {
  (void)desc;
  authDone(status == 0);
}
#else
void SerialBLEInterface::onAuthenticationComplete(esp_ble_auth_cmpl_t cmpl) {
  authDone(cmpl.success);
}
#endif

void SerialBLEInterface::authDone(bool ok) {
  if (ok) {
    BLE_DEBUG_PRINTLN(" - SecurityCallback - Authentication Success");
    deviceConnected = true;
    conn_since = 0;
  } else {
    BLE_DEBUG_PRINTLN(" - SecurityCallback - Authentication Failure*");

    //pServer->removePeerDevice(pServer->getConnId(), true);
    pServer->disconnect(pServer->getConnId());
    adv_restart_time = millis() + ADVERT_RESTART_DELAY;
  }
}

// -------- BLEServerCallbacks methods

void SerialBLEInterface::onConnect(BLEServer* pServer) {
}

#if defined(CONFIG_NIMBLE_ENABLED)
void SerialBLEInterface::onConnect(BLEServer* pServer, ble_gap_conn_desc* desc) {
  BLE_DEBUG_PRINTLN("onConnect(), conn_handle=%d", desc->conn_handle);
  last_conn_id = desc->conn_handle;
  conn_since = millis() | 1;
}

void SerialBLEInterface::onMtuChanged(BLEServer* pServer, ble_gap_conn_desc* desc, uint16_t mtu) {
  BLE_DEBUG_PRINTLN("onMtuChanged(), mtu=%d", mtu);
}
#else
void SerialBLEInterface::onConnect(BLEServer* pServer, esp_ble_gatts_cb_param_t *param) {
  BLE_DEBUG_PRINTLN("onConnect(), conn_id=%d, mtu=%d", param->connect.conn_id, pServer->getPeerMTU(param->connect.conn_id));
  last_conn_id = param->connect.conn_id;
  conn_since = millis() | 1;
}

void SerialBLEInterface::onMtuChanged(BLEServer* pServer, esp_ble_gatts_cb_param_t* param) {
  BLE_DEBUG_PRINTLN("onMtuChanged(), mtu=%d", pServer->getPeerMTU(param->mtu.conn_id));
}
#endif

void SerialBLEInterface::onDisconnect(BLEServer* pServer) {
  BLE_DEBUG_PRINTLN("onDisconnect()");
  deviceConnected = false;
  conn_since = 0;
  if (_isEnabled) {
    adv_restart_time = millis() + ADVERT_RESTART_DELAY;
  }
}

// -------- BLECharacteristicCallbacks methods

#if defined(CONFIG_NIMBLE_ENABLED)
void SerialBLEInterface::onWrite(BLECharacteristic* pCharacteristic, ble_gap_conn_desc* desc) {
#else
void SerialBLEInterface::onWrite(BLECharacteristic* pCharacteristic, esp_ble_gatts_cb_param_t* param) {
#endif
  uint8_t* rxValue = pCharacteristic->getData();
  int len = pCharacteristic->getLength();

  if (len > MAX_FRAME_SIZE) {
    BLE_DEBUG_PRINTLN("ERROR: onWrite(), frame too big, len=%d", len);
  } else {
    Frame frame = {};
    frame.len = len;
    memcpy(frame.buf, rxValue, len);

    if (xQueueSend(recv_queue, &frame, 0) != pdTRUE) {
      BLE_DEBUG_PRINTLN("ERROR: onWrite(), recv_queue is full!");
    }
    loopnap::wake();
  }
}

// ---------- public methods

void SerialBLEInterface::clearBuffers() {
  xQueueReset(recv_queue);
  send_queue_len = 0;
}

void SerialBLEInterface::enable() { 
  if (_suspended) { _was_enabled = true; return; }
  if (_isEnabled) return;

  _isEnabled = true;
  clearBuffers();

  // Start the service
  pService->start();
  _started = true;

  startAdvertising(true);
  adv_restart_time = 0;
}

void SerialBLEInterface::startAdvertising(bool fast) {
  BLEAdvertising* adv = pServer->getAdvertising();
  adv->stop();   // the interval only takes on a (re)start
#if defined(CONFIG_NIMBLE_ENABLED)
  // The library gives the controller what to advertise once; one that has been
  // reset has forgotten it, and the device had no name nor service then.
  adv->setName(BLEDevice::getDeviceName());
#endif
  adv->setMinInterval(fast ? ADV_FAST_MIN : ADV_SLOW);
  adv->setMaxInterval(fast ? ADV_FAST_MAX : ADV_SLOW);
  adv->start();
  adv_slow_time = fast ? (millis() + ADV_FAST_MS) | 1 : 0;
}

void SerialBLEInterface::disable() {
  if (_suspended) { _was_enabled = false; return; }
  _isEnabled = false;

  BLE_DEBUG_PRINTLN("SerialBLEInterface::disable");

  pServer->getAdvertising()->stop();
  pServer->disconnect(last_conn_id);
  pService->stop();
  oldDeviceConnected = deviceConnected = false;
  adv_restart_time = adv_slow_time = conn_since = 0;
}

size_t SerialBLEInterface::writeFrame(const uint8_t src[], size_t len) {
  if (len > MAX_FRAME_SIZE) {
    BLE_DEBUG_PRINTLN("writeFrame(), frame too big, len=%d", len);
    return 0;
  }

  if (deviceConnected && len > 0) {
    if (send_queue_len >= SEND_QUEUE_SIZE) {
      BLE_DEBUG_PRINTLN("writeFrame(), send_queue is full!");
      return 0;
    }

    send_queue[send_queue_len].len = len;  // add to send queue
    memcpy(send_queue[send_queue_len].buf, src, len);
    send_queue_len++;

    return len;
  }
  return 0;
}

// Between two frames: the stack takes several a connection event, and says so
// when it has no room (onStatus: kept and tried again). It was a fixed 60 ms,
// the frames it refused lost. Measured on the L2 (NimBLE, a Mac): 178 settings
// in 14.6 s then, 1.2 s now, none lost.
#if defined(CONFIG_NIMBLE_ENABLED)
  #define BLE_GAP_MS   0
#else
  #define BLE_GAP_MS   20
#endif
#define BLE_REFUSED_MS 20   // before a refused one is tried again
#ifdef SOLO_TEST_HOOKS
uint32_t g_ble_gap_ms = BLE_GAP_MS;   // "blegap <ms>" (TestHooks.h): other spacings tried on a real link
#undef BLE_GAP_MS
#define BLE_GAP_MS g_ble_gap_ms
#endif

bool SerialBLEInterface::roomToSend() const {
  if (millis() - _last_write < (_refused ? BLE_REFUSED_MS : BLE_GAP_MS)) return false;
#if defined(CONFIG_NIMBLE_ENABLED)
  // Its buffers (12) are for what comes in too: a few left for that.
  if (os_msys_num_free() < 4) return false;
#endif
  return true;
}

// In notify(), before it returns.
void SerialBLEInterface::onStatus(BLECharacteristic* pCharacteristic, Status s, uint32_t code) {
  if (s == Status::ERROR_GATT) _refused = true;
}

bool SerialBLEInterface::isWriteBusy() const {
  return send_queue_len > 1 || !roomToSend();   // a run of frames (the contacts) waits, not the queue filled
}

size_t SerialBLEInterface::checkRecvFrame(uint8_t dest[]) {
  if (_suspended) return 0;
  while (send_queue_len > 0 && roomToSend()) {   // first, the send queue: as much as the stack takes
    _last_write = millis();
    _refused = false;
    pTxCharacteristic->setValue(send_queue[0].buf, send_queue[0].len);
    pTxCharacteristic->notify();

    BLE_DEBUG_PRINTLN("writeBytes: sz=%d, hdr=%d", (uint32_t)send_queue[0].len, (uint32_t) send_queue[0].buf[0]);

    if (!_refused) {
      send_queue_len--;
      for (int i = 0; i < send_queue_len; i++) {   // delete top item from queue
        send_queue[i] = send_queue[i + 1];
      }
    }
  }

  Frame frame;
  if (xQueueReceive(recv_queue, &frame, 0) == pdTRUE) {
    memcpy(dest, frame.buf, frame.len);
    BLE_DEBUG_PRINTLN("readBytes: sz=%d, hdr=%d", (uint32_t) frame.len, (uint32_t) dest[0]);
    return frame.len;
  }

  if (deviceConnected != oldDeviceConnected) {
    if (!deviceConnected) {    // disconnecting
      clearBuffers();

      BLE_DEBUG_PRINTLN("SerialBLEInterface -> disconnecting...");
      adv_restart_time = millis() + ADVERT_RESTART_DELAY;
    } else {
      BLE_DEBUG_PRINTLN("SerialBLEInterface -> stopping advertising");
      BLE_DEBUG_PRINTLN("SerialBLEInterface -> connecting...");
      // connecting
      // do stuff here on connecting
      pServer->getAdvertising()->stop();
      adv_restart_time = adv_slow_time = 0;
    }
    oldDeviceConnected = deviceConnected;
  }

  if (adv_restart_time && millis() >= adv_restart_time) {
    if (pServer->getConnectedCount() == 0) {
      BLE_DEBUG_PRINTLN("SerialBLEInterface -> re-starting advertising");
      startAdvertising(true);  // re-Start advertising
    }
    adv_restart_time = 0;
  }

  if (adv_slow_time && (long)(millis() - adv_slow_time) >= 0) {
    adv_slow_time = 0;
    if (_isEnabled && pServer->getConnectedCount() == 0) startAdvertising(false);
  }

  if (_isEnabled && !deviceConnected && (long)(millis() - adv_check_time) >= 0) {
    adv_check_time = millis() + ADV_CHECK_MS;
    unsigned long since = conn_since;
    if (pServer->getConnectedCount() > 0) {
      if (since && millis() - since > AUTH_TIMEOUT_MS) {
        BLE_DEBUG_PRINTLN("SerialBLEInterface -> dropping a link that never paired");
        conn_since = 0;
        pServer->disconnect(last_conn_id);   // onDisconnect() restarts advertising
      }
    }
#if defined(CONFIG_NIMBLE_ENABLED)
    else if (!adv_restart_time && !pServer->getAdvertising()->isAdvertising()) {
      BLE_DEBUG_PRINTLN("SerialBLEInterface -> advertising had stopped, restarting");
      startAdvertising(true);
    }
#endif
  }
  return 0;
}

bool SerialBLEInterface::isConnected() const {
  return deviceConnected;  //pServer != NULL && pServer->getConnectedCount() > 0;
}
