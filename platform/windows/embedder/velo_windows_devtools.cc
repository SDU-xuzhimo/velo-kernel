// Copyright 2026 The Velo Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "velo/platform/windows/embedder/velo_windows_devtools.h"

#include <memory>
#include <optional>
#include <string>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_socket_factory.h"
#include "content/public/common/content_switches.h"
#include "net/base/net_errors.h"
#include "net/socket/server_socket.h"
#include "net/socket/tcp_server_socket.h"

namespace velo::windows {

namespace {

constexpr int kBackLog = 10;

class TCPServerSocketFactory : public content::DevToolsSocketFactory {
 public:
  explicit TCPServerSocketFactory(uint16_t port) : port_(port) {}
  TCPServerSocketFactory(const TCPServerSocketFactory&) = delete;
  TCPServerSocketFactory& operator=(const TCPServerSocketFactory&) = delete;

 private:
  // content::DevToolsSocketFactory:
  std::unique_ptr<net::ServerSocket> CreateForHttpServer() override {
    auto socket =
        std::make_unique<net::TCPServerSocket>(nullptr, net::NetLogSource());
    const int rv = socket->ListenWithAddressAndPort("127.0.0.1", port_,
                                                    kBackLog);
    if (rv != net::OK) {
      LOG(WARNING) << "[velo.windows] DevTools listen failed on port " << port_
                   << ": " << net::ErrorToString(rv);
      return nullptr;
    }
    net::IPEndPoint endpoint;
    if (socket->GetLocalAddress(&endpoint) == net::OK) {
      LOG(INFO) << "[velo.windows] DevTools listening on http://"
                << endpoint.ToString();
    }
    return socket;
  }

  std::unique_ptr<net::ServerSocket> CreateForTethering(
      std::string* out_name) override {
    return nullptr;
  }

  const uint16_t port_;
};

std::optional<uint16_t> GetDevToolsPort() {
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  if (!command_line.HasSwitch(switches::kRemoteDebuggingPort)) {
    return std::nullopt;
  }
  int port = 0;
  if (!base::StringToInt(
          command_line.GetSwitchValueASCII(switches::kRemoteDebuggingPort),
          &port) ||
      port <= 0 || port > 65535) {
    LOG(WARNING) << "[velo.windows] Invalid --remote-debugging-port";
    return std::nullopt;
  }
  return static_cast<uint16_t>(port);
}

}  // namespace

void StartVeloDevToolsServer(content::BrowserContext* browser_context) {
  CHECK(browser_context);
  const std::optional<uint16_t> port = GetDevToolsPort();
  if (!port) {
    LOG(INFO) << "[velo.windows] DevTools disabled";
    return;
  }
  content::DevToolsAgentHost::StartRemoteDebuggingServer(
      std::make_unique<TCPServerSocketFactory>(*port),
      browser_context->GetPath(), base::FilePath());
}

void StopVeloDevToolsServer() {
  content::DevToolsAgentHost::StopRemoteDebuggingServer();
}

}  // namespace velo::windows
