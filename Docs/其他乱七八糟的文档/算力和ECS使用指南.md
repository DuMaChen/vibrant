# 一、算力使用说明

## 0) 端点与鉴权

* **非流式/流式统一端点**：
  `https://ai.synnovator.com:9443/v1`
* **Headers**：
  * `Authorization: Bearer <APP_KEY>`
  * `Content-Type: application/json`

---

## 1) 参数全集（Chat Completions）

> 说明：下列为“平台通用参数超集”。不同模型的支持范围与默认值可能有差异，请以具体模型说明为准。

| 参数                  |              类型 |  必选 | 说明 / 规则                                  |                 |
| ------------------- | --------------: | :-: | ---------------------------------------- | --------------- |
| `model`             |          string |  是  | 模型 ID                                    |                 |
| `messages`          |           array |  是  | 对话列表（详见下）                                |                 |
| ├ `role`            |          string |  否  | `user` / `assistant` / `system`          |                 |
| └ `content`         |    string/array |  是  | 文本或多段内容（见“多模态”）                          |                 |
| `temperature`       |           float |  否  | (0, 2) 越大越发散                             |                 |
| `top_p`             |           float |  否  | (0, 1] 采样                                |                 |
| `top_k`             |             int |  否  | [1, 100] 采样                              |                 |
| `max_tokens`        |             int |  否  | 最大生成长度，一般 (0, 2048]                      |                 |
| `stop`              | string/string[] |  否  | 停止词                                      |                 |
| `n`                 |             int |  否  | 生成多少个 `choices`                          |                 |
| `presence_penalty`  |           float |  否  | [-2, 2] 存在惩罚                             |                 |
| `frequency_penalty` |           float |  否  | [-2, 2] 频率惩罚                             |                 |
| `response_format`   |          object |  否  | `{type: "text"                           | "json_object"}` |
| `seed`              |             int |  否  | (0, 9,223,372,036,854,775,807] 固定随机性     |                 |
| `stream`            |            bool |  否  | 是否流式（SSE），默认 `false`                     |                 |
| `stream_options`    |          object |  否  | 仅 `stream=true` 生效                       |                 |
| └ `include_usage`   |            bool |  否  | 若 `true`，末尾追加 1 个 usage 块（`choices: []`） |                 |
| `user`              |          string |  否  | 业务侧用户 ID（审计/AB 实验）                       |                 |

**messages 规则（重要）**

* `system` **只能出现在开头**（`messages[0]`），其 `content` 允许为空。
* `assistant` 与 `user` **必须交替**出现；最后一个 `message` **必须是 `user`**。
* `content` 可为：

  * **string**：纯文本
  * **array**：多段内容（多模态）。每段对象包含：

    * `type`: `"text"` / `"image_url"`
    * `text`: string（当 `type="text"`）
    * `image_url`: `{ "url": "<http(s) 或 base64>" }`（当 `type="image_url"`）

---

## 2) 最小可运行样例（非流式）

**Python（OpenAI SDK）**

```python
from openai import OpenAI
client = OpenAI(base_url="https://ai.synnovator.com:9443/v1", api_key="YOUR_APP_KEY")

resp = client.chat.completions.create(
    model="YOUR_MODEL_ID",
    messages=[
        {"role": "system", "content": "你是专业助理。"},
        {"role": "user", "content": "你好！用一句话介绍你自己。"}
    ],
    temperature=0.7,
    max_tokens=200,
)
print(resp.choices[0].message.content)
```

**Node.js（OpenAI SDK）**

```js
import OpenAI from "openai";
const client = new OpenAI({
  baseURL: "https://ai.synnovator.com:9443/v1",
  apiKey: process.env.APP_KEY,
});
const resp = await client.chat.completions.create({
  model: process.env.MODEL_ID,
  messages: [{ role: "user", content: "你好！" }],
});
console.log(resp.choices[0].message.content);
```

---

## 3) 完整参数模板（含多模态 & JSON 输出）

