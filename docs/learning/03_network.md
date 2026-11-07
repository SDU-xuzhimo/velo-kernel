# 03 网络栈：URLLoader / NetworkService / WebSocket

> 阶段 3 学习产物。目标：搞清 Browser 进程如何**不依赖 WebContents** 发起应用级网络请求，以及 HTTP / WebSocket 分别走哪条链路、在哪个进程/线程、事件如何回到 UI。
> 参考实现：`content/browser/*`、`services/network/*`、`components/legion/websocket_client.cc`。

## 0. 结论速览

1. **Browser 进程本身就能联网**：不需要 WebContents，通过 `StoragePartition` 拿到 `SharedURLLoaderFactory` / `NetworkContext` 即可。
2. **HTTP 用 `SimpleURLLoader`**：它封装了 `network::mojom::URLLoader`；回调回到创建它的序列（这里是 UI）。
3. **真正的网络 IO 在 NetworkService 进程**：Browser 进程只持有 Mojo 代理，跨进程调用。
4. **WebSocket 更底层**：`NetworkContext::CreateWebSocket` + `WebSocketHandshakeClient`/`WebSocketClient`，消息收发走 **Mojo data pipe**。
5. **所有结果都通过 EventDispatcher 回到 Java**：`net.http.response`、`net.ws.state`、`net.ws.message`。
6. **线程契约不变**：回调在 UI 序列 → `Dispatch` 走同步快路径 → `NotifyJava`（见 `02_jni.md`）。

## 1. 进程与线程模型

```
┌──────────────────────────────────────────────┐
│ Browser process (UI 线程)                     │
│   VeloNetworkService                          │
│     ├─ SharedURLLoaderFactory  ──(Mojo)──┐    │
│     └─ VeloWebSocketClient     ──(Mojo)──┤    │
└──────────────────────────────────────────┼────┘
                                           ▼
┌──────────────────────────────────────────────┐
│ NetworkService 进程                           │
│   URLLoader / WebSocket / DNS / TLS / HTTP    │
└──────────────────────────────────────────────┘
```

- 我们只在 Browser 进程写代码，网络细节由 NetworkService 负责。
- `SimpleURLLoader` 的完成回调、WebSocket 的 mojom 回调，都回到**绑定时的序列**（我们绑定在 UI）。
- 因此现阶段事件直接 `Dispatch`；将来若在独立网络序列产生事件，仍需按 `02_jni.md` 的规则 `PostTask` 回 UI。

## 2. 应用级 HTTP：SimpleURLLoader

### 2.1 拿到 URLLoaderFactory

```cpp
content::BrowserContext* context = VeloContentBrowserClient::GetBrowserMainParts()
                                       ->GetBrowserContext();
content::StoragePartition* partition = context->GetDefaultStoragePartition();
url_loader_factory_ = partition->GetURLLoaderFactoryForBrowserProcess();
```

代码：`browser/network/network_service.cc:55`。

### 2.2 发请求

```cpp
auto request = std::make_unique<network::ResourceRequest>();
request->url = GURL(url);
request->method = "GET";

auto loader = network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
loader->DownloadToString(factory, callback,
                         network::SimpleURLLoader::kMaxBoundedStringDownloadSize);
```

- `NetworkTrafficAnnotationTag` 是 Chromium 的**流量注解**，必须提供。
- `loader` 必须活到回调；我们把它存进 `pending_requests_[request_id]`。
- 回调签名：`void(std::optional<std::string> body)`。

代码：`browser/network/network_service.cc:75`、`:99`。

### 2.3 结果事件

`net.http.response` 的 JSON 字段：

| 字段 | 含义 |
|---|---|
| `request_id` | Java 侧分配的请求 id |
| `url` | 最终 URL（可能重定向） |
| `net_error` | `net::Error`（0 = OK） |
| `status` | HTTP 状态码 |
| `body_size` | body 字节数 |
| `body_prefix` | body 前 200 字节（便于验证） |

代码：`browser/network/network_service.cc:121`。

### 2.4 真机验证（3.1）

```
[velo.chromium] event: net.http.response
  {"request_id":1,"url":"https://www.baidu.com/robots.txt",
   "net_error":0,"status":200,"body_size":2814,...}
```

## 3. WebSocket：mojom + data pipe

WebSocket 没有 `SimpleXxx` 封装，需要自己实现两个 mojom 接口：

- `network::mojom::WebSocketHandshakeClient`：握手阶段
- `network::mojom::WebSocketClient`：连接后的数据/关闭

### 3.1 发起连接

```cpp
network_context->CreateWebSocket(
    url, requested_protocols, net::SiteForCookies(), ...,
    net::MutableNetworkTrafficAnnotationTag(kTrafficAnnotation),
    handshake_remote, /*observer=*/..., /*auth=*/..., /*header_client=*/...,
    /*throttling=*/std::nullopt);
```

