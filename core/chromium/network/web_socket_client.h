// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VELO_CORE_CHROMIUM_NETWORK_WEB_SOCKET_CLIENT_H_
#define VELO_CORE_CHROMIUM_NETWORK_WEB_SOCKET_CLIENT_H_

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/values.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/system/data_pipe.h"
#include "mojo/public/cpp/system/simple_watcher.h"
#include "services/network/public/mojom/websocket.mojom.h"
#include "url/gurl.h"

namespace network::mojom {
class NetworkContext;
}  // namespace network::mojom

namespace velo {

// 阶段 3.2 / A4：browser 进程内的最小 WebSocket 客户端（文本消息）。
// 握手/收发走 network::mojom::WebSocket + Mojo data pipe。
class VeloWebSocketClient : public network::mojom::WebSocketHandshakeClient,
                            public network::mojom::WebSocketClient {
 public:
  class Delegate {
   public:
    virtual ~Delegate() = default;

    virtual void OnOpen() = 0;
    virtual void OnTextMessage(const std::string& text) = 0;
    virtual void OnClose(int code, const std::string& reason) = 0;
    virtual void OnError(int net_error) = 0;
  };

  explicit VeloWebSocketClient(Delegate* delegate);
  VeloWebSocketClient(const VeloWebSocketClient&) = delete;
  VeloWebSocketClient& operator=(const VeloWebSocketClient&) = delete;
  ~VeloWebSocketClient() override;

  void Connect(network::mojom::NetworkContext* network_context, const GURL& url);
  void SendText(const std::string& text);

 private:
  // network::mojom::WebSocketHandshakeClient:
  void OnOpeningHandshakeStarted(
      network::mojom::WebSocketHandshakeRequestPtr request) override;
  void OnFailure(const std::string& message,
                 int net_error,
                 int response_code) override;
  void OnConnectionEstablished(
      mojo::PendingRemote<network::mojom::WebSocket> socket,
      mojo::PendingReceiver<network::mojom::WebSocketClient> client_receiver,
      network::mojom::WebSocketHandshakeResponsePtr response,
      mojo::ScopedDataPipeConsumerHandle readable,
      mojo::ScopedDataPipeProducerHandle writable) override;

  // network::mojom::WebSocketClient:
  void OnDataFrame(bool finish,
                   network::mojom::WebSocketMessageType type,
                   uint64_t data_len) override;
  void OnDropChannel(bool was_clean,
                     uint16_t code,
                     const std::string& reason) override;
  void OnClosingHandshake() override;

  void ReadFromDataPipe(MojoResult result,
                        const mojo::HandleSignalsState& state);
  void CompleteMessage();
  void FlushPendingWrites();
  void SendNow(const std::string& text);
  void NotifyClosed(int code, const std::string& reason);
  void NotifyError(int net_error);

  raw_ptr<Delegate> delegate_;
  bool open_ = false;
  bool closed_ = false;

  std::vector<uint8_t> read_buffer_;
  size_t read_index_ = 0;
  bool read_finished_ = false;
  std::deque<std::string> pending_writes_;

  mojo::Receiver<network::mojom::WebSocketHandshakeClient> handshake_receiver_{
      this};
  mojo::Receiver<network::mojom::WebSocketClient> client_receiver_{this};
  mojo::Remote<network::mojom::WebSocket> websocket_;
  mojo::ScopedDataPipeConsumerHandle readable_;
  mojo::ScopedDataPipeProducerHandle writable_;
  mojo::SimpleWatcher readable_watcher_;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<VeloWebSocketClient> weak_factory_{this};
};

}  // namespace velo

#endif  // VELO_CORE_CHROMIUM_NETWORK_WEB_SOCKET_CLIENT_H_