```jsonc
POST /v1/chat/completions
{
  "model": "YOUR_MODEL_ID",
  "messages": [
    { "role": "system", "content": "" },
    { "role": "user", "content": [
        { "type": "text", "text": "你好" }
      ]
    }
  ],
  "temperature": 0.5,
  "top_p": 1.0,
  "top_k": 40,
  "presence_penalty": 0.0,
  "frequency_penalty": 0.0,
  "max_tokens": 512,
  "stop": ["<END>"],
  "n": 1,
  "seed": 1234,
  "response_format": { "type": "json_object" },
  "user": "uid-123",
  "stream": false
}
```

---

## 4) **流式**与**非流式** —— Python & JS 四套写法

### 4.1 Python · OpenAI SDK —— 非流式

```python
from openai import OpenAI
client = OpenAI(base_url="https://ai.synnovator.com:9443/v1", api_key="YOUR_APP_KEY")

resp = client.chat.completions.create(
    model="YOUR_MODEL_ID",
    messages=[{"role":"user","content":"列出3条学习图论的建议"}],
    temperature=0.3,
    top_p=1,
    top_k=50,
    max_tokens=256,
    response_format={"type":"text"}  # 或 {"type":"json_object"}
)
print(resp.id, resp.model, resp.created)
print(resp.choices[0].finish_reason)  # stop / length / content_filter / tool_calls ...
print(resp.choices[0].message.content)
print(resp.usage)  # 可能包含 prompt_tokens / completion_tokens / total_tokens
```

### 4.2 Python · OpenAI SDK —— **流式**（含 `include_usage`）

```python
from openai import OpenAI
import time, json
client = OpenAI(base_url="https://ai.synnovator.com:9443/v1", api_key="YOUR_APP_KEY")

start = time.time()
stream = client.chat.completions.create(
    model="YOUR_MODEL_ID",
    messages=[{"role": "user", "content": "一步步讲解拓扑排序。"}],
    temperature=0.7,
    stream=True,
    stream_options={"include_usage": True}
)

first_ts = None
final_text = []

for chunk in stream:
    # usage 块：choices 为空、包含 usage
    if getattr(chunk, "usage", None) and not chunk.choices:
        print("\nUSAGE:", chunk.usage)
        continue

    choice = chunk.choices[0]
    delta = choice.delta
    piece = delta.content or ""
    if piece.strip() and first_ts is None:
        first_ts = time.time()
    final_text.append(piece)

print("TTFT(ms) =", round((first_ts - start)*1000, 2) if first_ts else -1)
print("ANSWER:\n", "".join(final_text))
```

### 4.3 Python · `requests` —— 非流式

```python
import requests, json

url = "https://ai.synnovator.com:9443/v1/chat/completions"
headers = {"Authorization": "Bearer YOUR_APP_KEY", "Content-Type": "application/json"}
payload = {
  "model": "YOUR_MODEL_ID",
  "messages": [{"role": "user", "content": "给我一个能匹配邮箱的正则表达式。"}],
  "temperature": 0.2,
  "max_tokens": 200,
  "stream": False
}

r = requests.post(url, headers=headers, json=payload, timeout=60)
r.raise_for_status()
data = r.json()
print(data["choices"][0]["message"]["content"])
```

### 4.4 Python · `requests` —— **流式**（SSE & `include_usage`）

```python
import requests, json, time
url = "https://ai.synnovator.com:9443/v1/chat/completions"
headers = {"Authorization": "Bearer YOUR_APP_KEY", "Content-Type": "application/json"}
payload = {
  "model": "YOUR_MODEL_ID",
  "messages": [{"role": "user", "content": "把快速排序讲成三岁能懂。"}],
  "stream": True,
  "stream_options": {"include_usage": True}
}

t0 = time.time()
with requests.post(url, headers=headers, json=payload, stream=True, timeout=120) as resp:
    resp.raise_for_status()
    first = None
    buf = []
    for line in resp.iter_lines(decode_unicode=True):
        if not line: 
            continue
        if line == "data: [DONE]":
            break
        if not line.startswith("data: "):
            continue
        chunk = json.loads(line[6:])
        # usage 块：choices 为空
        if chunk.get("usage") and not chunk.get("choices"):
            print("\nUSAGE:", chunk["usage"])
            continue
        choice = chunk["choices"][0]
        piece = (choice.get("delta") or {}).get("content") or ""
        if piece.strip() and first is None:
            first = time.time()
        buf.append(piece)

print("TTFT(ms) =", round((first - t0)*1000, 2) if first else -1)
print("ANSWER:\n", "".join(buf))
```

