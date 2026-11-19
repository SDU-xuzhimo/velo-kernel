// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/core/chromium/network/web_socket_client.h"

#include <optional>
#include <string>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/logging.h"
#include "net/base/isolation_info.h"
#include "net/base/net_errors.h"
#include "net/cookies/site_for_cookies.h"
#include "net/storage_access_api/status.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "url/origin.h"

namespace velo {

namespace {

// WebSocket 连接也要求流量注解。
constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("velo_web_socket", R"(
      semantics {
        sender: "Velo"
        description: "Opens a WebSocket used by the Velo learning app."
        trigger: "Java calls VeloRuntime.connectWebSocket()."
        data: "Text messages exchanged with the WebSocket server."
        destination: WEBSITE
      }
      policy {
        cookies: "Does not include or store cookies."
      }
    )");

}  // namespace

VeloWebSocketClient::VeloWebSocketClient(Delegate* delegate)
    : delegate_(delegate),
      readable_watcher_(FROM_HERE, mojo::SimpleWatcher::ArmingPolicy::MANUAL) {}

VeloWebSocketClient::~VeloWebSocketClient() = default;

void VeloWebSocketClient::Connect(
    network::mojom::NetworkContext* network_context,
    const GURL& url) {
  if (!network_context) {
    NotifyError(net::ERR_FAILED);
    return;
  }

  closed_ = false;

  // 必须先绑定再设置断连回调：set_disconnect_handler 内部 DCHECK(is_bound())。
  auto handshake_remote = handshake_receiver_.BindNewPipeAndPassRemote();
  handshake_receiver_.set_disconnect_handler(
      base::BindOnce(&VeloWebSocketClient::NotifyError,
                     weak_factory_.GetWeakPtr(), net::ERR_CONNECTION_CLOSED));

  network_context->CreateWebSocket(
      url, /*requested_protocols=*/{},
      net::SiteForCookies(),
      net::StorageAccessApiStatus::kNone,
      net::IsolationInfo::CreateForInternalRequest(url::Origin::Create(url)),
      /*additional_headers=*/{}, network::mojom::kBrowserProcessId,
      url::Origin::Create(url), network::mojom::ClientSecurityState::New(),
      network::mojom::kWebSocketOptionBlockAllCookies,
      net::MutableNetworkTrafficAnnotationTag(kTrafficAnnotation),
      std::move(handshake_remote),
      /*url_loader_network_observer=*/mojo::NullRemote(),
      /*auth_handler=*/mojo::NullRemote(),
      /*header_client=*/mojo::NullRemote(),
      /*throttling_profile_id=*/std::nullopt);
}

void VeloWebSocketClient::SendText(const std::string& text) {
  if (!open_) {
    pending_writes_.push_back(text);
    return;
  }
  SendNow(text);
}

void VeloWebSocketClient::OnOpeningHandshakeStarted(
    network::mojom::WebSocketHandshakeRequestPtr request) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

void VeloWebSocketClient::OnFailure(const std::string& message,
                                    int net_error,
                                    int response_code) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  NotifyError(net_error);
}

void VeloWebSocketClient::OnConnectionEstablished(
    mojo::PendingRemote<network::mojom::WebSocket> socket,
    mojo::PendingReceiver<network::mojom::WebSocketClient> client_receiver,
    network::mojom::WebSocketHandshakeResponsePtr response,
    mojo::ScopedDataPipeConsumerHandle readable,
    mojo::ScopedDataPipeProducerHandle writable) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  websocket_.Bind(std::move(socket));
  readable_ = std::move(readable);
  writable_ = std::move(writable);
  client_receiver_.Bind(std::move(client_receiver));
  client_receiver_.set_disconnect_handler(
      base::BindOnce(&VeloWebSocketClient::NotifyClosed,
                     weak_factory_.GetWeakPtr(), 0, "connection closed"));

  CHECK_EQ(readable_watcher_.Watch(
               readable_.get(), MOJO_HANDLE_SIGNAL_READABLE,
               MOJO_TRIGGER_CONDITION_SIGNALS_SATISFIED,
               base::BindRepeating(&VeloWebSocketClient::ReadFromDataPipe,
                                   base::Unretained(this))),
           MOJO_RESULT_OK);

  // 连接已建立，握手管道即将断开，改用 client 管道监测对端消失。
  handshake_receiver_.set_disconnect_handler(base::DoNothing());

  websocket_->StartReceiving();
  open_ = true;
  closed_ = false;
  if (delegate_) {
    delegate_->OnOpen();
  }
  FlushPendingWrites();
}

