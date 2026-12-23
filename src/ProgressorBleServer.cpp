// SPDX-License-Identifier: Apache-2.0
#include "ProgressorBleServer.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp_timer.h>
#include <math.h>
#include <string.h>

#include "ProgressorCodec.h"
#include "ProgressorSession.h"
#include "BoundedQueue.h"

namespace openforcegauge {
namespace {

constexpr size_t kEventCapacity = 16;
constexpr size_t kSampleCapacity = 16;
constexpr size_t kControlValueCapacity = 16;
constexpr size_t kPacketCapacity = 257;
constexpr uint16_t kNoConnection = 0xFFFF;

enum class EventType : uint8_t {
  Connected,
  Disconnected,
  LinkUpdated,
  Subscribed,
  Unsubscribed,
  ControlWrite,
};

struct Event {
  EventType type;
  uint16_t connection;
  uint8_t length;
  uint8_t value[kControlValueCapacity];
  uint16_t connectionIntervalUnits;
  uint16_t connectionLatency;
  uint16_t attMtu;
};

uint64_t monotonicUs() { return static_cast<uint64_t>(esp_timer_get_time()); }

}  // namespace

class ProgressorBleServer::Impl {
 public:
  class ServerCallbacks final : public NimBLEServerCallbacks {
   public:
    explicit ServerCallbacks(Impl* owner) : owner_(owner) {}

    void onConnect(NimBLEServer* server, NimBLEConnInfo& info) override {
      const uint16_t handle = info.getConnHandle();
      bool accept = false;
      portENTER_CRITICAL(&owner_->mutex_);
      if (owner_->callbackConnection_ == kNoConnection) {
        owner_->callbackConnection_ = handle;
        accept = owner_->pushLinkEventLocked(EventType::Connected, info);
      }
      portEXIT_CRITICAL(&owner_->mutex_);
      if (!accept) {
        server->disconnect(handle);
      }
    }

    void onDisconnect(NimBLEServer*, NimBLEConnInfo& info, int) override {
      const uint16_t handle = info.getConnHandle();
      portENTER_CRITICAL(&owner_->mutex_);
      if (owner_->callbackConnection_ == handle) {
        owner_->callbackConnection_ = kNoConnection;
        if (!owner_->pushEventLocked(EventType::Disconnected, handle, nullptr,
                                     0)) {
          // Lifecycle teardown is higher priority than queued commands. It
          // must not leave a stale streaming session if the queue is full.
          owner_->events_.clear();
          owner_->pushEventLocked(EventType::Disconnected, handle, nullptr, 0);
        }
      }
      portEXIT_CRITICAL(&owner_->mutex_);
      NimBLEDevice::startAdvertising();
    }

    void onMTUChange(uint16_t, NimBLEConnInfo& info) override {
      owner_->queueLinkUpdate(info);
    }

    void onConnParamsUpdate(NimBLEConnInfo& info) override {
      owner_->queueLinkUpdate(info);
    }

   private:
    Impl* owner_;
  };

  class CharacteristicCallbacks final : public NimBLECharacteristicCallbacks {
   public:
    explicit CharacteristicCallbacks(Impl* owner) : owner_(owner) {}

    void onWrite(NimBLECharacteristic* characteristic,
                 NimBLEConnInfo& info) override {
      const NimBLEAttValue& value = characteristic->getValue();
      const size_t length = value.length();
      const size_t copied =
          length > kControlValueCapacity ? kControlValueCapacity : length;
      portENTER_CRITICAL(&owner_->mutex_);
      owner_->pushEventLocked(EventType::ControlWrite, info.getConnHandle(),
                              value.data(), copied,
                              length > kControlValueCapacity);
      portEXIT_CRITICAL(&owner_->mutex_);
    }

    void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo& info,
                     uint16_t subscription) override {
      portENTER_CRITICAL(&owner_->mutex_);
      owner_->pushEventLocked(subscription & 0x01 ? EventType::Subscribed
                                                 : EventType::Unsubscribed,
                              info.getConnHandle(), nullptr, 0);
      portEXIT_CRITICAL(&owner_->mutex_);
    }

