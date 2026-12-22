# 資料模型與 MQTT 協定草案（v2.0）

## A. 同一應用程式的共用資料

三個功能模組共用一份關鍵字資料、題目定義與使用者設定。不可為任務 1/2/3 建立互不相容的題庫格式。

### keyword
`id, keyword, standard, category, zh_name, explanation, example, difficulty`

### question
`id, type, keyword_id, prompt, options_json, answer_key, explanation, difficulty, time_limit_sec, enabled`

### user_profile
`profile_id, nickname, created_at, updated_at, preferences_json`

### task1_progress
`profile_id, keyword_id, seen_count, correct_count, wrong_count, mastery_level, last_seen_at`

### quiz_session / answer_record
保存任務 1 練習場次、題目、答案、正確性、反應時間、分數。

### task2_game_session
`session_id, mode, difficulty, started_at, ended_at, total_questions, correct_count, score, duration_ms, result_json`

### task2_achievement
`profile_id, achievement_id, unlocked_at, progress_value`

### task3_local_history
本機只保存必要的已參與房間摘要、比賽結果及使用者偏好；權威比賽狀態以服務端為準。

所有資料需有 schema_version，資料庫升級前須備份。時間建議保存 UTC ISO-8601 或 Unix epoch，顯示時轉本地時區。

## B. MQTT Topic 命名

建議前綴 `ckb/v1`：
```text
ckb/v1/rooms/{room_id}/state
ckb/v1/rooms/{room_id}/players/{player_id}/presence
ckb/v1/rooms/{room_id}/players/{player_id}/answer
ckb/v1/rooms/{room_id}/question
ckb/v1/rooms/{room_id}/scoreboard
ckb/v1/rooms/{room_id}/events
```

## C. 發布/訂閱方向

| Topic | Publisher | Subscriber | 用途 |
|---|---|---|---|
| state | Game Service | players, spectators | 房間權威狀態 |
| presence | Client | Game Service | 玩家上線/離線 |
| answer | Player Client | Game Service | 玩家提交答案 |
| question | Game Service | players, spectators | 題目同步 |
| scoreboard | Game Service | players, spectators | 權威排行榜 |
| events | Game Service | players, spectators | 開始/倒數/結束事件 |

## D. MQTT QoS 與去重

- answer：QoS 1；以 `room_id + round_id + player_id + answer_id` 去重。
- state/question/scoreboard：QoS 1；依頻率調整。
- presence：QoS 1，搭配 Last Will。
- retain 僅用在安全可保留的狀態快照；玩家答案通常不 retain。

## E. JSON 訊息範例

### 玩家提交答案
```json
{
  "protocol_version": 1,
  "room_id": "AB12CD",
  "round_id": 3,
  "player_id": "p_82f1",
  "answer_id": "a_00031",
  "question_id": 1204,
  "answer": "static"
}
```

### 服務端發布排行榜
```json
{
  "protocol_version": 1,
  "room_id": "AB12CD",
  "round_id": 3,
  "ranking": [
    {"rank": 1, "player_id": "p_82f1", "nickname": "PlayerA", "score": 120},
    {"rank": 2, "player_id": "p_93a2", "nickname": "PlayerB", "score": 100}
  ]
}
```

## F. GUI 與網路服務責任

- MQTT 連線由同一個 C Keyword Battle 程式中的 Task 3 模組建立，不需玩家開啟其他 MQTT 客戶端。
- 建立/加入房間、準備、作答、觀戰、排行榜與重連均透過 Task 3 GUI 操作。
- Broker/遊戲服務部署於遠端。若日後提供管理後台，應視為管理工具，不得把它混同為玩家端三個任務之一。
- 所有 MQTT 回應需轉成 UI event；worker thread 不得直接更新視窗控制項。
- 網路斷線需以 GUI 告知玩家並提供重試/離開房間操作。

## G. 安全與公平性

- Client 不得自行發布權威 scoreboard/state。
- Broker ACL 限制玩家只能發布自己的 answer/presence topic。
- 觀戰者只允許訂閱，不得發布 answer。
- 使用 TLS；禁止匿名公開寫入正式 Broker。
- 服務端檢查房間成員、回合狀態、作答期限、重複答案及 payload 長度。
- 不信任 client timestamp 作為計分依據；由服務端接收時間判定。
- nickname 需長度限制及輸出跳脫，避免注入或控制字元。
