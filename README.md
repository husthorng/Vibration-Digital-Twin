# Vibration-Digital-Twin

振動數位孿生模型 v1

檔案內容
- vibration_digital_twin.py：讀取新 CSV 並輸出逐 Block 正常/異常判定
- vibration_digital_twin_config.json：由正常資料建立的基準平均、標準差與 3σ 上限
- digital_twin_block_results.csv：本次兩組資料的逐 Block 回測結果

使用方式
1. 安裝 Python 3、pandas、numpy
   pip install pandas numpy
2. 將待測 CSV、vibration_digital_twin.py、vibration_digital_twin_config.json 放在同一資料夾
3. 執行：
   python vibration_digital_twin.py your_new_data.csv
4. 預設輸出 your_new_data_twin_scored.csv

模型方法
- 只用 feature_normal.csv 的 20 個 Block 建立正常基準。
- 特徵：X5_Kurtosis、X7_CrestFactor、X2_Peak、X1_RMS。
- 每項上限 = 正常平均 + 3 × 正常樣本標準差。
- 任一特徵超過上限即標記 ANOMALY；否則標記 NORMAL。
- 輸出每項特徵 z-score、最大 z-score、超限特徵及狀態。

本次基準上限
X5_Kurtosis: 3.478835
X7_CrestFactor: 3.146080
X2_Peak: 1283.944805
X1_RMS: 414.953508

本次回測
- 正常參考資料：20/20 判為 NORMAL
- 比較資料：20/20 判為 ANOMALY

重要限制
- 正常基準僅 20 個 Block，3σ 上限屬暫定門檻；建議收集不同負載、轉速、溫度及長時間正常資料後重建基準。
- 目前回測資料不是獨立驗證集，不能把 100% 分離率視為已證明的泛化準確率。
- 此模型是統計異常偵測，不會辨識故障根因或軸承/齒輪等故障類型。
- 比較資料 X3_PeakToPeak 全部為 4095，因此未納入；請檢查 ADC 是否飽和及原始波形是否 clipping。
- X1_RMS 與 X4_StdDev 在提供資料中完全相同，請確認特徵計算流程。
