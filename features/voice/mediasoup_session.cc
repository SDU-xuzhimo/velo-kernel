// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/features/voice/mediasoup_session.h"

#include <exception>
#include <map>
#include <stdexcept>
#include <utility>

#include "base/logging.h"
#include "Consumer.hpp"
#include "Device.hpp"
#include "PeerConnection.hpp"
#include "Producer.hpp"
#include "Transport.hpp"
#include "velo/features/voice/audio_engine.h"
#include "velo/features/voice/voice_json.h"

namespace velo {

MediasoupSession::MediasoupSession(AudioEngine* audio_engine,
                                   Delegate* delegate)
    : audio_engine_(audio_engine), delegate_(delegate) {
  device_ = std::make_unique<mediasoupclient::Device>();
}

MediasoupSession::~MediasoupSession() {
  Close();
}

bool MediasoupSession::Initialize(
    const nlohmann::json& router_rtp_capabilities) {
  if (!audio_engine_ || !audio_engine_->factory() || !device_) {
    return false;
  }
  mediasoupclient::PeerConnection::Options options;
  options.factory = audio_engine_->factory();
  try {
    device_->Load(router_rtp_capabilities, &options, true);
  } catch (const std::exception& error) {
    LOG(ERROR) << "voice: Device::Load failed: " << error.what();
    return false;
  }
  return device_->IsLoaded();
}

bool MediasoupSession::CreateSendTransport(
    const std::string& id,
    const nlohmann::json& ice_parameters,
    const nlohmann::json& ice_candidates,
    const nlohmann::json& dtls_parameters,
    const nlohmann::json& sctp_parameters) {
  if (!device_) {
    return false;
  }
  mediasoupclient::PeerConnection::Options options;
  options.factory = audio_engine_->factory();
  try {
    send_transport_.reset(device_->CreateSendTransport(
        this, id, ice_parameters, ice_candidates, dtls_parameters,
        sctp_parameters, &options, nlohmann::json::object()));
    send_transport_id_ = id;
  } catch (const std::exception& error) {
    LOG(ERROR) << "voice: CreateSendTransport failed: " << error.what();
    return false;
  }
  return send_transport_ != nullptr;
}

bool MediasoupSession::CreateRecvTransport(
    const std::string& id,
    const nlohmann::json& ice_parameters,
    const nlohmann::json& ice_candidates,
    const nlohmann::json& dtls_parameters,
    const nlohmann::json& sctp_parameters) {
  if (!device_) {
    return false;
  }
  mediasoupclient::PeerConnection::Options options;
  options.factory = audio_engine_->factory();
  try {
    recv_transport_.reset(device_->CreateRecvTransport(
        this, id, ice_parameters, ice_candidates, dtls_parameters,
        sctp_parameters, &options, nlohmann::json::object()));
    recv_transport_id_ = id;
  } catch (const std::exception& error) {
    LOG(ERROR) << "voice: CreateRecvTransport failed: " << error.what();
    return false;
  }
  return recv_transport_ != nullptr;
}

bool MediasoupSession::Produce(webrtc::MediaStreamTrackInterface* track) {
  if (!send_transport_ || !track) {
    return false;
  }
  try {
    producer_.reset(send_transport_->Produce(
        this, track, nullptr, nullptr, nullptr, false, nlohmann::json::object()));
  } catch (const std::exception& error) {
    LOG(ERROR) << "voice: Produce failed: " << error.what();
    return false;
  }
  return producer_ != nullptr;
}

mediasoupclient::Consumer* MediasoupSession::Consume(
    const std::string& id,
    const std::string& producer_id,
    const std::string& kind,
    nlohmann::json rtp_parameters) {
  if (!recv_transport_) {
    return nullptr;
  }
  try {
    auto* consumer = recv_transport_->Consume(
        this, id, producer_id, kind, &rtp_parameters, nlohmann::json::object());
    if (consumer) {
      consumers_[id] = std::unique_ptr<mediasoupclient::Consumer>(consumer);
    }
    return consumer;
  } catch (const std::exception& error) {
    LOG(ERROR) << "voice: Consume failed: " << error.what();
    return nullptr;
  }
}

void MediasoupSession::SetConsumerVolume(const std::string& consumer_id,
                                         double volume) {
  auto it = consumers_.find(consumer_id);
  if (it == consumers_.end() || !it->second) {
    return;
  }
  auto* track = it->second->GetTrack();
  if (!track || track->kind() != webrtc::MediaStreamTrackInterface::kAudioKind) {
    return;
  }
  auto* audio_track = static_cast<webrtc::AudioTrackInterface*>(track);
  auto* source = audio_track->GetSource();
  if (source) {
    source->SetVolume(volume);
  }
}


namespace {

double JsonNumber(const nlohmann::json& object, const char* key, double fallback = 0.0) {
  if (!object.is_object()) {
    return fallback;
  }
  auto it = object.find(key);
  if (it == object.end() || !it->is_number()) {
    return fallback;
  }
  return it->get<double>();
}

std::string JsonString(const nlohmann::json& object, const char* key) {
  if (!object.is_object()) {
    return std::string();
  }
  auto it = object.find(key);
  if (it == object.end() || !it->is_string()) {
    return std::string();
  }
  return it->get<std::string>();
}

}  // namespace

nlohmann::json MediasoupSession::GetStatsSummary() const {
  nlohmann::json summary = nlohmann::json::object();
  summary["send_state"] = send_connection_state_;
  summary["recv_state"] = recv_connection_state_;
  double outbound_packets = 0;
  double outbound_bytes = 0;
  double inbound_packets = 0;
  double inbound_bytes = 0;
  double inbound_lost = 0;
  double inbound_jitter_ms = 0;
  double rtt_ms = 0;
  double available_bitrate_bps = 0;
  bool have_rtt = false;
  bool have_bitrate = false;
  bool selected_pair_settled = false;
  std::string selected_pair_state;
  std::string selected_local_candidate_id;
  std::string selected_remote_candidate_id;
  std::map<std::string, std::pair<std::string, std::string>> candidates;

  auto consume_report = [&](const nlohmann::json& report) {
    if (!report.is_array()) {
      return;
    }
    for (const auto& item : report) {
      if (!item.is_object()) {
        continue;
      }
      const std::string type = JsonString(item, "type");
      const std::string kind = JsonString(item, "kind");
      if (type == "outbound-rtp" && (kind.empty() || kind == "audio")) {
        outbound_packets += JsonNumber(item, "packetsSent");
        outbound_bytes += JsonNumber(item, "bytesSent");
      } else if (type == "inbound-rtp" &&
                 (kind.empty() || kind == "audio")) {
        inbound_packets += JsonNumber(item, "packetsReceived");
        inbound_bytes += JsonNumber(item, "bytesReceived");
        inbound_lost += JsonNumber(item, "packetsLost");
        inbound_jitter_ms += JsonNumber(item, "jitter") * 1000.0;
      } else if (type == "candidate" || type == "local-candidate" ||
                 type == "remote-candidate") {
        const std::string id = JsonString(item, "id");
        if (!id.empty()) {
          candidates[id] = {JsonString(item, "candidateType"),
                            JsonString(item, "protocol")};
        }
      } else if (type == "candidate-pair") {
        const bool nominated =
            item.contains("nominated") && item["nominated"].is_boolean() &&
            item["nominated"].get<bool>();
        const std::string state = JsonString(item, "state");
        const bool succeeded = state == "succeeded";
        if (nominated || succeeded) {
          // Prefer a settled succeeded pair over transient nominated pairs.
          if (!selected_pair_settled || succeeded) {
            const double rtt = JsonNumber(item, "currentRoundTripTime");
            if (rtt > 0) {
              rtt_ms = rtt * 1000.0;
              have_rtt = true;
            }
            const double bitrate =
                JsonNumber(item, "availableOutgoingBitrate");
            if (bitrate > 0) {
              available_bitrate_bps = bitrate;
              have_bitrate = true;
            }
            selected_pair_state = state;
            selected_local_candidate_id =
                JsonString(item, "localCandidateId");
            selected_remote_candidate_id =
                JsonString(item, "remoteCandidateId");
            selected_pair_settled = succeeded;
          }
        }
      }
    }
  };

  try {
    if (send_transport_) {
      consume_report(send_transport_->GetStats());
    }
  } catch (const std::exception& error) {
    summary["send_error"] = error.what();
  }
  try {
    if (recv_transport_) {
      consume_report(recv_transport_->GetStats());
    }
  } catch (const std::exception& error) {
    summary["recv_error"] = error.what();
  }

  summary["outbound_packets"] = static_cast<int64_t>(outbound_packets);
  summary["outbound_bytes"] = static_cast<int64_t>(outbound_bytes);
  summary["inbound_packets"] = static_cast<int64_t>(inbound_packets);
  summary["inbound_bytes"] = static_cast<int64_t>(inbound_bytes);
  summary["inbound_lost"] = static_cast<int64_t>(inbound_lost);
  summary["inbound_jitter_ms"] =
      static_cast<int64_t>(inbound_jitter_ms + 0.5);
  if (have_rtt) {
    summary["rtt_ms"] = static_cast<int64_t>(rtt_ms + 0.5);
  }
  if (have_bitrate) {
    summary["available_outgoing_bitrate_bps"] =
        static_cast<int64_t>(available_bitrate_bps);
  }
  if (!selected_pair_state.empty()) {
    summary["candidate_pair_state"] = selected_pair_state;
  }
  auto local_candidate = candidates.find(selected_local_candidate_id);
  if (local_candidate != candidates.end()) {
    if (!local_candidate->second.first.empty()) {
      summary["local_candidate_type"] = local_candidate->second.first;
    }
    if (!local_candidate->second.second.empty()) {
      summary["local_protocol"] = local_candidate->second.second;
    }
  }
  auto remote_candidate = candidates.find(selected_remote_candidate_id);
  if (remote_candidate != candidates.end()) {
    if (!remote_candidate->second.first.empty()) {
      summary["remote_candidate_type"] = remote_candidate->second.first;
    }
    if (!remote_candidate->second.second.empty()) {
      summary["remote_protocol"] = remote_candidate->second.second;
    }
  }
  summary["consumer_count"] = static_cast<int64_t>(consumers_.size());
  return summary;
}

nlohmann::json MediasoupSession::GetStats() const {
  nlohmann::json result = nlohmann::json::object();
  try {
    if (send_transport_) {
      result["send_transport"] = send_transport_->GetStats();
    }
    if (recv_transport_) {
      result["recv_transport"] = recv_transport_->GetStats();
    }
    if (producer_) {
      result["producer"] = producer_->GetStats();
    }
    nlohmann::json consumer_stats = nlohmann::json::object();
    for (const auto& entry : consumers_) {
      if (entry.second) {
        consumer_stats[entry.first] = entry.second->GetStats();
      }
    }
    result["consumers"] = std::move(consumer_stats);
  } catch (const std::exception& error) {
    result["error"] = error.what();
  }
  return result;
}

void MediasoupSession::Close() {
  if (closed_) {
    return;
  }
  closed_ = true;
  if (producer_) {
    producer_->Close();
    producer_.reset();
  }
  for (auto& entry : consumers_) {
    if (entry.second) {
      entry.second->Close();
    }
  }
  consumers_.clear();
  if (send_transport_) {
    send_transport_->Close();
    send_transport_.reset();
  }
  if (recv_transport_) {
    recv_transport_->Close();
    recv_transport_.reset();
  }
  device_.reset();
  for (auto& entry : pending_connects_) {
    try {
      entry.second->set_exception(std::make_exception_ptr(
          std::runtime_error("media session closed")));
    } catch (...) {
    }
  }
  pending_connects_.clear();
  for (auto& entry : pending_produces_) {
    try {
      entry.second->set_exception(std::make_exception_ptr(
          std::runtime_error("media session closed")));
    } catch (...) {
    }
  }
  pending_produces_.clear();
}

nlohmann::json MediasoupSession::rtp_capabilities() const {
  return device_ ? device_->GetRtpCapabilities() : nlohmann::json::object();
}

std::string MediasoupSession::producer_id() const {
  return producer_ ? producer_->GetId() : std::string();
}

std::string MediasoupSession::send_transport_id() const {
  return send_transport_id_;
}

std::string MediasoupSession::recv_transport_id() const {
  return recv_transport_id_;
}

void MediasoupSession::ResolveConnect(const std::string& transport_id) {
  auto it = pending_connects_.find(transport_id);
  if (it == pending_connects_.end()) {
    return;
  }
  try {
    it->second->set_value();
  } catch (...) {
  }
  pending_connects_.erase(it);
}

void MediasoupSession::RejectConnect(const std::string& transport_id,
                                     const std::string& message) {
  auto it = pending_connects_.find(transport_id);
  if (it == pending_connects_.end()) {
    return;
  }
  try {
    it->second->set_exception(
        std::make_exception_ptr(std::runtime_error(message)));
  } catch (...) {
  }
  pending_connects_.erase(it);
}

void MediasoupSession::ResolveProduce(const std::string& request_id,
                                      const std::string& producer_id) {
  auto it = pending_produces_.find(request_id);
  if (it == pending_produces_.end()) {
    return;
  }
  try {
    it->second->set_value(producer_id);
  } catch (...) {
  }
  pending_produces_.erase(it);
}

void MediasoupSession::RejectProduce(const std::string& request_id,
                                     const std::string& message) {
  auto it = pending_produces_.find(request_id);
  if (it == pending_produces_.end()) {
    return;
  }
  try {
    it->second->set_exception(
        std::make_exception_ptr(std::runtime_error(message)));
  } catch (...) {
  }
  pending_produces_.erase(it);
}

void MediasoupSession::CancelPending(const std::string& message) {
  for (auto& entry : pending_connects_) {
    try {
      entry.second->set_exception(
          std::make_exception_ptr(std::runtime_error(message)));
    } catch (...) {
    }
  }
  pending_connects_.clear();
  for (auto& entry : pending_produces_) {
    try {
      entry.second->set_exception(
          std::make_exception_ptr(std::runtime_error(message)));
    } catch (...) {
    }
  }
  pending_produces_.clear();
}

std::future<void> MediasoupSession::OnConnect(
    mediasoupclient::Transport* transport,
    const nlohmann::json& dtls_parameters) {
  auto promise = std::make_shared<std::promise<void>>();
  std::future<void> future = promise->get_future();
  const std::string transport_id = transport->GetId();
  pending_connects_[transport_id] = promise;
  if (delegate_) {
    delegate_->OnConnectTransport(transport_id, JsonToString(dtls_parameters));
  }
  return future;
}

void MediasoupSession::OnConnectionStateChange(
    mediasoupclient::Transport* transport,
    const std::string& connection_state) {
  if (closed_ || !transport) {
    return;
  }
  const std::string transport_id = transport->GetId();
  if (transport_id == send_transport_id_) {
    send_connection_state_ = connection_state;
  } else if (transport_id == recv_transport_id_) {
    recv_connection_state_ = connection_state;
  } else {
    return;
  }
  const std::string sd = send_connection_state_;
  const std::string rd = recv_connection_state_;
  std::string aggregate;
  if (sd == "failed" || rd == "failed") {
    aggregate = "failed";
  } else if (sd == "closed" || rd == "closed") {
    aggregate = "closed";
  } else if ((sd == "connected" || sd == "completed") &&
             (rd == "connected" || rd == "completed")) {
    aggregate = "connected";
  } else if (sd == "disconnected" || rd == "disconnected") {
    aggregate = "disconnected";
  } else if (sd == "new" && rd == "new") {
    aggregate = "new";
  } else {
    aggregate = "connecting";
  }
  if (aggregate != last_reported_connection_state_) {
    last_reported_connection_state_ = aggregate;
    LOG(INFO) << "voice: transport state=" << aggregate
              << " send=" << sd << " recv=" << rd;
    if (delegate_) {
      delegate_->OnTransportConnectionState(aggregate);
    }
  }
}

std::future<std::string> MediasoupSession::OnProduce(
    mediasoupclient::SendTransport* transport,
    const std::string& kind,
    nlohmann::json rtp_parameters,
    const nlohmann::json& app_data) {
  const std::string request_id =
      "produce-" + std::to_string(next_produce_request_id_++);
  auto promise = std::make_shared<std::promise<std::string>>();
  std::future<std::string> future = promise->get_future();
  pending_produces_[request_id] = promise;
  if (delegate_) {
    delegate_->OnProduce(request_id, transport->GetId(), kind,
                         JsonToString(rtp_parameters), JsonToString(app_data));
  }
  return future;
}

std::future<std::string> MediasoupSession::OnProduceData(
    mediasoupclient::SendTransport* /*transport*/,
    const nlohmann::json& /*sctp_stream_parameters*/,
    const std::string& /*label*/,
    const std::string& /*protocol*/,
    const nlohmann::json& /*app_data*/) {
  std::promise<std::string> promise;
  promise.set_exception(
      std::make_exception_ptr(std::runtime_error("data channels not supported")));
  return promise.get_future();
}

void MediasoupSession::OnTransportClose(
    mediasoupclient::Producer* /*producer*/) {
  producer_.reset();
  if (delegate_) {
    delegate_->OnSessionError("producer_closed", "Local producer was closed");
  }
}

void MediasoupSession::OnTransportClose(
    mediasoupclient::Consumer* consumer) {
  if (!consumer) {
    return;
  }
  consumers_.erase(consumer->GetId());
}

}  // namespace velo
