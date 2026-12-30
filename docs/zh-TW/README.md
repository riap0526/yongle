[English](../../README.md) | **繁體中文** | [简体中文](../zh-CN/README.md)

> 這是英文版 README 的翻譯，內容以[英文版](../../README.md)為準。對應的英文版：Yongle 0.3.0。
>
> Yongle 不支援任何中文版的 *Emperor: Rise of the Middle Kingdom*（中文名：《皇帝：龍之崛起》），需要搭配 GOG 英文版使用。我們正在規劃自己重新翻譯的中文化，目前還沒有確定的發布時間。如果你願意貢獻中文化，歡迎聯繫我們。

# <img src="../../icon/icon.png" width="48" align="absmiddle" alt=""> Yongle

**為 *Emperor: Rise of the Middle Kingdom*（2002）帶來現代化的畫面顯示，玩起來也更方便。**

| 平台            | 最新版本                                                                                                                                               |
| --------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------ |
| Windows 10 / 11 | [![Download](https://img.shields.io/github/v/release/riap0526/yongle?label=Download&color=0a7bbb)](https://github.com/riap0526/yongle/releases/latest) |

在發布頁面下載 **`yongle-<version>.zip`**，不要下載「Source code (zip)」：原始碼裡沒有 `ddraw.dll`。接著看[安裝](#安裝)。

Yongle 讓原版遊戲適合現在的電腦，而且不更動遊戲安裝的檔案。它支援任何解析度，還有放大文字與選單、城市縮放、大得多的城市等功能。大部分的功能都可以在 Options 視窗裡調整，之後的版本也會繼續增加功能。

和這一系列城市建造遊戲的其他社群專案一樣，它用歷史上的領袖命名：永樂皇帝（Yongle）是下令興建紫禁城的明朝皇帝。

**語言：** 英文。目前還沒有語言包，但你可以[自己做一個](../LANGUAGE_PACKS.md) (English)。

如果你也玩 *Zeus + Poseidon*，你可能也會喜歡姊妹專案 [Pericles](https://github.com/riap0526/pericles)：它和 Yongle 用同一套引擎、同樣的設計理念。

![使用 Yongle 的 2560×1440 城市畫面（顯示縮放 100%）](../../screenshots/city-1440p.webp)
*使用 Yongle 的 2560×1440 城市畫面，顯示縮放 100%。點任何一張截圖可以看原尺寸。*

<details>
<summary>對照：原版遊戲的 1024×768</summary>

![原版遊戲的 1024×768](../../screenshots/compare-1024.webp)

</details>

## 功能與 Roadmap

每項功能的說明與截圖見 **[docs/zh-TW/FEATURES.md](FEATURES.md)**。

接下來的 Roadmap 與之後要做的事見 **[docs/ROADMAP.md](../ROADMAP.md)** (English)。

每個版本改了什麼見 **[CHANGELOG.md](../../CHANGELOG.md)** (English)。

- **不切換顯示模式：** 遊戲在無邊框的全螢幕視窗裡以桌面解析度執行，畫面放大後依然清楚。
- **流暢的畫面**：畫面照螢幕的更新率更新，遊戲本身的速度不變。
- **任何解析度：** 側欄、頂端列、城市與對話框都配合你的螢幕，顯示縮放（100–300% 或 *Auto*）可以讓所有東西都變大，包括選單與載入畫面。
- **側欄下方的遊戲速度、暫停與資訊**：遊戲畫面高於約 820 像素時會出現。
- **色盲模式**：放建築時的預覽改用色盲比較好分辨的顏色（Options > Video > City）。
- **選單、載入畫面與帝國地圖**顯示在一個框裡，背景是模糊的城市畫面。
- **視窗模式**（F5 或 Alt+Enter）。視窗可以調整大小，遊戲會記住它的大小與位置。
- **平滑捲動**城市畫面，每一種捲動速度設定都有穩定的速度。
- **城市縮放**：用滑鼠滾輪（50–150%，地圖比較小時範圍也比較小），以游標為中心。按滑鼠中鍵回到 100%。
- **拖曳捲動**：按住滑鼠中鍵移動。
- **Options 視窗**（F6）：遊戲的設定和 Yongle 的設定放在一起。
- **語言包：** 把翻譯放進 `languages` 資料夾，再到 Options 視窗選語言，遊戲進行中也可以切換。目前還沒有附語言包。
- **重新設定按鍵**：幾乎每個按鍵都可以改，每個動作可以設兩個按鍵。
- **Esc 關閉視窗**，在城市裡開啟**暫停選單**。
- **更大的城市：** 建築可以遠超過 4,000 座；能同時出現在地圖上的人物與動物，大約是原版的四倍。
- **更好的存檔管理：** 更大的讀檔、存檔與刪除視窗，可以排序與篩選；預覽選取的存檔（地圖、日期、人口與資金）；名稱框可以複製貼上；刪除的存檔會移到資源回收筒；存檔可以匯出給原版遊戲使用。
- **Difficulty 與 Auto defend** 放進 Options：遊戲本來就有這兩項，但從來不讓你改。
- **穩定的遊戲速度：** 原版在大城市、高解析度時會跑得比你設定的速度慢，現在會維持你設定的速度；100% 也改成固定的速度（比 90% 快一級），不再是電腦畫得多快就跑多快。
- **聲音：** 主音量；切換到其他程式時，音樂與音效會暫停；環境音效以穩定的頻率播放；還有原版從來沒有播放過的自然音效。
- **截圖**（F11）、**整個城市與小地圖的截圖**（F10、Shift+F10），以及**問題回報**（F12）。

## 運作方式

Yongle 的程式碼都在 `ddraw.dll` 這一個檔案裡，遊戲啟動時會從遊戲資料夾載入它。安裝時一起複製的還有設定檔，以及讓記錄檔能寫出錯誤細節的檔案。遊戲進行時，Yongle 也會產生自己的檔案，例如記錄檔與截圖（見[檔案在哪裡](FAQ.md#yongle-的檔案在哪裡)）。

Yongle 用自己的 DirectDraw（透過 SDL3 使用 Direct3D 11 或 9）取代遊戲原本的 DirectDraw，而且只在記憶體裡修改原版的 `Emperor.exe`。遊戲安裝的檔案不會被修改。存檔時，Yongle 會存成自己的格式（`.svx`）。大部分的存檔都可以在讀檔視窗裡匯出一份給原版遊戲用的 `.sav`，但曾經超過原版上限的城市不能匯出，就算之後縮小了也一樣。Yongle 的某個功能遇到錯誤時，那個功能會自動關掉，遊戲照原版的方式繼續執行。

想回到原版遊戲時，如果戰役進行到一半，請先打完，因為有些關卡會沿用前面關卡的城市。接著匯出你想保留的存檔，再刪掉 `ddraw.dll`（完整的步驟見 [FAQ](FAQ.md#我的存檔安全嗎可以回到原版遊戲嗎)）。長期目標是完整重新實作整個遊戲，不再需要 `Emperor.exe`。

**原版的美術維持原樣：** Yongle 只用遊戲自己的圖，不用 AI 產生或 AI 放大的圖。遊戲字型沒有的文字（例如中文），用語言包附的字型顯示。

## 系統需求

- **英文版**的 *Emperor: Rise of the Middle Kingdom*，版本 1.0.1.0。開發與測試用的是 **GOG 版**（`Emperor.exe` SHA256 `6373328bfc5c4886d9abc9544eb706e89e7d465b18176ea8205fe27aaee53c0e`）。GOG 只賣英文版。Yongle 不支援中文版。
- 請使用沒有修改過的 `Emperor.exe`：被其他工具修改過的 exe（例如寬螢幕修正檔）可能無法使用，或造成問題。如果用的不是上面那個 `Emperor.exe`，Yongle 啟動時會在畫面上方顯示「Untested Emperor.exe」20 秒（見 [FAQ](FAQ.md#yongle-可以搭配哪些版本的-emperor)）。
- Windows 10 或 11，以及支援 Direct3D 11 的顯示卡。

## 安裝

1. 從[最新版本](https://github.com/riap0526/yongle/releases/latest)下載 `yongle-<version>.zip`（不是「Source code (zip)」）並解壓縮。`ddraw.dll` 沒有數位簽章，所以防毒軟體或 SmartScreen 可能會發出警告；你可以用發布頁面上的 SHA256 核對 zip。
2. 把 `ddraw.dll`、`ddraw.syms`（讓記錄檔（.log）能寫出錯誤的細節）和 `emperor_engine.ini`（設定）複製到遊戲資料夾（有 `Emperor.exe` 的那個資料夾）。如果資料夾裡已經有其他工具的 `ddraw.dll`（cnc-ddraw、dgVoodoo 等），先備份：同時只能使用一個。
3. 照平常的方式啟動遊戲。

**升級：** 替換 `ddraw.dll` 和 `ddraw.syms`，保留你的 `emperor_engine.ini`；Yongle 第一次啟動時會把它更新到最新。

**解除安裝：** 戰役玩到一半時，先把它玩完。接著匯出你想保留的存檔（兩件事的說明都在 [FAQ](FAQ.md#我的存檔安全嗎可以回到原版遊戲嗎)），再刪掉 `ddraw.dll`。Yongle 還會建立哪些檔案、放在哪裡，也見 **[FAQ](FAQ.md)**。

## 按鍵

Yongle 的按鍵（預設值）：

| 按鍵            | 動作                                                                               |
| --------------- | ---------------------------------------------------------------------------------- |
| Esc             | 關閉視窗或回到上一層。在城市裡：取消建造工具，或開啟暫停選單。在主選單：離開遊戲（會先詢問） |
| F6              | 開啟／關閉 Options                                                                 |
| F5 或 Alt+Enter | 在全螢幕與視窗之間切換                                                             |
| F10             | 整個城市的截圖，存到 `shots\`                                                      |
| Shift+F10       | 小地圖的截圖，存到 `shots\`                                                        |
| F11             | 截圖，存到 `shots\`                                                                |
| F12             | 問題回報（畫面看起來不對時）                                                       |
| Insert          | 開啟／關閉除錯面板                                                                 |
| 滑鼠滾輪        | 游標在城市上：放大與縮小。游標在側欄上：切換建築類別，和原版一樣                   |
| 滑鼠中鍵        | 游標在城市上：按住並移動可以拖曳城市；按一下回到 100%                             |

遊戲本身的按鍵和原版一樣。這些按鍵幾乎都可以在 **Options > Hotkeys** 裡更改，上面 Yongle 的按鍵也可以，每個動作還可以再設第二個按鍵。不能更改的有：多人遊戲與開發者用的按鍵、輸入文字時用的按鍵，以及 Esc、Enter、F5、Alt+Enter、滑鼠滾輪與滑鼠中鍵。

## 設定

大部分設定在 **Options** 裡（在主選單、城市的 Options 選單裡，或按 F6），和遊戲本身的選項放在一起。**除錯面板**（Insert）有測試用的設定，以及畫面出問題時用來修正的設定。Yongle 的所有設定也都在 `emperor_engine.ini` 裡，每一項都有說明；檔案或某個設定不存在時，就用預設值。

## 已知問題

想知道 Yongle 的檔案在哪裡，或片頭動畫、渲染器的事？請先看 **[FAQ](FAQ.md)**。

完整清單在 **[docs/KNOWN_ISSUES.md](../KNOWN_ISSUES.md)** (English)。重點：

- 在筆電和比較慢的電腦上，**調高顯示縮放**（或用 *Auto*）對效能的幫助最大，因為遊戲會用比較低的解析度來畫。
- 自己把遊戲複製到 `C:\Program Files (x86)` 底下時：Yongle 自己的檔案（設定、記錄檔等）在 **`Documents\My Games\Yongle`**，不在遊戲資料夾裡。用 GOG Galaxy 安裝的遊戲會把檔案留在遊戲資料夾（見 [FAQ](FAQ.md)）。
- 目前只在 AMD 顯示卡和 Intel 內建顯示晶片上測試過；NVIDIA 顯示卡、真正的 4K 螢幕和多螢幕都還沒有測試過。
- 目前不支援多人遊戲（見 [FAQ](FAQ.md#多人遊戲可以用嗎campaign-creator-呢)）。

## 回報問題

請在 GitHub 用 [**Bug report** 表單](https://github.com/riap0526/yongle/issues/new/choose)回報問題。簡單來說：先關掉遊戲，刪掉 Yongle 資料夾裡的 `ddraw_proxy.log`（遊戲資料夾，或 `Documents\My Games\Yongle`；見 [FAQ](FAQ.md)），再啟動遊戲、重現問題，看到問題的那一刻按 **F12**，然後附上新的 `ddraw_proxy.log`、`shots` 資料夾裡檔名開頭是 `report` 的圖，以及你的 `emperor_engine.ini`，並寫明你做了什麼、看到什麼、你的螢幕解析度、Windows 版本和顯示卡。

## 建置與參與開發

工具、建置步驟、離線測試與程式碼的結構見 **[docs/BUILDING.md](../BUILDING.md)** (English)。

怎麼提出修改，以及貢獻要遵守的規則，見 **[CONTRIBUTING.md](../../CONTRIBUTING.md)** (English)。

怎麼把遊戲與 Yongle 翻成你的語言，見 **[docs/LANGUAGE_PACKS.md](../LANGUAGE_PACKS.md)** (English)。

## 致謝

- **[Augustus](https://github.com/Keriew/augustus)** 與 **[Julius](https://github.com/bvschaik/julius)**（都是 AGPL-3.0）：Yongle 的平滑捲動與存檔用了兩者的程式碼。許多功能也以 Augustus 為範本。
- **[OpenRCT2](https://github.com/OpenRCT2/OpenRCT2)** 與 **[Akhenaten](https://github.com/dalerank/Akhenaten)**：從原版程式內部著手的做法，以及怎麼讀取遊戲自己的圖。
- *Emperor: Rise of the Middle Kingdom* 由 BreakAway Games 與 Impressions Games 製作，Sierra 發行。

完整的清單在 **[docs/CREDITS.md](../CREDITS.md)** (English)：其他專案與函式庫、圖示、譯者，以及回報問題或提出建議的人。

## 免責聲明

Yongle 是非官方的愛好者專案，和 *Emperor: Rise of the Middle Kingdom* 的權利人沒有關係，也沒有得到他們的認可。你需要自己擁有這款遊戲；Yongle 不包含遊戲的任何檔案。

開發時使用了 AI 協助。每個開發階段的成果，發布前都會在遊戲裡實際試玩。使用風險自負，並請備份你的存檔。

## 授權

Yongle 採用 **GNU Affero General Public License v3.0** 授權，見 [LICENSE](../../LICENSE) (English)。第三方元件維持各自的授權，見 [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md) (English)。