### 4.5 Node.js · OpenAI SDK —— 非流式

```js
import OpenAI from "openai";
const client = new OpenAI({
  baseURL: "https://ai.synnovator.com:9443/v1",
  apiKey: process.env.APP_KEY,
});
const resp = await client.chat.completions.create({
  model: process.env.MODEL_ID,
  messages: [
    { role: "system", content: "" },
    { role: "user", content: "用通俗语言解释贝叶斯定理。" },
  ],
  temperature: 0.7,
  response_format: { type: "text" }
});
console.log(resp.choices[0].message.content);
```

### 4.6 Node.js · OpenAI SDK —— **流式**（含 `include_usage`）

```js
import OpenAI from "openai";
const client = new OpenAI({ baseURL: "https://ai.synnovator.com:9443/v1", apiKey: process.env.APP_KEY });

const started = Date.now();
const stream = await client.chat.completions.create({
  model: process.env.MODEL_ID,
  messages: [{ role: "user", content: "请写出拓扑排序的伪代码并解释每步目的。" }],
  stream: true,
  stream_options: { include_usage: true },
});

let first = null;
let text = "";
for await (const chunk of stream) {
  if (chunk.usage && (!chunk.choices || chunk.choices.length === 0)) {
    console.log("\nUSAGE:", chunk.usage);
    continue;
  }
  const piece = chunk.choices?.[0]?.delta?.content || "";
  if (!first && piece.trim()) first = Date.now();
  text += piece;
}
console.log("TTFT(ms):", first ? (first - started) : -1);
console.log(text);
```

### 4.7 Node.js · 原生 `fetch` —— 非流式

```js
const resp = await fetch("https://ai.synnovator.com:9443/v1/chat/completions", {
  method: "POST",
  headers: {
    "Authorization": `Bearer ${process.env.APP_KEY}`,
    "Content-Type": "application/json"
  },
  body: JSON.stringify({
    model: process.env.MODEL_ID,
    messages: [{ role: "user", content: "给我5条写作提升技巧。" }],
    stream: false
  })
});
if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
const data = await resp.json();
console.log(data.choices[0].message.content);
```

### 4.8 Node.js · 原生 `fetch` —— **流式**（SSE & `include_usage`）

```js
const resp = await fetch("https://ai.synnovator.com:9443/v1/chat/completions", {
  method: "POST",
  headers: {
    "Authorization": `Bearer ${process.env.APP_KEY}`,
    "Content-Type": "application/json"
  },
  body: JSON.stringify({
    model: process.env.MODEL_ID,
    messages: [{ role: "user", content: "把Dijkstra算法讲给中学生听。" }],
    stream: true,
    stream_options: { include_usage: true }
  })
});
if (!resp.ok) throw new Error(`HTTP ${resp.status}`);

const reader = resp.body.getReader();
const decoder = new TextDecoder();
let buf = "", first = null, started = Date.now();

while (true) {
  const {done, value} = await reader.read();
  if (done) break;
  buf += decoder.decode(value, {stream: true});
  const lines = buf.split(/\r?\n/);
  buf = lines.pop() || "";
  for (const line of lines) {
    if (line === "data: [DONE]") { reader.cancel(); break; }
    if (!line.startsWith("data: ")) continue;
    const chunk = JSON.parse(line.slice(6));
    if (chunk.usage && (!chunk.choices || chunk.choices.length === 0)) {
      console.log("\nUSAGE:", chunk.usage);
      continue;
    }
    const piece = chunk.choices?.[0]?.delta?.content || "";
    if (!first && piece.trim()) first = Date.now();
    process.stdout.write(piece);
  }
}
console.log("\nTTFT(ms):", first ? (first - started) : -1);
```

