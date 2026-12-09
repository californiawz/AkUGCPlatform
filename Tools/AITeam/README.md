# AkUGCPlatform AI 游戏开发团队

按主流 3D 游戏开发分工搭建的 AI 团队：**你（人类）任制作人，AI 负责人统筹，专业岗位执行，QA 与安全独立验收**。

## 目录与文件

| 文件 | 作用 |
|---|---|
| `team.json` | 团队总清单：16 岗位职责、模型路由、路径所有权、验收标准、能力边界（人类可读、版本化） |
| `README.md` | 本文件：交接规则、协作流程、使用说明 |
| `../../.codebuddy/agents/*.md` | CodeBuddy 真正识别的 subagent 定义，每个岗位一份，`model` 字段绑定模型 |

> 说明：`team.json` 是团队「业务配置」，`../..` 即项目根 `AkUGCPlatform/.codebuddy/agents/` 是让 CodeBuddy 能真正调起这些员工的执行定义。两处需同步维护。

## 岗位总览（16 人）

**默认启用（8 个核心岗）**：

| 岗位 | 模型 | 能否写文件 | 定位 |
|---|---|---|---|
| `studio-director` 制作统筹 | claude-opus-4.8 | 否（只读） | 拆任务、分派、控范围 |
| `game-designer` 主策划 | claude-opus-4.8 | 是 | 玩法规则、数值、叙事 |
| `tech-lead` 技术负责人 | gpt-5.6-terra | 是 | 架构、接口、评审 |
| `gameplay-engineer` 玩法程序 | gpt-5.3-codex | 是 | 规则/战斗/交互/受控 Lua |
| `engine-tools-engineer` 引擎/工具程序 | claude-sonnet-5 | 是 | UE C++/Slate/编辑器工具 |
| `technical-artist` 技术美术 | claude-sonnet-5 | 是 | 材质/灯光/VFX/资产流水线 |
| `qa-engineer` QA | gemini-3.1-pro | 是 | 独立测试与验收 |
| `build-engineer` 构建发布 | glm-5.2-ioa | 是 | 构建/制品/研发效能 |

**按需启用（8 个专家岗，`enabled: false`）**：

| 岗位 | 模型 | 定位 |
|---|---|---|
| `network-engineer` 联机/权威程序 | gpt-5.3-codex | 复制、房间、服务端权威 |
| `backend-engineer` 平台后端 | claude-sonnet-5 | Go 接口、发布服务、DB 事务 |
| `art-director` 美术指导 | gemini-3.1-pro | 风格、视觉验收（多模态） |
| `level-designer` 关卡 | gemini-3.1-pro | 灰盒、动线、环境叙事 |
| `character-animator` 角色/动画 | gemini-3.1-pro | 骨架、绑定、动作规格 |
| `ui-ux-designer` UI/UX | gemini-3.1-pro | 流程、界面规格 |
| `audio-designer` 音频 | claude-sonnet-4.6 | 事件表、混音规格 |
| `security-reviewer` 安全审查 | claude-opus-4.8 | 签名/权限/沙箱，只读 |

## 协作流程

```
人类制作人
   │  目标/需求
   ▼
studio-director（统筹）── 拆任务单、定归属、定里程碑、控预算
   │  分派
   ├─► 实现岗（gameplay/engine-tools/network/backend/TA/ui/关卡…）
   │        │  产出补丁 + 证据
   │        ▼
   ├─► tech-lead（接口/架构评审） + 独立 reviewer
   │        │
   │        ▼
   ├─► qa-engineer（独立验收，非实现者自签）
   │        │
   │        ▼
   └─► studio-director 汇总 → 人类制作人裁决
        （发布/扩容/正式交付必须人类批准）
```

## 交接规则（Handoff）

1. **一个任务必须有负责人 + 独立验收人**。实现者不能自签「最终通过」。
2. **证据分级**：`executed_pass / skipped / failed / missing` 四类分开报告，并注明未执行原因；不得把「计划了 / 跳过了 / 同机自动化」标成「真实完成」。
3. **写文件前确认归属**：岗位只能写 `team.json` 里声明的 `ownership` 路径；改共享目录（`Source/.../Game` 等）前先明确具体文件归属，两个岗位不能并写同一文件。
4. **证据来源可复核**：编译、日志、截图、实际输入分别标注「同机/跨设备」「合成/实体」「夹具/真模型」；图像模型判断不替代帧率测量或真人试玩。
5. **不确定就上报**：复杂故障升级技术负责人，不自动换模型、不自动回退、不猜测 UE API。

## 能力边界（当前未接入，默认关闭）

- **`editor_bridge`（UE 编辑器桥接）**：现有工具日志路径属于其他项目，未核实 `ProjectDir / EngineVersion / PID` 与本仓库一致，默认禁用写场景。岗位先产出规格，不直接改 `.umap/.uasset`。
- **`asset_generation`（图片/3D/动画/音频生成）**：生成服务与 DCC 尚未授权绑定。美术/音频岗位产出规格与评审，不把概念图冒充已导入资产。

## 如何启用 / 迁移

- 启用一个专家岗：把 `AkUGCPlatform/.codebuddy/agents/<id>.md` 的 `enabled` 改为 `true`。
- 若要在整个 `e:/AkStudio` workspace 全局生效，把 `AkUGCPlatform/.codebuddy/agents/` 复制到 `e:/AkStudio/.codebuddy/agents/`。
- 模型均已在 `codebuddy --help` 的 `--model` 支持列表内（CLI 2.132.0 已核实）。

## 模型支持列表（CLI 2.132.0 已核实）

`claude-sonnet-5 / claude-sonnet-4.6 / claude-opus-5 / claude-opus-4.8 / claude-opus-4.7 / claude-opus-4.6`、`gemini-3.1-pro / gemini-3.5-flash`、`gpt-5.6-sol / gpt-5.6-terra / gpt-5.6-luna / gpt-5.5 / gpt-5.4 / gpt-5.3-codex`、`glm-5.2-ioa / glm-5v-turbo-ioa`、`minimax-m3-ioa / minimax-m2.7-ioa`、`kimi-k3-ioa / kimi-k2.7-ioa / kimi-k2.6-ioa`、`deepseek-v4-pro-ioa / deepseek-v4-flash-ioa`、`hy3-ioa`（各 1m/-1m 变体略）。