简化理解：对象是 `StoragePartition::GetNetworkContext()`，其余参数大多可给默认值。

代码：`browser/network/web_socket_client.cc:54`。

### 3.2 握手成功

```cpp
void OnConnectionEstablished(
    PendingRemote<WebSocket> socket,
    PendingReceiver<WebSocketClient> client_receiver,
    WebSocketHandshakeResponsePtr response,
    ScopedDataPipeConsumerHandle readable,   // 收：网络 -> 我们
    ScopedDataPipeProducerHandle writable);  // 发：我们 -> 网络
```

- `websocket_.Bind(socket)`
- `client_receiver_.Bind(client_receiver)`
- `readable_watcher_.Watch(readable, READABLE, ReadFromDataPipe)`
- `websocket_->StartReceiving()`

代码：`browser/network/web_socket_client.cc:113`。

### 3.3 收消息

```
OnDataFrame(fin, type, data_len)
  ├─ 把 read_buffer_ 扩容 data_len
  ├─ 暂停 client_receiver_
  └─ ReadFromDataPipe(): readable_->ReadData(...)
        └─ 读满后 Resume；若 fin -> CompleteMessage()
```

代码：`browser/network/web_socket_client.cc:145`、`:181`、`:210`。

### 3.4 发消息

```cpp
websocket_->SendMessage(WebSocketMessageType::TEXT, text.size());
writable_->WriteAllData(base::as_byte_span(text));
```

顺序很重要：先告诉网络服务"有一条多长的消息"，再把字节写进 data pipe。连接未建立时先排队，`open` 后 flush。

代码：`browser/network/web_socket_client.cc:226`、`:218`。

### 3.5 状态/消息事件

| 事件 | 触发 |
|---|---|
| `net.ws.state` = `connecting` | 调用 `Connect` |
| `net.ws.state` = `open` | 握手成功 |
| `net.ws.state` = `closed` | 对端/本端关闭 |
| `net.ws.state` = `error` | 握手失败 / 管道错误 |
| `net.ws.message` | 收到完整文本消息 |

`net.ws.message` 字段：`connection_id`、`text`。

### 3.6 真机验证（3.2）

```
net.ws.state   {"connection_id":1,"state":"connecting"}
net.ws.state   {"connection_id":1,"state":"open"}
net.ws.message {"connection_id":1,"text":"hello from velo"}
```

## 4. 代码位置速查

| 文件 | 作用 |
|---|---|
| `browser/network/network_service.{h,cc}` | HTTP + WebSocket 的入口；持有 factory/network context 和连接表 |
| `browser/network/web_socket_client.{h,cc}` | WebSocket 握手/收发实现 |
| `android/velo_jni.cc:153` | `JNI_VeloRuntime_Fetch` |
| `android/velo_jni.cc:163` | `JNI_VeloRuntime_ConnectWebSocket` |
| `android/velo_jni.cc:172` | `JNI_VeloRuntime_SendWebSocketText` |
| `BUILD.gn` | 增加 `//services/network/public/{cpp,mojom}`、`//mojo/public/cpp/{bindings,system}` |

## 5. 踩坑

1. **`set_disconnect_handler()` 必须先 `Bind`**：它内部 `DCHECK(is_bound())`（`mojo/public/cpp/bindings/lib/binding_state.h:58`）。先 `BindNewPipeAndPassRemote()` 再设 handler。
2. **WebSocket 的 data pipe 是流式的**：`OnDataFrame` 只告诉你长度，真正的字节要从 `readable` 里按长度读满；不能假设一次读完。
3. **`SimpleURLLoader` 要保活**：局部 `unique_ptr` 返回即销毁会取消请求，必须存到成员/容器里。
4. **WeakPtr 不能跨序列**：见 `02_jni.md` 第 10 节。

## 6. 验收对照

| 计划验收项 | 结果 |
|---|---|
| 能说清 URLLoader 在哪个进程/线程 | Browser 持有代理，NetworkService 执行 IO；回调在创建序列（UI） |
| 能发一次 HTTP 并在 UI 看到 | `net.http.response` status 200 / net_error 0 |
| 能连 WebSocket 并双向收发 | `open` + `net.ws.message` 收到 echo |
| 事件回 UI 的线程契约 | `delivering event ... on thread <UI>` |

## 7. 已知问题

- renderer 偶发崩溃：`ui/base/resource/resource_bundle.cc:1284 Unable to find resource: 49226`。
  这是 `velo.pak` **资源不全**导致的，与网络代码无关；需要后续补 pak 或定位该资源。

## 8. 下一步

- 修 renderer 缺资源 49226；
- WebSocket 关闭/重连、消息序列号（为语音房信令做可靠性）；
- 阶段 4：Mojo + WebUI 诊断页（与 EventDispatcher 并行的第二条通道）。