---

## 5) 返回结构与解析

### 5.1 非流式（典型）

```json
{
  "id": "chatcmpl-123",
  "object": "chat.completion",
  "created": 1677652288,
  "model": "xxx-chat",
  "choices": [{
    "index": 0,
    "finish_reason": "stop",
    "message": { "role": "assistant", "content": "..." }
  }],
  "usage": { "prompt_tokens": 9, "completion_tokens": 12, "total_tokens": 21 }
}
```

**要点**：

* `finish_reason`: `stop` / `length` / `content_filter` / `tool_calls`(或`function_call`)
* `usage`: 非流式一般直接返回；流式 **可能只在最后** 通过 `stream_options.include_usage` 单独追加。

### 5.2 流式（SSE）

* 每行形如：`data: {...}`；最后以 `data: [DONE]` 结束。
* **正常切片示例**：

  ```json
  {"id":"...","object":"chat.completion.chunk","created":1694268190,"model":"xxx-chat",
   "choices":[{"index":0,"delta":{"role":"assistant"},"finish_reason":null}]}
  {"id":"...","object":"chat.completion.chunk","created":1694268190,"model":"xxx-chat",
   "choices":[{"index":0,"delta":{"content":"Hello"},"finish_reason":null}]}
  ...
  {"id":"...","object":"chat.completion.chunk","created":1694268190,"model":"xxx-chat",
   "choices":[{"index":0,"delta":{},"finish_reason":"stop"}]}
  ```
* **`include_usage=true` 时**，末尾会多一条 `choices: []` 的 usage 块：

  ```json
  {"id":"...","object":"chat.completion.chunk","created":1694268199,"model":"xxx-chat",
   "choices":[], "usage": {"prompt_tokens":9,"completion_tokens":120,"total_tokens":129}}
  ```
* **流式异常**：若建立连接后出错，会在**流中**返回：

  ```json
  {"error":{"code":"500001","type":"INVOKE_MODEL_ERROR","message":"服务接口异常，请联系管理员"}}
  ```

---

## 6) 故障处理与韧性工程

### 6.1 错误类型与建议

| 场景               | 识别方式                                     | 建议                                 |
| ---------------- | ---------------------------------------- | ---------------------------------- |
| **429 / 限流**     | HTTP 429；错误文案含 “Too Many Requests/饱和/限流” | **指数退避 + 抖动** 重试；本地并发降级；切分至多账号/多路由 |
| **timeout / 超时** | 超时异常                                     | 增大超时；降低并发；就近路由；必要时缩短上下文            |
| **network / 网络** | 连接重置/拒绝/不可达                              | 稳定网络；代理复用；断路器与重连                   |
| **upstream 5xx** | 502/503/504 或文案含 5xx                     | 联系管理员                         |
| **参数错误**         | 400/422；文案含 invalid param                | 立即**修正**参数，**不要重试**                |

### 6.2 Python：指数退避 + 抖动（仅对 429）

```python
import asyncio, random
from openai import AsyncOpenAI

async def create_with_retry(base_url, key, model, messages,
                            max_attempts=5, base_delay_ms=200):
    client = AsyncOpenAI(api_key=key, base_url=base_url, max_retries=0)
    attempt = 0
    while attempt < max_attempts:
        try:
            return await client.chat.completions.create(
                model=model, messages=messages, temperature=0.7
            )
        except Exception as e:
            msg = str(e).lower()
            is_429 = ("429" in msg) or ("too many requests" in msg) or ("饱和" in msg)
            if not is_429:
                raise
            attempt += 1
            backoff = int(base_delay_ms * (2 ** (attempt - 1)) * (0.8 + random.random()*0.5))
            await asyncio.sleep(backoff / 1000.0)
    raise RuntimeError("max attempts reached")
```