void VeloWebSocketClient::OnDataFrame(
    bool finish,
    network::mojom::WebSocketMessageType type,
    uint64_t data_len) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (data_len == 0) {
    if (finish) {
      CompleteMessage();
    }
    return;
  }

  const size_t old_size = read_buffer_.size();
  read_buffer_.resize(old_size + static_cast<size_t>(data_len));
  read_finished_ = finish;
  // 收到一帧后暂停 client 回调，先把 data pipe 里的数据读完。
  client_receiver_.Pause();
  ReadFromDataPipe(MOJO_RESULT_OK, mojo::HandleSignalsState());
}

void VeloWebSocketClient::OnDropChannel(bool was_clean,
                                        uint16_t code,
                                        const std::string& reason) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  NotifyClosed(static_cast<int>(code), reason);
}

void VeloWebSocketClient::OnClosingHandshake() {}

void VeloWebSocketClient::ReadFromDataPipe(
    MojoResult result,
    const mojo::HandleSignalsState& state) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!readable_) {
    return;
  }

  size_t bytes_read = 0;
  MojoResult read_result = readable_->ReadData(
      MOJO_READ_DATA_FLAG_NONE,
      base::span(read_buffer_).subspan(read_index_), bytes_read);
  if (read_result == MOJO_RESULT_OK) {
    read_index_ += bytes_read;
    if (read_index_ < read_buffer_.size()) {
      readable_watcher_.ArmOrNotify();
    } else {
      client_receiver_.Resume();
      if (read_finished_) {
        CompleteMessage();
      }
    }
  } else if (read_result == MOJO_RESULT_SHOULD_WAIT) {
    readable_watcher_.ArmOrNotify();
  } else {
    NotifyError(net::ERR_FAILED);
  }
}

void VeloWebSocketClient::CompleteMessage() {
  std::string text(read_buffer_.begin(), read_buffer_.end());
  read_buffer_.clear();
  read_index_ = 0;
  read_finished_ = false;
  if (delegate_) {
    delegate_->OnTextMessage(text);
  }
}

void VeloWebSocketClient::FlushPendingWrites() {
  while (open_ && !pending_writes_.empty()) {
    std::string text = std::move(pending_writes_.front());
    pending_writes_.pop_front();
    SendNow(text);
  }
}

void VeloWebSocketClient::SendNow(const std::string& text) {
  if (!websocket_ || !writable_) {
    return;
  }
  websocket_->SendMessage(network::mojom::WebSocketMessageType::TEXT,
                          text.size());
  MojoResult result = writable_->WriteAllData(base::as_byte_span(text));
  if (result != MOJO_RESULT_OK) {
    LOG(ERROR) << "[velo.chromium] websocket write failed: " << result;
    NotifyError(net::ERR_FAILED);
  }
}

void VeloWebSocketClient::NotifyClosed(int code, const std::string& reason) {
  if (closed_) {
    return;
  }
  closed_ = true;
  open_ = false;
  if (delegate_) {
    delegate_->OnClose(code, reason);
  }
}

void VeloWebSocketClient::NotifyError(int net_error) {
  if (closed_) {
    return;
  }
  closed_ = true;
  open_ = false;
  if (delegate_) {
    delegate_->OnError(net_error);
  }
}

}  // namespace velo