   private:
    Impl* owner_;
  };

  Impl()
      : server_(nullptr),
        data_(nullptr),
        control_(nullptr),
        handler_(nullptr),
        providerContext_(nullptr),
        batteryProvider_(nullptr),
        errorProvider_(nullptr),
        deviceId_(0),
        begun_(false),
        backendReady_(true),
        callbackConnection_(kNoConnection),
        activeConnection_(kNoConnection),
        serverCallbacks_(this),
        characteristicCallbacks_(this),
        mutex_(portMUX_INITIALIZER_UNLOCKED) {
    firmwareVersion_[0] = '\0';
    memset(&stats_, 0, sizeof(stats_));
  }

  bool begin(const char* advertisedName, const DeviceInfo& info,
             CommandHandler* handler) {
    if (begun_ || advertisedName == nullptr || advertisedName[0] == '\0' ||
        strncmp(advertisedName, "Progressor", 10) != 0) {
      return false;
    }

    const char* version = info.firmwareVersion == nullptr ? "" : info.firmwareVersion;
    strncpy(firmwareVersion_, version, sizeof(firmwareVersion_) - 1);
    firmwareVersion_[sizeof(firmwareVersion_) - 1] = '\0';
    deviceId_ = info.deviceId;
    batteryProvider_ = info.batteryVoltage;
    errorProvider_ = info.errorText;
    providerContext_ = info.providerContext;
    handler_ = handler;

    NimBLEDevice::init(advertisedName);
    server_ = NimBLEDevice::createServer();
    if (server_ == nullptr) {
      NimBLEDevice::deinit(true);
      return false;
    }
    server_->setCallbacks(&serverCallbacks_);

    NimBLEService* service = server_->createService(kProgressorServiceUuid);
    if (service == nullptr) {
      NimBLEDevice::deinit(true);
      server_ = nullptr;
      return false;
    }
    data_ = service->createCharacteristic(
        kProgressorDataUuid, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    control_ = service->createCharacteristic(
        kProgressorControlUuid,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    if (data_ == nullptr || control_ == nullptr) {
      NimBLEDevice::deinit(true);
      server_ = nullptr;
      data_ = control_ = nullptr;
      return false;
    }
    const uint8_t initial[] = {0x00, 0x00};
    data_->setValue(initial, sizeof(initial));
    data_->setCallbacks(&characteristicCallbacks_);
    control_->setCallbacks(&characteristicCallbacks_);
    NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
    advertising->addServiceUUID(kProgressorServiceUuid);
    advertising->enableScanResponse(true);
    advertising->setName(advertisedName);
    if (!advertising->start()) {
      NimBLEDevice::deinit(true);
      server_ = nullptr;
      data_ = control_ = nullptr;
      return false;
    }
    begun_ = true;
    return true;
  }

  void end() {
    if (!begun_) {
      return;
    }
    NimBLEDevice::stopAdvertising();
    NimBLEDevice::deinit(true);
    server_ = nullptr;
    data_ = control_ = nullptr;
    session_.disconnected();
    samples_.clear();
    events_.clear();
    clearLink();
    begun_ = false;
    callbackConnection_ = activeConnection_ = kNoConnection;
  }

  bool pushEventLocked(EventType type, uint16_t connection,
                       const uint8_t* value, size_t length,
                       bool truncated = false) {
    Event event{};
    event.type = type;
    event.connection = connection;
    event.length = truncated ? 0xFF : static_cast<uint8_t>(length);
    if (value != nullptr && length != 0) {
      memcpy(event.value, value, length);
    }
    if (!events_.push(event)) {
      ++stats_.commandQueueDrops;
      return false;
    }
    return true;
  }

  bool pushLinkEventLocked(EventType type, NimBLEConnInfo& info) {
    Event event{};
    event.type = type;
    event.connection = info.getConnHandle();
    event.connectionIntervalUnits = info.getConnInterval();
    event.connectionLatency = info.getConnLatency();
    event.attMtu = info.getMTU();
    if (!events_.push(event)) {
      ++stats_.commandQueueDrops;
      return false;
    }
    return true;
  }

  void queueLinkUpdate(NimBLEConnInfo& info) {
    portENTER_CRITICAL(&mutex_);
    if (callbackConnection_ == info.getConnHandle()) {
      pushLinkEventLocked(EventType::LinkUpdated, info);
    }
    portEXIT_CRITICAL(&mutex_);
  }

  bool popEvent(Event* event) {
    portENTER_CRITICAL(&mutex_);
    const bool result = events_.pop(event);
    portEXIT_CRITICAL(&mutex_);
    return result;
  }

  void poll() {
    Event event{};
    while (popEvent(&event)) {
      processEvent(event);
    }

    ForceSample sample{};
    bool haveSample = false;
    portENTER_CRITICAL(&mutex_);
    haveSample = samples_.pop(&sample);
    portEXIT_CRITICAL(&mutex_);
    if (!haveSample) {
      return;
    }
    if (!session_.isStreaming()) {
      ++stats_.droppedSamples;
      return;
    }

    uint8_t packet[kSingleWeightPacketSize];
    size_t length = 0;
    if (!encodeWeight(sample.newtons,
                      session_.sessionTimestamp(sample.acquiredAtUs), packet,
                      sizeof(packet), &length)) {
      ++stats_.droppedSamples;
      return;
    }
    data_->setValue(packet, length);
    if (data_->notify(packet, length, activeConnection_)) {
      ++stats_.emittedSamples;
    } else {
      ++stats_.notificationFailures;
      ++stats_.droppedSamples;
    }
  }

  void processEvent(const Event& event) {
    switch (event.type) {
      case EventType::Connected:
        activeConnection_ = event.connection;
        session_.connected();
        session_.backendReady(backendReady_);
        samples_.clear();
        recordLink(event);
        return;
      case EventType::Disconnected:
        session_.disconnected();
        activeConnection_ = kNoConnection;
        samples_.clear();
        clearLink();
        return;
      case EventType::LinkUpdated:
        if (event.connection == activeConnection_) {
          recordLink(event);
        }
        return;
      case EventType::Subscribed:
        if (event.connection == activeConnection_) {
          session_.subscribed(true);
        }
        return;
      case EventType::Unsubscribed:
        session_.subscribed(false);
        samples_.clear();
        return;
      case EventType::ControlWrite:
        processControl(event);
        return;
    }
  }

  void recordLink(const Event& event) {
    stats_.connectionIntervalUnits = event.connectionIntervalUnits;
    stats_.connectionLatency = event.connectionLatency;
    stats_.attMtu = event.attMtu;
  }

  void clearLink() {
    stats_.connectionIntervalUnits = 0;
    stats_.connectionLatency = 0;
    stats_.attMtu = 0;
  }

  void processControl(const Event& event) {
    if (event.connection != activeConnection_ || event.length == 0xFF) {
      return;
    }
    const ParsedCommand parsed = parseCommand(event.value, event.length);
    if (parsed.result != ParseResult::Ok) {
      return;
    }
    switch (parsed.command) {
      case Command::Tare:
        session_.tare();
        samples_.clear();
        if (handler_ != nullptr) handler_->onTare();
        break;
      case Command::StartMeasurement:
        samples_.clear();
        session_.start(monotonicUs());
        if (handler_ != nullptr) handler_->onStart();
        break;
      case Command::StopMeasurement:
        session_.stop();
        samples_.clear();
        if (handler_ != nullptr) handler_->onStop();
        break;
      case Command::AddCalibrationPoint:
        session_.stop();
        samples_.clear();
        if (handler_ != nullptr) {
          handler_->onAddCalibrationPoint(parsed.calibrationMassKg);
        }
        break;
      case Command::SaveCalibration:
        if (handler_ != nullptr) handler_->onSaveCalibration();
        break;
      case Command::GetFirmwareVersion:
        sendText(firmwareVersion_);
        break;
      case Command::GetErrorInformation:
        sendText(errorProvider_ == nullptr ? "" : errorProvider_(providerContext_));
        break;
      case Command::ClearErrorInformation:
        if (handler_ != nullptr) handler_->onClearErrors();
        break;
      case Command::GetBatteryVoltage: {
        uint32_t millivolts = 0;  // Documented sentinel: USB/unavailable.
        if (batteryProvider_ != nullptr &&
            !batteryProvider_(providerContext_, &millivolts)) {
          millivolts = 0;
        }
        uint8_t packet[6];
        size_t length = 0;
        if (encodeBatteryVoltage(millivolts, packet, sizeof(packet), &length)) {
          notifyResponse(packet, length);
        }
        break;
      }
      case Command::GetDeviceId: {
        uint8_t packet[10];
        size_t length = 0;
        if (encodeDeviceId(deviceId_, packet, sizeof(packet), &length)) {
          notifyResponse(packet, length);
        }
        break;
      }
      case Command::Shutdown:
        session_.stop();
        samples_.clear();
        if (handler_ != nullptr) handler_->onShutdown();
        break;
      default:
        break;
    }
  }

  void sendText(const char* text) {
    uint8_t packet[kPacketCapacity];
    size_t length = 0;
    if (encodeCommandText(text == nullptr ? "" : text, packet,
                          sizeof(packet), &length)) {
      notifyResponse(packet, length);
    }
  }

  void notifyResponse(const uint8_t* packet, size_t length) {
    if (!session_.isConnected() || !session_.isSubscribed()) {
      return;
    }
    data_->setValue(packet, length);
    if (!data_->notify(packet, length, activeConnection_)) {
      ++stats_.notificationFailures;
    }
  }

  bool submitSample(const ForceSample& sample) {
    if (!begun_ || !session_.isStreaming() || !isfinite(sample.newtons)) {
      ++stats_.rejectedSamples;
      return false;
    }
    portENTER_CRITICAL(&mutex_);
    const bool accepted = samples_.push(sample);
    stats_.sampleQueueHighWater =
        static_cast<uint16_t>(samples_.highWater());
    portEXIT_CRITICAL(&mutex_);
    if (accepted) {
      ++stats_.acceptedSamples;
    } else {
      ++stats_.droppedSamples;
    }
    return accepted;
  }

  NimBLEServer* server_;
  NimBLECharacteristic* data_;
  NimBLECharacteristic* control_;
  CommandHandler* handler_;
  void* providerContext_;
  BatteryVoltageProvider batteryProvider_;
  ErrorTextProvider errorProvider_;
  uint64_t deviceId_;
  char firmwareVersion_[128];
  bool begun_;
  bool backendReady_;
  uint16_t callbackConnection_;
  uint16_t activeConnection_;
  ProgressorSession session_;
  BoundedQueue<Event, kEventCapacity> events_;
  BoundedQueue<ForceSample, kSampleCapacity> samples_;
  ServerStats stats_;
  ServerCallbacks serverCallbacks_;
  CharacteristicCallbacks characteristicCallbacks_;
  mutable portMUX_TYPE mutex_;
};

ProgressorBleServer::ProgressorBleServer() : impl_(new Impl()) {}
ProgressorBleServer::~ProgressorBleServer() {
  end();
  delete impl_;
}

bool ProgressorBleServer::begin(const char* advertisedName,
                                const DeviceInfo& info,
                                CommandHandler* handler) {
  return impl_->begin(advertisedName, info, handler);
}

void ProgressorBleServer::end() { impl_->end(); }
void ProgressorBleServer::poll() { impl_->poll(); }
bool ProgressorBleServer::submitSample(const ForceSample& sample) {
  return impl_->submitSample(sample);
}

void ProgressorBleServer::setBackendReady(bool ready) {
  impl_->backendReady_ = ready;
  impl_->session_.backendReady(ready);
  if (!ready) {
    impl_->samples_.clear();
  }
}

bool ProgressorBleServer::connected() const {
  return impl_->session_.isConnected();
}
bool ProgressorBleServer::subscribed() const {
  return impl_->session_.isSubscribed();
}
bool ProgressorBleServer::streaming() const {
  return impl_->session_.isStreaming();
}
ServerStats ProgressorBleServer::stats() const { return impl_->stats_; }

}  // namespace openforcegauge