### 6.3 Node：信号量限并发 + 429 退避

```js
class Semaphore {
  constructor(n){ this.n=n; this.q=[]; }
  acquire(){ return new Promise(res => this.n ? (this.n--, res()) : this.q.push(res)); }
  release(){ (this.q.length ? this.q.shift()() : this.n++); }
}

async function withRetry(task, maxAttempts=5, baseMs=200){
  let attempt=0;
  while (attempt<maxAttempts){
    try { return await task(); }
    catch(e){
      const msg = String(e?.message ?? e).toLowerCase();
      const is429 = msg.includes("429") || msg.includes("too many requests") || msg.includes("饱和");
      if (!is429) throw e;
      attempt++;
      const backoff = Math.floor(baseMs * (2**(attempt-1)) * (0.8 + Math.random()*0.5));
      await new Promise(r => setTimeout(r, backoff));
    }
  }
  throw new Error("max attempts reached");
}
```

### 6.4 并发池化（每个 `(base_url, model)` 单独限流）

```python
import asyncio
class PoolLimiter:
    def __init__(self, capacity:int):
        self.capacity = capacity
        self._sems = {}
        self._lock = asyncio.Lock()
    async def acquire(self, base_url, model):
        key = (base_url, model)
        async with self._lock:
            if key not in self._sems:
                self._sems[key] = asyncio.Semaphore(self.capacity)
            sem = self._sems[key]
        await sem.acquire()
        return sem
```

> 做法：全局并发 + 模型级并发**双层**限流，避免把单一上游冲垮。

### 6.5 观测与账务

* **TTFT（首字延迟）**：自发起到首个非空 `delta.content` 的时间（流式）。记录 `p50/p95/p99`。
* **Usage**：若流式需要统计，启用 `stream_options.include_usage=true`；否则走代理侧/账单侧统计。
* **去重**：如支持 `Idempotency-Key`，重试时携带，避免重复计费；或用 `request_hash` 做业务去重。

---


## 7) 常见报错与排查清单（Checklist）

* [ ] **角色顺序**：`system` 仅首位；`user/assistant` 交替；最后一个必须是 `user`
* [ ] **超长上下文**：检查 `max_tokens` 与上下文长度，必要时启用裁剪/摘要
* [ ] **429**：降低并发，指数退避，拆分路由/账号/模型
* [ ] **超时**：增大超时，减少并发；排查网络/代理
* [ ] **参数无效**：立即修正，不要重试
* [ ] **usage 统计**：流式下需要末尾用 `include_usage=true`；或走代理账单

---

## 9) cURL 速查

```bash
curl --request POST \
  --url https://ai.synnovator.com:9443/v1/chat/completions \
  --header 'Authorization: Bearer YOUR_APP_KEY' \
  --header 'Content-Type: application/json' \
  --data '{
    "model":"YOUR_MODEL_ID",
    "messages":[{"role":"user","content":"Hello"}],
    "stream": false
  }'
```

---



# 二、ECS使用说明：

大赛ECS采用SSH密钥对进行远程SSH身份验证，SSH密钥对生成命令为：

```Shell
# 密钥文件默认创建于(~/.ssh/id_ed25519)，~/.ssh/id_ed25519.pub即为公钥文件
ssh-keygen -C "手机or邮箱"
```

请妥善保管密钥文件（~/.ssh/id_ed25519），密钥文件作为唯一远程访问ECS的凭证。

请团队代表将手机号、提案ID、公钥文件发给小助手，小助手后续会告知分配给您的大赛ECS的访问地址，请打开终端以远程SSH的方式访问ECS，具体命令如下：

```Shell
# 使用默认密钥文件
ssh root@xxx.xxx.xxx.xxx
# 指定密钥文件
ssh -i "密钥文件路径 如：~/.ssh/id_ed25519" root@xxx.xxx.xxx.xxx
```

大赛用ECS默认开放9080端口、9443端口，可用于对外服务部署。
