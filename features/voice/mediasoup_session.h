// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_FEATURES_VOICE_MEDIASOUP_SESSION_H_
#define VELO_FEATURES_VOICE_MEDIASOUP_SESSION_H_

#include <future>
#include <map>
#include <memory>
#include <string>

#include "api/media_stream_interface.h"
#include "api/peer_connection_interface.h"
#include "base/memory/raw_ptr.h"

#include <json.hpp>

#include "Transport.hpp"

namespace mediasoupclient {
class Consumer;
class Device;
class Producer;
class RecvTransport;
class SendTransport;
class Transport;
}  // namespace mediasoupclient

namespace velo {

class AudioEngine;

// One mediasoup Device plus its send/recv transports. All methods must be
// called on the WebRTC signaling thread that owns AudioEngine's factory.
class MediasoupSession : public mediasoupclient::SendTransport::Listener,
                         public mediasoupclient::RecvTransport::Listener,
                         public mediasoupclient::Producer::Listener,
                         public mediasoupclient::Consumer::Listener {
 public:
  class Delegate {
   public:
    virtual ~Delegate() = default;
    // Called on the WebRTC signaling thread. The delegate must eventually call
    // ResolveConnect()/RejectConnect().
    virtual void OnConnectTransport(const std::string& transport_id,
                                    const std::string& dtls_parameters_json) = 0;
    // Called on the WebRTC signaling thread. The delegate must eventually call
    // ResolveProduce()/RejectProduce().
    virtual void OnProduce(const std::string& request_id,
                           const std::string& transport_id,
                           const std::string& kind,
                           const std::string& rtp_parameters_json,
                           const std::string& app_data_json) = 0;
    virtual void OnSessionError(const std::string& code,
                               const std::string& message) = 0;
    // Called on the WebRTC signaling thread with an aggregate transport state
    // ("connecting", "connected", "disconnected", "failed", "closed").
    virtual void OnTransportConnectionState(const std::string& state) = 0;
  };

  MediasoupSession(AudioEngine* audio_engine, Delegate* delegate);
  MediasoupSession(const MediasoupSession&) = delete;
  MediasoupSession& operator=(const MediasoupSession&) = delete;
  ~MediasoupSession() override;

  bool Initialize(const nlohmann::json& router_rtp_capabilities);
  bool CreateSendTransport(const std::string& id,
                           const nlohmann::json& ice_parameters,
                           const nlohmann::json& ice_candidates,
                           const nlohmann::json& dtls_parameters,
                           const nlohmann::json& sctp_parameters);
  bool CreateRecvTransport(const std::string& id,
                           const nlohmann::json& ice_parameters,
                           const nlohmann::json& ice_candidates,
                           const nlohmann::json& dtls_parameters,
                           const nlohmann::json& sctp_parameters);
  bool Produce(webrtc::MediaStreamTrackInterface* track);
  mediasoupclient::Consumer* Consume(const std::string& id,
                                     const std::string& producer_id,
                                     const std::string& kind,
                                     nlohmann::json rtp_parameters);
  void SetConsumerVolume(const std::string& consumer_id, double volume);
  nlohmann::json GetStats() const;
  nlohmann::json GetStatsSummary() const;
  void Close();

  nlohmann::json rtp_capabilities() const;
  std::string producer_id() const;
  std::string send_transport_id() const;
  std::string recv_transport_id() const;

  void ResolveConnect(const std::string& transport_id);
  void RejectConnect(const std::string& transport_id,
                     const std::string& message);
  void ResolveProduce(const std::string& request_id,
                      const std::string& producer_id);
  void RejectProduce(const std::string& request_id,
                     const std::string& message);
  // Reject all in-flight signaling futures (used when signaling disconnects).
  void CancelPending(const std::string& message);

  // mediasoupclient::Transport::Listener:
  std::future<void> OnConnect(
      mediasoupclient::Transport* transport,
      const nlohmann::json& dtls_parameters) override;
  void OnConnectionStateChange(
      mediasoupclient::Transport* transport,
      const std::string& connection_state) override;

  // mediasoupclient::SendTransport::Listener:
  std::future<std::string> OnProduce(
      mediasoupclient::SendTransport* transport,
      const std::string& kind,
      nlohmann::json rtp_parameters,
      const nlohmann::json& app_data) override;
  std::future<std::string> OnProduceData(
      mediasoupclient::SendTransport* transport,
      const nlohmann::json& sctp_stream_parameters,
      const std::string& label,
      const std::string& protocol,
      const nlohmann::json& app_data) override;

  // mediasoupclient::Producer::Listener:
  void OnTransportClose(mediasoupclient::Producer* producer) override;

  // mediasoupclient::Consumer::Listener:
  void OnTransportClose(mediasoupclient::Consumer* consumer) override;

 private:
  using ConnectPromise = std::shared_ptr<std::promise<void>>;
  using ProducePromise = std::shared_ptr<std::promise<std::string>>;

  raw_ptr<AudioEngine> audio_engine_;
  raw_ptr<Delegate> delegate_;
  std::unique_ptr<mediasoupclient::Device> device_;
  std::unique_ptr<mediasoupclient::SendTransport> send_transport_;
  std::unique_ptr<mediasoupclient::RecvTransport> recv_transport_;
  std::unique_ptr<mediasoupclient::Producer> producer_;
  std::map<std::string, std::unique_ptr<mediasoupclient::Consumer>> consumers_;
  std::map<std::string, ConnectPromise> pending_connects_;
  std::map<std::string, ProducePromise> pending_produces_;
  std::string send_transport_id_;
  std::string recv_transport_id_;
  std::string send_connection_state_ = "new";
  std::string recv_connection_state_ = "new";
  std::string last_reported_connection_state_;
  uint64_t next_produce_request_id_ = 1;
  bool closed_ = false;
};

}  // namespace velo

#endif  // VELO_FEATURES_VOICE_MEDIASOUP_SESSION_H_
