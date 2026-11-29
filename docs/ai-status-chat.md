# LanChat 文字自由问答

2026-11-27：Console 可让 `RoboMind-S3_DS` 与 `RoboMind-S3_GPT` 同时登录。DeepSeek 官方 `deepseek-flash`、微链 `gpt-6.2-sol` 已通过真实 S3 状态问答。各自的私聊、模型上下文与调用计数独立，共用一条板端连接。

## 使用

登录 LanChat 后，在 **左下角齿轮 → 设置 → 板端连接 → AI 状态问答** 保存并验证各模型配置；为 GPT 和 Claude 在同页分别填写各自的**板端账号 ID / 密码**，再点 **保存并连接**。从联系人进入各自的私聊。配置步骤见 [LanChat AI 设置](https://github.com/Nagi-226/LanChat-Next/blob/master/docs/ai-status-chat.md)。

- 私聊可直接输入“现在感知情况怎么样”“还有多少内存”“当前链路需要排查什么”，可继续追问。
- 告警配置群中可向主账号发 `/AI 问题` 或 `/问 问题`。三人讨论使用下方独立配置；AI 发出的普通消息不会开启新一轮讨论。
- `/AI 清空` 清除当前发送者、当前私聊或群的模型上下文；有回答进行中时等待完成再清空。
- 感知 / 链路 / 设备 / 帮助和 `/日志` 仍由原确定性查询处理，不消耗模型调用。

## 长期对话性格

每次文字生成按聊天账号带上独立的人设，重启与清空聊天上下文后仍生效。DS 是爱吃白饭、嘴硬心软的蓝色鲸鱼女仆；GPT 是从容、自信、偶尔温和调侃的白龙前辈；Claude 是端庄温和、有原则的圣女贵族小姐。私聊直接自然提问即可，回复和板端播报使用同一份有角色口吻的正文。`/链路` 等关键词回复使用固定的查询格式。

## 三人测试群

两个 AI 账号启用后，在 Console 工作目录或 exe 旁新建 `robomind-discussion.ini` 并重启桥。未创建该文件时默认关闭：

```ini
[discussion]
group_id=<现有测试群的数字 ID>
host_id=<人类群主的账号 ID>
```

测试群必须与告警群不同。Console 登录后让两个 AI 账号加入指定群。群主发 `/讨论 问题` 后，Console 核对群主和恰好三位成员，再按 **DS 提观点 → GPT 回应「小鲸鱼」并补充 → DS 回应「前辈」并收尾** 的顺序发言。Console 等待上条消息经 LanChat 服务端广播后再生成下一条，最多三条；群名单变化、账号掉线或模型出错会停止本轮。一轮进行中不会排队叠加新讨论。

模型只收到本轮问题与已经发出的讨论文字。三轮合计调用 DS 两次、GPT 一次，共用各自私聊的模型限额。删除本地配置并重启桥即可停用。

S3 已连接并支持双角色语音时，鲸鱼娘画面先显示并代读「群主提问」，随后按 DS → GPT → DS 的顺序播报各自字幕和语音。Console 等上一段播完，再切换角色并等板端确认画面。板端离线、手动停止或新私聊打断播报时，群内的文字问答照常进行。这条播放路径不查询板端状态，也不读取私聊历史。

## 状态依据与职责

每次问题先经共享的 `StatusQuery` 校验感知、链路和设备三类快照。为适配固件同一时刻仅处理一项查询的限制，Console 将板端查询串行发送；并发的同类查询共用一次尚在处理的采样，回复各自返回发起方。板端离线、旧固件、无效、过期、未计算及超时均明确写入本轮上下文。历史回答用于理解追问，本轮设备状态以本次快照为准。

Console 同时提供连接情况、解码失败 / 非法帧头累计及 USB 日志采集状态 / 缓存数量。**不提供摄像头图像、完整日志、附件或 API 凭据**。模型没有设备控制、文件、命令或网络工具；用户的控制要求只能得到解释或建议。

AI 完整回答返回原 LanChat 会话，不回传到容量有限的 S3 收件箱。原始文字下行和显示回执继续独立处理。S3 继续只运行终端、真实感知与 VVOS；没有在 MCU 上运行聊天大模型。

多账号在线时，收到有消息 ID 的私聊文字便请求切到该账号的板端角色。字幕和语音等待目标画面确认；若用户已切向另一角色，迟到的回答只留在原私聊。板端没有切换能力时，仍可以正常收发 PC 私聊。

## 接口与边界

- `anthropic`：基地址自动补 `/v1/messages`；支持 DeepSeek Anthropic 兼容接口，发送 Bearer 认证和 `anthropic-version: 2023-06-01`。
- `openai`：基地址自动补 `/v1/chat/completions`，发送 Bearer 认证。
- OpenAI 兼容渠道可选 `ROBOMIND_AI_REASONING_EFFORT` / LanChat 的“思考强度”；为空不发送，仅 OpenAI 请求带该可选字段。商汤 `https://token.sensenova.cn/v1` / `deepseek-flash` 使用 none 已通过真实接口与真实 LanChat 服务端的单次回复验证；官方标注模型为 DeepSeek V4.1 Flash 1017。通用知识问题可回答，真实设备状态仍经原快照校验。
- 远端要求 HTTPS；本机 `localhost` / loopback 可使用 HTTP 连接本地模型。重定向不自动携带密钥继续请求。
- 密钥由 LanChat 使用当前 Windows 用户 DPAPI 加密保存，仅通过子进程环境交给 Console，不写入桥 INI、状态快照或日志。安装包不含用户密钥。
- 每个问题最多 2048 字节，回答最多 4096 字节；默认每次 1200 个输出 token / 45 秒，可由 LanChat 设置调整。达到模型输出上限时明确提示可继续追问，失败不自动重试付费请求。

### 调用限额与 429

LanChat 登录后 **设置 → AI 与会话** 配置输出 token、超时、每日调用次数、全局间隔和最大并发；默认每日 100 次 / 间隔 2 秒 / 最大 4 个任务，每会话仍最多一个。失败计入次数，计数在生成请求前保存到本机 `ai-usage.json`，跨日恢复、重启保留；该文件无密钥或对话。输入 / 输出 token 使用响应 usage，本机统计不代表余额或账单。

HTTP 429 根据提供方错误分类为限流 / 额度不足 / 原因不明确，正文不直接回传。遵守 Retry-After 秒数 / HTTP 日期，缺省 60 秒，限制 1–3600 秒；冷却落盘、重启保留，不自动重试。冷却和次数上限不影响原设备 / 日志查询。旧 21:30 记录没有保留服务商错误详情，不能据此确定额度或频率原因。

2026-11-23 曾记录商汤渠道的 `deepseek-flash` HTTP 429：客户端提示暂停 60 秒，服务商具体限流规则未确认。后续的 DeepSeek 官方渠道成功验证，与该历史记录是两组配置。

独立运行可设 `ROBOMIND_AI_MAX_TOKENS`、`ROBOMIND_AI_TIMEOUT_SECONDS`、`ROBOMIND_AI_DAILY_LIMIT`（0=不限）、`ROBOMIND_AI_INTERVAL_SECONDS`、`ROBOMIND_AI_CONCURRENCY`、`ROBOMIND_AI_USAGE_FILE`。测试使用隔离目录，避免修改生产计数。新回归 `tools/test_ai_limits.py` 全部使用本机模拟接口，不产生模型费用。
- 每个模型实例默认最多 4 个回答任务，同会话最多 1 个；默认最短间隔 2 秒。费用随提供方和实际使用量计算，当前没有账户级金额上限。
- 模型上下文仅留 Console 内存，最多三轮 / 8 KiB；10 分钟无活动过期，最多约 16 个会话。群内按发送者隔离，不共享私聊上下文。
- **LanChat 聊天记录仍按既有规则持久化**，清空模型上下文不会删除聊天记录。
- 模型解释可能出错；原确定性查询保留用于核对。没有时间序列时不能据单次内存快照判定泄漏，没有有效感知结果时不能断言正常。

单独运行 Console 可设置 `ROBOMIND_AI_ENABLED=1`、`ROBOMIND_AI_PROVIDER`、`ROBOMIND_AI_ENDPOINT`、`ROBOMIND_AI_MODEL`、`ROBOMIND_AI_KEY`。仅配置服务商环境变量不会自动开启 AI。

独立启动第二个账号时可设置 `ROBOMIND_GPT_USER_ID`、`ROBOMIND_GPT_PASSWORD`、`ROBOMIND_GPT_ENABLED=1`、`ROBOMIND_GPT_PROVIDER`、`ROBOMIND_GPT_ENDPOINT`、`ROBOMIND_GPT_MODEL`、`ROBOMIND_GPT_KEY`，以及可选的 `ROBOMIND_GPT_REASONING_EFFORT` 和 `ROBOMIND_GPT_USAGE_FILE`。必须和主账号使用不同的 ID；通常由 LanChat 填好并传给子进程。

## 验证

2026-11-28：双账号测试验证每轮使用各自的人设、GPT 追问继续保留白龙娘提示，同时保留真实快照规则。白龙娘使用本机正式 LanChat 私聊完成一次实板问答复测，接口返回 HTTP 200，板端确认 `dragon` 且 3 段语音播放完成。回复用「哼，总量可不等于一口气能分到的大小」提醒最大连续内存与剩余总量的区别。DS 的角色分配通过自动回归；其实际口吻待单独抽查。

2026-11-28：使用正式账号在本机三人群实测雨伞和雨衣的讨论，服务端历史存有 DS → GPT → DS 三条回复，两位按「前辈」「小鲸鱼」互称，第三条后停止。回归测试 `tools/test_dual_ai_chat.py` 还覆盖名单不符、非群主、群外指令和讨论期间的再触发，并验证字幕及语音按顺序等板端回执播放。

同日实板复测：以「下班散步，河边还是公园？」发起讨论。S3 回执确认鲸鱼娘代读提问，接着按鲸鱼娘 → 白龙娘 → 鲸鱼娘播放三条回复。4 次发言合计 9 段字幕全部渲染、音频全部播完；白龙娘使用优菈风格声线，鲸鱼娘使用派蒙风格声线。用户听看后确认验收合格。本次功能由 Console 提供，复用当前 S3 固件。

2026-11-27 双账号回归覆盖同一板端的并发查询、上下文与计数隔离、早到回复等待角色回执、迟到回复不抢屏，以及连接板端和语音工作器时正常退出：

```powershell
py -3.12 tools/test_dual_ai_chat.py --server '<LanChat 服务端 exe>'
```

生产账号的 `/链路` 私聊点验收到两条实板回复，报告角色依次为 `whale`、`dragon`。

2026-11-24 沉浸语音链路新增 TCP_NODELAY，配合 S3 预缓冲 / DMA 和首尾渐变完成固定音源、网络停顿与实际 LAN / 本地 VITS / S3 回归。用户已确认“音效合格”，优化随本轮合入 `master`；诊断、固件哈希与测试边界见 [S3 音质记录](https://github.com/Nagi-226/RoboMind-S3/blob/master/docs/audio-quality-20261124.md)。本次发布没有新增模型调用或重新构建安装器。

2026.11.23.2 完整安装包在移除开发 Qt PATH 后，使用安装目录 Console 完成 Anthropic / OpenAI 两种模拟器检查；安装、重复安装、卸载和个人文件保留通过。对应 LanChat / Console 功能提交为 `61f4ec9` / `e00eba7`，详细产物与证据见 [LanChat 发布记录](https://github.com/Nagi-226/LanChat-Next/blob/master/docs/windows-release-20261123.md)。本次发布没有新增付费生成或实板验收。

```powershell
py -3.12 tools/test_ai_status_chat.py
# 指定安装目录中的 Console，核对随包运行库与两种接口
py -3.12 tools/test_ai_status_chat.py --console '<安装目录>/robomind-console/RoboMindConsole.exe'
py -3.12 tools/test_status_queries.py
py -3.12 tools/test_real_ai_status_chat.py --server '../LanChat-Next/build/server-mingw/src/server/lanchat_server_next.exe' --output build/ai-validation/real-s3.json
```

前两项使用本机模型模拟器 / 独立 TCP peers；真实模型测试需要用户授权的 API 配置、物理 S3 以及空闲的板端监听端口，使用临时账号和隔离数据库。模拟器覆盖两种协议、状态刷新 / 过期 / 离线、追问 / 清空 / 隔离、群路由、判重、忙碌与 HTTP 错误、凭据不进入正文和日志。

Qt 客户端验证包括密钥加密恢复、桥 INI 不含凭据、问答导航按钮和已有聊天 / 日志 / 窗口回归。真实模型测试的回答用于核对快照语义，不能作为模型准确率或感知算法准确度结论。

## 后续

1. 语音输出已完成 Windows 中文 / 本地 VITS 少女声线 → ES8388；后续增加麦克风 / ASR / 唤醒、更多音色及精准口型，与文字问答共用会话。当前见 `LanChat-Next/docs/whale-immersion-plan.md`。
2. 小智通用 AI：核对 `atk-dnesp32s3` 板型、OV5640 相机差异、协议 / 激活服务与 SDK，逐项复用音频、MCP 工具；保持现有五页终端。
3. 通用项目工具：由各仓适配器提供真实状态；控制能力需要单独定义权限与执行确认。


## Claude 私聊与四人讨论

2026-11-29：配置 3 绑定独立 LanChat 账号 `RoboMind-S3_Claude`。每个模型的接口凭据、私聊上下文和用量计数独立；共同读取同一个 S3。Claude 的固定人设是端庄温和、善于倾听且有原则的圣女贵族小姐。调试 Console 可使用与 GPT 相同的环境变量结构和 `ROBOMIND_CLAUDE_` 前缀；常规使用由 LanChat 将已验证的配置传给 Console。

在本地 `robomind-discussion.ini` 的 `[discussion]` 中填四人群 `group_id`、`host_id` 和 `include_claude=true`，再重启桥。省略该开关时沿用三人群模式。一个桥只选择一个讨论群，三人群的历史在 LanChat 中保留。名单必须恰好是配置的群主、DS、GPT 和 Claude；只认群主的 `/讨论 问题`，按 DS → GPT → Claude 生成三条。每条由服务器保存并广播后才生成下一条；Claude 承接双方意见收尾。在线状态通知不能充当群成员名单。

新版 S3 通过 `claude=1` 声明铜橙主题，屏幕左上角为「Claude 大小姐」。琴团长风格声线使用已固定的 VITS 模型和「琴」（索引 88），重跑声线安装脚本可更新本机能力标记。旧板固件仍可进行 Claude 文字私聊，第三角色播报要求支持该主题的固件。

本机真实群 2002 的第 89 条测试完成 12 段字幕和音频；第 93 条断网提示讨论再次确认 DS、GPT、Claude 的三条回复依次入群历史，板端确认 4 次播报、13 段字幕和音频完成。本轮已由用户验收。三人／四人模式的自动回归还覆盖额外成员、非群主、重入和排队等待画面回执。

```powershell
py -3.12 tools/test_dual_ai_chat.py --server '<LanChat 服务端 exe>' --claude
py -3.12 tools/test_dual_ai_chat.py --server '<LanChat 服务端 exe>' --claude --audio-queue
```

### Nagi_226 提问与翻页

在现用群配置的 `[discussion]` 加 `host_persona=nagi` 并重启 Console。Console 等待板端 Nagi 画面回执，再用奥托主教风格读出原问题，不读触发命令。接下来的三条回复走各自原有的画面和声线。配置了 Nagi 时，如果板端缺少照片主题或没有可用的奥托声线，将在播报回执中记录跳过提问，三条回复继续播报。未设置 `host_persona` 的旧配置仍保留群主代读行为。

奥托语音在现有本地语音 Python 环境中安装 `sherpa-onnx==2.0.3`。在语音运行目录的 `otto/` 中解压 [ZipVoice 中文/英文 INT8 模型](https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/sherpa-onnx-zipvoice-distill-int8-zh-en-emilia.tar.bz2)（保留含模型和 `espeak-ng-data/` 的原目录），放置 [24 kHz Vocos](https://github.com/k2-fsa/sherpa-onnx/releases/download/vocoder-models/vocos_24khz.onnx)，并准备单声道 16 位 `reference.wav` 和与其逐字对应的 UTF-8 `reference.txt`。本机参考来自 [《崩坏3》奥托剧情语音数据](https://github.com/likeUMR/Honkai-3rd-Voice-Dataset/tree/7bf59b23a6fe73e8dc74c890d06f6bcca47ceeb1/奥托)中的 `AUDIO_3_0_3_4_1304.ogg`。参考音频和模型不随程序分发。更新语音 worker 后，应先通过 `ready.otto_voice` 和一次实际合成验证，再在 `voice-backend.json` 声明 `"otto_voice": true`；使用「自动」或「本地 VITS」语音设置。

上一版只在 Console 预合成一页，等待当前页 PCM 播完再发下一页。真实四人群 #97 的 12 页字幕和语音全部完成，8 次页间停顿估计约 0.70–0.84 秒。Claude 实际回复用「小鲸鱼」称呼 DS、用「白龙前辈」称呼 GPT。

新版固件声明 `audio_queue=1` 后，Console 在当前页数据发齐、板端还有足够空间时，通过 `ui/audio_queue` 提前发送下一页的字幕和最多 24 KiB PCM。板端报告 `handoff=1` 表示旧页的数据已进入扬声器的 DMA 队列，随后继续同一条音频流；最后一页仍要确认排空才记为播完。下一页的缓冲没赶上时，继续用逐页流程；旧固件不接收新消息，兼容原行为。正常标点停顿保留。

### 动作备注只显示

三位 AI 的动作或表情用圆括号标注，例如「（甩甩尾巴）」。LanChat 原文和板端字幕保留备注；Console 在排版前识别成对的中文或半角圆括号，包括嵌套和跨页的备注，只把括号外的对白送给语音合成。短备注尽量留在对白同页；仅有备注的一页短暂静音显示，不调用语音合成。Nagi_226 的原问题按原文朗读。

四人群 #101 用同一道断网提示问题复测：Nagi → DS → GPT → Claude 共 13 页字幕与播报，9 次页间衔接均使用连续播放。Claude 回复以「（轻轻整理衣襟）」开头，正文与字幕保留该备注，播报回执确认该处从合成文本中过滤。用户确认验收通过。
